/**
 * @file      wifidevice.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * Wi-Fi's station through esp-hosted (devplan/network.md §38): the RPCs a station needs, encoded
 * by hand (protobuf.h), and wlan0 as a NetDevice. The RPC ids and fields are esp-hosted 1.4's
 * (esp_hosted_rpc.proto; ids only appended since): a request's oneof field is its id, its
 * response's the id + 256; the host names its requests' endpoint "RPCRsp".
 */

#include <cstdio>
#include <cstring>
#include <new>
#include <bmds/board.h>
#include <bmds/boardlines.h>
#include <bmds/log.h>
#include <bmds/memory.h>
#include <bmds/netstack.h>
#include <bmds/netstatus.h>
#include <bmds/staticobject.h>
#include <bmds/system.h>
#include <bmds/wifidevice.h>
#include <bmds/wifinetworks.h>
#include "hostedlink.h"
#include "netchanges.h"
#include "protobuf.h"

BMDS_DEBUG(wlan) // each frame the reader takes

BMDS_NAMESPACE_BEGIN

namespace {

        // RPC ids (esp-hosted's RpcId).
        constexpr uint32_t ReqGetMacAddress = 257;
        constexpr uint32_t ReqSetWifiMode = 260;
        constexpr uint32_t ReqWifiInit = 278;
        constexpr uint32_t ReqWifiStart = 280;
        constexpr uint32_t ReqWifiConnect = 282;
        constexpr uint32_t ReqWifiDisconnect = 283;
        constexpr uint32_t ReqWifiSetConfig = 284;
        constexpr uint32_t ReqWifiScanStart = 286;
        constexpr uint32_t ReqWifiScanGetApNum = 288;
        constexpr uint32_t ReqWifiScanGetApRecords = 289;
        constexpr uint32_t ReqWifiStaGetApInfo = 294;
        constexpr uint32_t ReqGetFwVersion = 350;
        constexpr uint32_t ReqWifiSetPs = 270;
        constexpr uint32_t ReqOtaActivate = 266; // from 2.x: 1.x restarts at OTAEnd
        constexpr uint32_t ReqOtaBegin = 272;
        constexpr uint32_t ReqOtaWrite = 273;
        constexpr uint32_t ReqOtaEnd = 274;
        constexpr uint32_t ResponseOffset = 256;

        // The private interface's start-up exchange (esp-hosted's esp_priv_event: type, length, TLVs).
        constexpr uint8_t  PrivEventInit = 0x22;
        constexpr uint8_t  TlvHostCapabilities = 0x44;
        constexpr uint8_t  TlvChipIdSeen = 0x45; // RCVD_ESP_FIRMWARE_CHIP_ID
        constexpr uint32_t EventEspInit = 769;
        constexpr uint32_t EventNoArgs = 773; // a Wi-Fi event without data: its id
        constexpr uint32_t StaStartEvent = 2; // WIFI_EVENT_STA_START
        constexpr uint32_t EventScanDone = 774;
        constexpr uint32_t EventStaConnected = 775;
        constexpr uint32_t EventStaDisconnected = 776;

        constexpr uint32_t TypeRequest = 1, TypeResponse = 2, TypeEvent = 3;

        // ESP-IDF's values.
        constexpr int32_t  ModeStation = 1;        // WIFI_MODE_STA
        constexpr int32_t  IfStation = 0;          // WIFI_IF_STA
        constexpr int32_t  AuthWpa2Psk = 3;        // WIFI_AUTH_WPA2_PSK: the weakest a passphrase accepts
        constexpr int32_t  AllChannels = 1;        // WIFI_ALL_CHANNEL_SCAN
        constexpr uint32_t InitMagic = 0x1F2F3F4F; // WIFI_INIT_CONFIG_MAGIC

        constexpr size_t       FrameBytes = NetDevice::BufferBytes;
        constexpr size_t       SerialBytes = 8 * 1024; // an RPC reassembled from fragments (a scan's records)
        constexpr size_t       TlvBytes = 12;          // a request's TLVs before its body
        constexpr size_t       RequestBytes = HostedLink::MaxPayload; // a frame, one fragment
        constexpr size_t       OtaChunk = 1400;                       // image bytes a write
        constexpr unsigned int OtaTimeoutMs = 10'000;                 // a write may erase a sector first
        constexpr unsigned int RestartWaitMs = 20'000;                // the new firmware up after it
        constexpr unsigned int ReceiveWaitMs = 2000; // a stop is seen within this
        constexpr unsigned int RpcTimeoutMs = 3000;
        constexpr unsigned int InitEventMs = 3000;
        constexpr unsigned int SendTimeoutMs = 200;
        constexpr unsigned int RetryPowerMs = 10'000;
        constexpr unsigned int ScanKeepsPowerMs = 120'000; // a scan asked for keeps it up this long
        constexpr unsigned int MaxBackoffMs = 30'000;
        constexpr size_t       MaxReaderErrors = 5; // in a row: the coprocessor restarted
        constexpr unsigned int SignalMs = 10'000;   // the signal read this often while joined
        constexpr unsigned int ConnectTries = 5;
        constexpr unsigned int ConnectRetryMs = 300;
        constexpr int32_t      EspErrWifiConn = 0x3007; // ESP_ERR_WIFI_CONN

        constexpr const char *KeyEnabled = "net/wlan0/enabled";
        constexpr const char *KeySsid = "net/wlan0/ssid";
        constexpr const char *KeyAutoJoin = "net/wlan0/auto-join";

        // Joining by itself (devplan/network.md §38.5).
        constexpr unsigned int TriesBeforePick = 3;       // joins of a network lost before looking for another
        constexpr unsigned int FirstLookMs = 30'000;      // nothing allowed around: looked again after this,
        constexpr unsigned int MaxLookMs = 5 * 60 * 1000; // doubling up to this
        constexpr size_t       PickAccessPoints = 32;     // a pick's scan
        constexpr const char *KeyAntenna = "net/wlan0/antenna";
        constexpr const char *KeyPowerSave = "net/wlan0/powersave";

        uint32_t nowMs() {
                return uint32_t(System::uptimeUs() / 1000);
        }


        void copyText(char *out, size_t size, Span<const uint8_t> in) {
                size_t n = in.size() < size - 1 ? in.size() : size - 1;
                while (n > 0 && in[n - 1] == 0) --n; // fixed-size fields come NUL-padded
                if (n != 0) std::memcpy(out, in.data(), n);
                out[n] = '\0';
                return;
        }

        constinit StaticObject<WifiDevice> wlan;

} // namespace

struct WifiDevice::Impl {
                HostedLink link;
                Task       reader;
                Task       control;
                Semaphore  readerWake{1, 0};
                Semaphore  readerParked{1, 0};
                Semaphore  controlWake{8, 0};
                Semaphore  espInit{1, 0};
                Semaphore  rpcDone{1, 0};
                Semaphore  scanDone{1, 0};
                Semaphore  staStarted{1, 0};
                Semaphore  restarted{1, 0}; // up again after restartAsked
                Mutex      rpcLock;
                Mutex      receiverLock; // a receiver's call (setReceiver() waits for it)
                Mutex      scanLock;     // one scan at a time (its done event is the radio's)

                std::atomic<bool>     readerRun{false};
                std::atomic<bool>     powered{false};
                std::atomic<bool>     associated{false};
                std::atomic<uint32_t> scanAskedMs{0};
                std::atomic<bool>         restartAsked{false}; // the control task restarts the coprocessor
                std::atomic<bool>         onBattery{false};    // `auto` power saving's light (setOnBattery())
                std::atomic<bool>         updating{false};     // a firmware update runs
                std::atomic<bool>         joinedNow{false};    // the control task saves the network joined
                std::atomic<uint32_t>     framesIn{0};         // frames read since the last power-up (its warning's)
                std::atomic<FirmwareSeen> firmwareSeen{nullptr};
                std::atomic<void *>       firmwareSeenArg{nullptr};
                std::atomic<uint32_t> freeBuffers{(1u << RxBuffers) - 1};

                // RPCs: one at a time; the reply's body copied by the reader.
                uint8_t              *request = nullptr; // RequestBytes: the frame being sent
                uint8_t              *serial = nullptr;  // SerialBytes: fragments gathered
                size_t                serialLength = 0;
                uint8_t              *reply = nullptr; // SerialBytes: the reply's body
                size_t                replyLength = 0;
                std::atomic<uint32_t> awaiting{0}; // the response id waited for (0: none)
                uint32_t              uid = 0;

                uint8_t *buffers = nullptr; // RxBuffers × FrameBytes

                Receiver    receiver = nullptr;
                void       *receiverArg = nullptr;
                LinkHandler linkHandler = nullptr;
                void       *linkArg = nullptr;
                TxDone      txDone = nullptr;
                void       *txDoneArg = nullptr;

                SpinLock   statusLock;
                Status     status;
                MacAddress mac;

                // Counters.
                std::atomic<uint64_t> rxFrames{0}, rxBytes{0}, txFrames{0}, txBytes{0};
                std::atomic<uint32_t> rxNoBuffer{0}, rxUnclaimed{0}, txErrors{0}, txFull{0}, linkChanges{0}, rxHeld{0},
                        rxHeldMax{0};

                // The control task's.
                SysConf::Watcher watcher;
                char             appliedSsid[33] = {};
                char             appliedPass[65] = {};
                bool             configured = false;
                uint32_t         reconnectAtMs = 0; // 0: none due
                uint32_t         backoffMs = 2000;
                // Joining by itself (§38.5), the control task's: the chosen network as last read,
                // the one picked (joined instead of it, or with none chosen), joins tried since the
                // last association, and the next look for a network when one is needed.
                char                    chosen[33] = {};
                char                    picked[33] = {};
                bool                    autoWasOn = true; // net/wlan0/auto-join as last read
                unsigned int            tries = 0;
                bool                    pickNeeded = false;
                uint32_t                lookAtMs = 0; // 0: now
                uint32_t                lookBackoffMs = FirstLookMs;
                NetDevice::AccessPoint *pickAps = nullptr;   // PickAccessPoints
                int8_t           appliedAntenna = -1; // the switch as set (-1: not yet)
                int8_t           appliedPs = -1;      // wifi_ps_type_t as set on the coprocessor (-1: not yet)
                size_t           readerErrors = 0;
};

// ---- Boot

Error WifiDevice::init() {
        if (board().wifi.chip != BoardWifiChip::Hosted || wlan.isCreated()) return Error::Ok;
        WifiDevice &d = wlan.create();
        Impl       *impl = static_cast<Impl *>(Memory::alloc(MemSpace::Internal, sizeof(Impl)));
        if (impl == nullptr) return Error::NoMem;
        d._impl = ::new (impl) Impl();
        Impl &m = *d._impl;
        m.request = static_cast<uint8_t *>(Memory::alloc(MemSpace::Psram, RequestBytes));
        m.serial = static_cast<uint8_t *>(Memory::alloc(MemSpace::Psram, SerialBytes));
        m.reply = static_cast<uint8_t *>(Memory::alloc(MemSpace::Psram, SerialBytes));
        m.buffers = static_cast<uint8_t *>(Memory::alloc(MemSpace::Psram, RxBuffers * FrameBytes));
        m.pickAps = static_cast<AccessPoint *>(Memory::alloc(MemSpace::Psram, PickAccessPoints * sizeof(AccessPoint)));
        if (m.request == nullptr || m.serial == nullptr || m.reply == nullptr || m.buffers == nullptr ||
            m.pickAps == nullptr)
                return Error::NoMem;
        for (size_t i = 0; i < PickAccessPoints; ++i) ::new (&m.pickAps[i]) AccessPoint();
        // The network it joins (net/wlan0/enabled is the interface's, as eth0's).
        Config::Param ssid;
        ssid.key = KeySsid;
        ssid.type = Config::Type::String;
        ssid.defaultValue = "";
        ssid.help = "The Wi-Fi network wlan0 joins, its passphrase the saved network's (empty: one of the "
                    "saved networks around, if it may join by itself)";
        ssid.min = 0;
        ssid.max = 32;
        Config::Param autoJoin;
        autoJoin.key = KeyAutoJoin;
        autoJoin.type = Config::Type::Bool;
        autoJoin.defaultValue = "true";
        autoJoin.help = "wlan0 joins a saved network around by itself when none is chosen, or the chosen one is "
                        "lost (Disconnect turns it off until a network is chosen or the next boot)";
        for (const Config::Param *p : {&ssid, &autoJoin}) {
                auto [id, err] = SysConf::declareKernel(*p);
                if (err.isError()) return err;
        }
        // The antenna, where the board can switch it (the Tab5: its internal one or the MMCX).
        if (board().wifi.antenna.isValid()) {
                Config::Param antenna;
                antenna.key = KeyAntenna;
                antenna.type = Config::Type::Enum;
                antenna.defaultValue = "internal";
                antenna.help = "The antenna Wi-Fi uses: the built-in one, or the external connector's";
                antenna.choices = "internal|external";
                auto [id, err] = SysConf::declareKernel(antenna);
                if (err.isError()) return err;
                SpinLock::Locker l(m.statusLock);
                m.status.antennaSwitch = true;
        }
        // Its power saving (devplan/network.md §38.3 step 9): ESP-IDF's modem sleep, which holds
        // frames for it until a beacon wakes it (tens to hundreds of ms inbound).
        Config::Param ps;
        ps.key = KeyPowerSave;
        ps.type = Config::Type::Enum;
        ps.defaultValue = "auto";
        ps.help = "Wi-Fi's power saving: auto (off on external power, light on battery), off (the quickest "
                  "answers), light (wakes for each beacon's traffic map: inbound about 60 ms), deep (wakes less "
                  "often: slower still)";
        ps.choices = "auto|off|light|deep";
        if (auto [psId, psErr] = SysConf::declareKernel(ps); psErr.isError()) return psErr;
        // The saved networks (§38.5): Wi-Fi's, whichever interface joins them.
        if (Error saved = WifiNetworks::declare(); saved.isError()) return saved;
        Error err = NetDevice::add(d);
        if (err.isOk()) err = m.watcher.start(StringView("net/wlan0"), &WifiDevice::settingsChanged, &d);
        Task::Config tc;
        tc.name = "wlan0";
        tc.stackBytes = 4096;
        tc.priority = CONFIG_BMDS_NET_PRIORITY;
        if (err.isOk()) err = m.reader.start(tc, readerEntry, &d);
        tc.name = "wlan0c";
        tc.priority = 3;
        m.controlWake.release(); // the settings read once at start: a saved network joined at boot
        if (err.isOk()) err = m.control.start(tc, controlEntry, &d);
        return err;
}

WifiDevice *WifiDevice::instance() {
        return wlan.isCreated() ? wlan.ptr() : nullptr;
}

WifiDevice::WifiDevice() = default;

void WifiDevice::settingsChanged(void *arg) {
        static_cast<WifiDevice *>(arg)->_impl->controlWake.release();
        return;
}

namespace {

        // ESP-IDF's wifi_auth_mode_t as ours: open 0, WEP 1, WPA 2, WPA2 3, WPA/WPA2 4, WPA2
        // enterprise 5, WPA3 6, WPA2/WPA3 7, WAPI 8, OWE 9, WPA3 enterprise 192-bit 10, WPA3 SAE
        // extended key 11, its mixed mode 12, DPP 13, WPA3 enterprise 14, WPA2/WPA3 enterprise 15.
        NetDevice::Security securityOf(uint64_t auth) {
                using S = NetDevice::Security;
                static constexpr S Map[] = {S::Open,     S::Wep,        S::Wpa,        S::Wpa2,
                                            S::Wpa2,     S::Enterprise, S::Wpa3,       S::Wpa2Wpa3,
                                            S::Other,    S::Other,      S::Enterprise, S::Wpa3,
                                            S::Wpa2Wpa3, S::Other,      S::Enterprise, S::Enterprise};
                return auth < sizeof(Map) / sizeof(Map[0]) ? Map[auth] : S::Other;
        }

} // namespace

// ---- RPCs

namespace {

        // A request's frame: TLVs, the endpoint's name then the body (esp-hosted's compose_tlv()),
        // the body already written after them. @return The frame's length.
        size_t frameRequest(uint8_t *out, size_t body) {
                static constexpr char Endpoint[] = "RPCRsp";
                out[0] = 1;
                out[1] = 6;
                out[2] = 0;
                std::memcpy(out + 3, Endpoint, 6);
                out[9] = 2;
                out[10] = uint8_t(body);
                out[11] = uint8_t(body >> 8);
                return TlvBytes + body;
        }

        // An RPC frame's body (its second TLV).
        Span<const uint8_t> rpcBody(Span<const uint8_t> p) {
                size_t at = 0;
                while (at + 3 <= p.size()) {
                        const uint8_t t = p[at];
                        const size_t  n = size_t(p[at + 1]) | size_t(p[at + 2]) << 8;
                        if (at + 3 + n > p.size()) break;
                        if (t == 2) return p.mid(at + 3, n);
                        at += 3 + n;
                }
                return Span<const uint8_t>();
        }

        // Calls RPC @p id with the message @p build writes; the reply's payload (its response's field).
        template <typename Build>
        Result<Span<const uint8_t>> call(WifiDevice::Impl &m, uint32_t id, Build build, unsigned int timeoutMs) {
                Mutex::Locker    locker(m.rpcLock, WaitForever);
                Protobuf::Writer w{Span<uint8_t>(m.request + TlvBytes, RequestBytes - TlvBytes)}; // in place
                w.varint(1, TypeRequest);
                w.varint(2, id);
                w.varint(3, ++m.uid);
                w.begin(id);
                build(w);
                w.end();
                if (!w.ok()) return makeError<Span<const uint8_t>>(Error::Invalid);
                const size_t n = frameRequest(m.request, w.written().size());
                while (m.rpcDone.tryAcquire().isOk()) {} // a late reply's leftover
                m.awaiting.store(id + ResponseOffset, std::memory_order_release);
                Error err =
                        m.link.send(HostedLink::Interface::Serial, 0, Span<const uint8_t>(m.request, n), SendTimeoutMs);
                if (err.isOk()) err = m.rpcDone.acquire(timeoutMs);
                m.awaiting.store(0, std::memory_order_release);
                if (err.isError()) return makeError<Span<const uint8_t>>(err);
                return makeResult(
                        Protobuf::Reader::bytes(Span<const uint8_t>(m.reply, m.replyLength), id + ResponseOffset));
        }

        // A reply's `resp` (field @p field, 1 in most): 0 is ESP_OK.
        Error respOf(Span<const uint8_t> payload, uint32_t field = 1) {
                const int32_t r = int32_t(uint32_t(Protobuf::Reader::value(payload, field, 0)));
                return r == 0 ? Error(Error::Ok) : Error::fromEspErr(r);
        }

        template <typename Build> Error simple(WifiDevice::Impl &m, uint32_t id, Build build) {
                auto [p, err] = call(m, id, build, RpcTimeoutMs);
                if (err.isError()) return err;
                // The coprocessor's own error, logged as it is (Error's mapping loses Wi-Fi's codes).
                const int32_t r = int32_t(uint32_t(Protobuf::Reader::value(p, 1, 0)));
                if (r != 0) bmdsWarn("wlan0: RPC %u answered 0x%x", unsigned(id), unsigned(r));
                return respOf(p);
        }

        void none(Protobuf::Writer &) {
                return;
        }

} // namespace

// ---- The reader

void WifiDevice::readerEntry(void *arg) {
        WifiDevice &d = *static_cast<WifiDevice *>(arg);
        Impl       &m = *d._impl;
        for (;;) {
                if (!m.readerRun.load(std::memory_order_acquire)) {
                        m.readerParked.release();
                        (void)m.readerWake.acquire(WaitForever);
                        continue;
                }
                auto [bytes, err] = m.link.receive(ReceiveWaitMs);
                if (err.isError()) {
                        // The coprocessor gone (reset, power): the control task starts it again.
                        if (++m.readerErrors == MaxReaderErrors) {
                                bmdsWarn("wlan0: the coprocessor stopped answering: %s", err.desc());
                                m.readerRun.store(false, std::memory_order_release);
                                m.controlWake.release();
                        }
                        continue;
                }
                m.readerErrors = 0;
                if (bytes == 0) continue;
                (void)m.link.forEachFrame(bytes, [&](const HostedLink::Frame &f) {
                        m.framesIn.fetch_add(1, std::memory_order_relaxed);
                        bmdsDebug("wlan0: frame: interface %u.%u, type 0x%02x, flags 0x%02x, %u bytes",
                                  unsigned(f.interface), unsigned(f.number), unsigned(f.type), unsigned(f.flags),
                                  unsigned(f.payload.size()));
                        switch (f.interface) {
                                case HostedLink::Interface::Station: {
                                        // Into one of ours: the read buffer is the next read's.
                                        void          *rarg = nullptr;
                                        Mutex::Locker  held(m.receiverLock, WaitForever);
                                        const Receiver r = m.receiver;
                                        rarg = m.receiverArg;
                                        if (r == nullptr) {
                                                m.rxUnclaimed.fetch_add(1, std::memory_order_relaxed);
                                                break;
                                        }
                                        uint32_t free = m.freeBuffers.load(std::memory_order_acquire);
                                        uint32_t slot = 0;
                                        do {
                                                if (free == 0) break;
                                                slot = uint32_t(__builtin_ctz(free));
                                        } while (!m.freeBuffers.compare_exchange_weak(free, free & ~(1u << slot),
                                                                                      std::memory_order_acq_rel));
                                        if (free == 0 || f.payload.size() > FrameBytes) {
                                                m.rxNoBuffer.fetch_add(1, std::memory_order_relaxed);
                                                break;
                                        }
                                        uint8_t *buf = m.buffers + slot * FrameBytes;
                                        std::memcpy(buf, f.payload.data(), f.payload.size());
                                        RxFrame frame;
                                        frame.data = buf;
                                        frame.length = uint16_t(f.payload.size());
                                        frame.buffer = uint8_t(slot);
                                        m.rxFrames.fetch_add(1, std::memory_order_relaxed);
                                        m.rxBytes.fetch_add(f.payload.size(), std::memory_order_relaxed);
                                        const uint32_t held2 = m.rxHeld.fetch_add(1, std::memory_order_relaxed) + 1;
                                        if (held2 > m.rxHeldMax.load(std::memory_order_relaxed))
                                                m.rxHeldMax.store(held2, std::memory_order_relaxed);
                                        r(rarg, d, frame);
                                        break;
                                }
                                case HostedLink::Interface::Serial: {
                                        // Gathered until its last fragment (flag bit 0: more follow).
                                        if (m.serialLength + f.payload.size() > SerialBytes) {
                                                m.serialLength = 0;
                                                break;
                                        }
                                        std::memcpy(m.serial + m.serialLength, f.payload.data(), f.payload.size());
                                        m.serialLength += f.payload.size();
                                        if ((f.flags & 1) != 0) break;
                                        const Span<const uint8_t> body =
                                                rpcBody(Span<const uint8_t>(m.serial, m.serialLength));
                                        m.serialLength = 0;
                                        d.rpcIn(body);
                                        break;
                                }
                                case HostedLink::Interface::Private:
                                        // Its start-up event (0x22): answered with the host's
                                        // configuration, which esp-hosted 2.x and on wait for
                                        // before RPCs (and ESPInit); 1.x took it too.
                                        if (!f.payload.isEmpty() && f.payload[0] == PrivEventInit) d.answerStartup();
                                        break;
                                default: break; // others unused
                        }
                });
        }
}

// The host's answer to the start-up event, as Espressif's host sends it: no capabilities of its
// own, and the chip it expects (the board's); no throttle thresholds (its flow control off) and
// the header and RPC versions left at their first (12-byte headers, the RPC ids this driver uses).
// The reader's task.
void WifiDevice::answerStartup() {
        Impl         &m = *_impl;
        const uint8_t answer[] = {PrivEventInit, 6, TlvHostCapabilities,         1, 0,
                                  TlvChipIdSeen, 1, uint8_t(board().wifi.chipId)};
        const Error   err = m.link.send(HostedLink::Interface::Private, 0, Span<const uint8_t>(answer, sizeof(answer)),
                                        SendTimeoutMs);
        if (err.isError()) bmdsWarn("wlan0: answering the coprocessor's start-up: %s", err.desc());
        return;
}

// An RPC from the coprocessor: a reply for the call waiting, or an event. The reader's task.
void WifiDevice::rpcIn(Span<const uint8_t> body) {
        Impl          &m = *_impl;
        const uint32_t type = uint32_t(Protobuf::Reader::value(body, 1));
        const uint32_t id = uint32_t(Protobuf::Reader::value(body, 2));
        if (type == TypeResponse) {
                if (id != m.awaiting.load(std::memory_order_acquire) || body.size() > SerialBytes) return;
                std::memcpy(m.reply, body.data(), body.size());
                m.replyLength = body.size();
                m.rpcDone.release();
                return;
        }
        if (type != TypeEvent) return;
        const Span<const uint8_t> e = Protobuf::Reader::bytes(body, id);
        switch (id) {
                case EventEspInit: m.espInit.release(); break;
                case EventNoArgs:
                        if (Protobuf::Reader::value(e, 2) == StaStartEvent) m.staStarted.release();
                        break;
                case EventScanDone: m.scanDone.release(); break;
                case EventStaConnected: {
                        // 3.x may tell it again (its resync replays the station's state to the
                        // host): a repeat only refreshes the status.
                        const bool                again = m.associated.load(std::memory_order_acquire);
                        const Span<const uint8_t> c = Protobuf::Reader::bytes(e, 2);
                        {
                                SpinLock::Locker l(m.statusLock);
                                copyText(m.status.ssid, sizeof(m.status.ssid), Protobuf::Reader::bytes(c, 1));
                                const Span<const uint8_t> b = Protobuf::Reader::bytes(c, 3);
                                if (b.size() == MacAddress::Bytes)
                                        std::memcpy(m.status.bssid.bytes, b.data(), b.size());
                                m.status.channel = uint8_t(Protobuf::Reader::value(c, 4));
                                m.status.security = securityOf(Protobuf::Reader::value(c, 5));
                                if (!again) ++m.status.connects;
                        }
                        if (again) break;
                        bmdsInfo("wlan0: joined %s on channel %u", m.status.ssid, unsigned(m.status.channel));
                        m.joinedNow.store(true, std::memory_order_release); // saved by the control task
                        m.controlWake.release();
                        m.backoffMs = 2000;
                        setLink(true);
                        break;
                }
                case EventStaDisconnected: {
                        const Span<const uint8_t> c = Protobuf::Reader::bytes(e, 2);
                        const uint32_t            reason = uint32_t(Protobuf::Reader::value(c, 4));
                        {
                                SpinLock::Locker l(m.statusLock);
                                m.status.lastReason = reason;
                        }
                        if (m.associated.load(std::memory_order_acquire))
                                bmdsInfo("wlan0: left the network (reason %u)", unsigned(reason));
                        setLink(false);
                        m.controlWake.release(); // joined again after a while
                        break;
                }
                default: break;
        }
        return;
}

void WifiDevice::setLink(bool up) {
        Impl &m = *_impl;
        if (m.associated.exchange(up, std::memory_order_acq_rel) == up) return;
        m.linkChanges.fetch_add(1, std::memory_order_relaxed);
        if (m.linkHandler != nullptr) m.linkHandler(m.linkArg, *this);
        return;
}

// ---- The control task

// The coprocessor powered and reset, Wi-Fi started on it as a station.
Error WifiDevice::powerUp() {
        Impl &m = *_impl;
        Error err = m.link.start();
        if (err.isError()) return err;
        while (m.espInit.tryAcquire().isOk()) {}
        while (m.readerParked.tryAcquire().isOk()) {} // a park it told when it stopped by itself
        m.framesIn.store(0, std::memory_order_relaxed);
        m.readerRun.store(true, std::memory_order_release);
        m.readerWake.release();
        err = m.espInit.acquire(InitEventMs);
        if (err.isError()) {
                bmdsWarn("wlan0: the coprocessor didn't say it was ready (%u frames from it, %u read errors)",
                         unsigned(m.framesIn.load(std::memory_order_relaxed)), unsigned(m.readerErrors));
                powerDown();
                return err;
        }
        // Its firmware's version.
        {
                auto [v, verr] = call(m, ReqGetFwVersion, none, RpcTimeoutMs);
                if (verr.isOk()) {
                        SpinLock::Locker l(m.statusLock);
                        std::snprintf(m.status.firmware, sizeof(m.status.firmware), "%u.%u.%u",
                                      unsigned(Protobuf::Reader::value(v, 2)), unsigned(Protobuf::Reader::value(v, 3)),
                                      unsigned(Protobuf::Reader::value(v, 4)));
                }
        }
        // ESP-IDF's defaults for a C6 without PSRAM; its own flash not used (the settings are ours).
        err = simple(m, ReqWifiInit, [](Protobuf::Writer &w) {
                w.begin(1);
                w.int32(1, 10);   // static_rx_buf_num
                w.int32(2, 32);   // dynamic_rx_buf_num
                w.int32(3, 1);    // tx_buf_type: dynamic
                w.int32(4, 0);    // static_tx_buf_num
                w.int32(5, 32);   // dynamic_tx_buf_num
                w.int32(6, 0);    // cache_tx_buf_num
                w.int32(7, 0);    // csi_enable
                w.int32(8, 1);    // ampdu_rx_enable
                w.int32(9, 1);    // ampdu_tx_enable
                w.int32(10, 0);   // amsdu_tx_enable
                w.int32(11, 0);   // nvs_enable
                w.int32(12, 0);   // nano_enable
                w.int32(13, 6);   // rx_ba_win
                w.int32(14, 0);   // wifi_task_core_id
                w.int32(15, 752); // beacon_max_len
                w.int32(16, 32);  // mgmt_sbuf_num
                w.varint(17, 1);  // feature_caps: WPA3-SAE
                w.varint(18, 1);  // sta_disconnected_pm
                w.int32(19, 7);   // espnow_max_encrypt_num
                w.int32(20, int32_t(InitMagic));
                w.end();
        });
        if (err.isOk()) err = simple(m, ReqSetWifiMode, [](Protobuf::Writer &w) { w.int32(1, ModeStation); });
        while (m.staStarted.tryAcquire().isOk()) {}
        if (err.isOk()) err = simple(m, ReqWifiStart, none);
        // Started once it says so: a connect before is refused (ESP_ERR_WIFI_CONN).
        if (err.isOk() && m.staStarted.acquire(RpcTimeoutMs).isError())
                bmdsWarn("wlan0: no station-started event (joining anyway)");
        // Its station address, once Wi-Fi has started (esp_wifi_get_mac() takes an interface).
        if (err.isOk()) {
                auto [p, merr] =
                        call(m, ReqGetMacAddress, [](Protobuf::Writer &w) { w.int32(1, IfStation); }, RpcTimeoutMs);
                const Span<const uint8_t> mac = Protobuf::Reader::bytes(p, 1);
                if (merr.isOk() && mac.size() == MacAddress::Bytes) std::memcpy(m.mac.bytes, mac.data(), mac.size());
        }
        if (err.isError()) {
                bmdsWarn("wlan0: Wi-Fi didn't start on the coprocessor: %s", err.desc());
                powerDown();
                return err;
        }
        m.powered.store(true, std::memory_order_release);
        m.configured = false;
        m.appliedAntenna = -1; // set again (the board's lines may have been reset with it)
        applyAntenna();
        m.appliedPs = -1; // the coprocessor's own default (light) until set
        applyPowerSave();
        bmdsInfo("wlan0: up (coprocessor firmware %s, %02x:%02x:%02x:%02x:%02x:%02x)", m.status.firmware,
                 m.mac.bytes[0], m.mac.bytes[1], m.mac.bytes[2], m.mac.bytes[3], m.mac.bytes[4], m.mac.bytes[5]);
        if (const FirmwareSeen fn = m.firmwareSeen.load(std::memory_order_acquire); fn != nullptr) {
                char version[sizeof(m.status.firmware)];
                {
                        SpinLock::Locker l(m.statusLock);
                        std::memcpy(version, m.status.firmware, sizeof(version));
                }
                fn(m.firmwareSeenArg.load(std::memory_order_acquire), version);
        }
        return Error::Ok;
}

const char *WifiDevice::expectedFirmware() {
#ifdef BMDS_COPROCESSOR_FIRMWARE
        return BMDS_COPROCESSOR_FIRMWARE;
#else
        return "";
#endif
}

void WifiDevice::setOnBattery(bool onBattery) {
        Impl &m = *_impl;
        if (m.onBattery.exchange(onBattery, std::memory_order_acq_rel) == onBattery) return;
        m.controlWake.release(); // applyPowerSave() there: `auto` follows
        return;
}

Error WifiDevice::wake(unsigned int timeoutMs) {
        Impl &m = *_impl;
        if (const Result<bool> on = SysConf::getBool(StringView(KeyEnabled)); on.isOk() && !on.value())
                return Error::InvalidState;
        const uint32_t now = nowMs();
        m.scanAskedMs.store(now == 0 ? 1 : now, std::memory_order_release);
        m.controlWake.release();
        const uint32_t until = now + timeoutMs;
        while (!m.powered.load(std::memory_order_acquire)) {
                if (int32_t(until - nowMs()) <= 0) return Error::NotReady;
                Task::sleep(100);
        }
        return Error::Ok;
}

void WifiDevice::setFirmwareSeen(FirmwareSeen fn, void *arg) {
        _impl->firmwareSeenArg.store(arg, std::memory_order_release);
        _impl->firmwareSeen.store(fn, std::memory_order_release);
        return;
}

// The antenna the settings choose, set when it differs from the switch's (an expander pin: a bus
// write saved while nothing changed).
void WifiDevice::applyAntenna() {
        Impl            &m = *_impl;
        const BoardLine &line = board().wifi.antenna;
        if (!line.isValid()) return;
        String value;
        (void)SysConf::get(StringView(KeyAntenna), value);
        const int8_t external = value.view() == "external" ? 1 : 0;
        if (external == m.appliedAntenna) return;
        if (BoardLines::set(line, external != 0, 100).isError()) {
                bmdsWarn("wlan0: the antenna switch didn't answer");
                return;
        }
        m.appliedAntenna = external;
        SpinLock::Locker l(m.statusLock);
        m.status.externalAntenna = external != 0;
        return;
}

// The power saving the settings choose, set on the coprocessor when it differs (it starts at
// ESP-IDF's default, light). `auto` is off until BMDS knows when it runs on a battery.
void WifiDevice::applyPowerSave() {
        Impl &m = *_impl;
        if (!m.powered.load(std::memory_order_acquire)) return;
        String value;
        (void)SysConf::get(StringView(KeyPowerSave), value);
        const StringView v = value.view();
        // wifi_ps_type_t: WIFI_PS_NONE 0, WIFI_PS_MIN_MODEM 1, WIFI_PS_MAX_MODEM 2.
        const bool   automatic = v != "off" && v != "light" && v != "deep";
        const int8_t type = v == "light"                                               ? 1
                            : v == "deep"                                              ? 2
                            : automatic && m.onBattery.load(std::memory_order_acquire) ? 1
                                                                                       : 0;
        if (type == m.appliedPs) return;
        const Error err = simple(m, ReqWifiSetPs, [type](Protobuf::Writer &w) { w.int32(1, type); });
        if (err.isError()) {
                bmdsWarn("wlan0: power saving not set: %s", err.desc());
                return;
        }
        static constexpr const char *Names[] = {"off", "light", "deep"};
        if (m.appliedPs >= 0) bmdsInfo("wlan0: power saving %s%s", Names[type], automatic ? " (auto)" : "");
        m.appliedPs = type;
        SpinLock::Locker l(m.statusLock);
        m.status.powerSave = uint8_t(type);
        return;
}

void WifiDevice::powerDown() {
        Impl &m = *_impl;
        // The reader parked first, however long its read takes (a coprocessor restarting makes each
        // transfer time out): the link stopped under it would free what it waits on. One that
        // stopped by itself (readerRun already false) touches the link no more.
        if (m.readerRun.exchange(false, std::memory_order_acq_rel) &&
            m.readerParked.acquire(ReceiveWaitMs + 500).isError()) {
                bmdsWarn("wlan0: waiting for the reader to stop");
                (void)m.readerParked.acquire(WaitForever);
        }
        m.link.stop();
        m.powered.store(false, std::memory_order_release);
        m.configured = false;
        setLink(false);
        return;
}

// The network the settings name, set and joined.
Error WifiDevice::join(const char *ssid, const char *pass) {
        Impl &m = *_impl;
        Error err = simple(m, ReqWifiSetConfig, [&](Protobuf::Writer &w) {
                w.int32(1, IfStation);
                w.begin(2); // wifi_config
                w.begin(2); // sta
                w.bytes(1, Span<const uint8_t>(reinterpret_cast<const uint8_t *>(ssid), std::strlen(ssid)));
                w.bytes(2, Span<const uint8_t>(reinterpret_cast<const uint8_t *>(pass), std::strlen(pass)));
                w.int32(3, AllChannels);
                w.begin(9);       // threshold
                w.int32(1, -127); // any signal (0 would be read as a floor of 0 dBm)
                w.int32(2, pass[0] != '\0' ? AuthWpa2Psk : 0);
                w.end();
                w.begin(10); // pmf_cfg
                w.varint(1, 1);
                w.end();
                // sae_pwe_h2e left at 0 (the coprocessor's default). Its enum is UNSPECIFIED, HUNT_AND_PECK,
                // HASH_TO_ELEMENT, BOTH: 2, which ESP-IDF's comment calls BOTH, is hash-to-element only, and
                // WPA2 networks then had "no compatible security" (reason 210).
                w.end();
                w.end();
        });
        // Refused for a moment after the configuration is set (ESP_ERR_WIFI_CONN, 0x3007, seen every
        // first time): asked again shortly, rather than after the rejoin's wait.
        for (unsigned int i = 0; err.isOk() && i < ConnectTries; ++i) {
                auto [p, cerr] = call(m, ReqWifiConnect, none, RpcTimeoutMs);
                if (cerr.isError()) return cerr;
                const int32_t r = int32_t(uint32_t(Protobuf::Reader::value(p, 1, 0)));
                if (r == 0) return Error::Ok;
                if (r != EspErrWifiConn || i + 1 == ConnectTries) {
                        bmdsWarn("wlan0: RPC %u answered 0x%x", unsigned(ReqWifiConnect), unsigned(r));
                        return Error::fromEspErr(r);
                }
                Task::sleep(ConnectRetryMs);
        }
        return err;
}

void WifiDevice::controlEntry(void *arg) {
        WifiDevice &d = *static_cast<WifiDevice *>(arg);
        Impl       &m = *d._impl;
        uint32_t    retryAtMs = 0; // a failed power-up tried again then
        for (;;) {
                // Woken by the settings, a lost network, a scan's ask, or a time due.
                uint32_t       wait = WaitForever;
                const uint32_t now = nowMs();
                for (uint32_t due : {m.reconnectAtMs, retryAtMs, m.pickNeeded ? m.lookAtMs : 0u}) {
                        if (due == 0) continue;
                        const uint32_t w = int32_t(due - now) > 0 ? due - now : 1;
                        if (wait == WaitForever || w < wait) wait = w;
                }
                const uint32_t asked = m.scanAskedMs.load(std::memory_order_acquire);
                if (asked != 0 && now - asked < ScanKeepsPowerMs) {
                        const uint32_t w = ScanKeepsPowerMs - (now - asked);
                        if (wait == WaitForever || w < wait) wait = w;
                }
                if (m.associated.load(std::memory_order_acquire) && (wait == WaitForever || wait > SignalMs))
                        wait = SignalMs; // the signal's next look
                (void)m.controlWake.acquire(wait);
                d.refreshSignal();
                while (m.controlWake.tryAcquire().isOk()) {}
                // A network just joined: saved with the passphrase that joined it (§38.5), made the
                // one joined last. Its slot's other settings (joining by itself, priority) kept.
                const bool joined = m.joinedNow.exchange(false, std::memory_order_acq_rel);
                if (joined) m.tries = 0;
                if (joined && m.appliedSsid[0] != '\0') {
                        Error err = WifiNetworks::save(StringView(m.appliedSsid), StringView(m.appliedPass), -1);
                        if (err.isOk()) err = WifiNetworks::markJoined(StringView(m.appliedSsid));
                        if (err == Error::Full)
                                bmdsWarn("wlan0: %s not saved: 16 networks are saved, each allowed to join by itself",
                                         m.appliedSsid);
                        else if (err.isError())
                                bmdsWarn("wlan0: %s not saved: %s", m.appliedSsid, err.desc());
                }
                // A firmware update's end: off, then up below (on the slot it set to boot).
                const bool restarting = m.restartAsked.exchange(false, std::memory_order_acq_rel);
                if (restarting && m.powered.load(std::memory_order_acquire)) {
                        bmdsInfo("wlan0: restarting the coprocessor");
                        d.powerDown();
                }

                const Result<bool> enabled = SysConf::getBool(StringView(KeyEnabled));
                const Result<bool> autoSetting = SysConf::getBool(StringView(KeyAutoJoin));
                const bool         autoOn = !autoSetting.isOk() || autoSetting.value();
                String             ssid;
                (void)SysConf::get(StringView(KeySsid), ssid);
                const uint32_t t = nowMs();
                // Another network chosen (or none): picking starts over, at once with none chosen.
                if (std::strcmp(m.chosen, ssid.cStr()) != 0) {
                        std::snprintf(m.chosen, sizeof(m.chosen), "%s", ssid.cStr());
                        m.picked[0] = '\0';
                        m.tries = 0;
                        m.backoffMs = 2000;
                        m.lookAtMs = 0;
                        m.lookBackoffMs = FirstLookMs;
                        m.pickNeeded = ssid.isEmpty();
                }
                if (!autoOn) {
                        m.pickNeeded = false;
                        m.picked[0] = '\0';
                } else if (!m.autoWasOn && m.chosen[0] == '\0' && !m.associated.load(std::memory_order_acquire)) {
                        m.pickNeeded = true; // turned on again with none chosen: looked for at once
                        m.lookAtMs = 0;
                        m.lookBackoffMs = FirstLookMs;
                }
                m.autoWasOn = autoOn;
                const bool     lookDue = autoOn && m.pickNeeded && (m.lookAtMs == 0 || int32_t(m.lookAtMs - t) <= 0);
                const char    *target = m.picked[0] != '\0' ? m.picked : m.chosen;
                const uint32_t scan = m.scanAskedMs.load(std::memory_order_acquire);
                const bool     scanning = scan != 0 && t - scan < ScanKeepsPowerMs;
                const bool wanted = (!enabled.isOk() || enabled.value()) && (target[0] != '\0' || scanning || lookDue);
                {
                        SpinLock::Locker l(m.statusLock);
                        m.status.enabled = !enabled.isOk() || enabled.value();
                        m.status.autoJoin = autoOn;
                        m.status.looking = autoOn && m.pickNeeded && target[0] == '\0';
                        m.status.lookAtMs = m.lookAtMs;
                }
                d.applyAntenna();
                if (m.readerRun.load(std::memory_order_acquire)) d.applyPowerSave();
                if (m.powered.load(std::memory_order_acquire) && !m.readerRun.load(std::memory_order_acquire))
                        d.powerDown(); // the coprocessor stopped answering: started again below
                if (!wanted) {
                        if (target[0] == '\0') {
                                SpinLock::Locker l(m.statusLock);
                                m.status.ssid[0] = '\0'; // joining nothing
                        }
                        if (m.powered.load(std::memory_order_acquire)) {
                                bmdsInfo("wlan0: off");
                                d.powerDown();
                        }
                        m.reconnectAtMs = 0;
                        continue;
                }
                if (!m.powered.load(std::memory_order_acquire)) {
                        if (retryAtMs != 0 && int32_t(retryAtMs - t) > 0) continue;
                        if (d.powerUp().isError()) {
                                retryAtMs = nowMs() + RetryPowerMs;
                                if (retryAtMs == 0) retryAtMs = 1;
                                continue;
                        }
                        retryAtMs = 0;
                        if (m.updating.load(std::memory_order_acquire)) m.restarted.release();
                }
                // A network to join by itself: looked for while not associated.
                if (lookDue && !m.associated.load(std::memory_order_acquire)) {
                        d.pickNetwork(m.chosen);
                        target = m.picked[0] != '\0' ? m.picked : m.chosen;
                        if (target[0] == '\0') m.controlWake.release(); // none: off until the next look
                }
                // The network: set again when it changed; joined when not associated.
                String pass;
                if (target[0] != '\0') (void)WifiNetworks::passphrase(StringView(target), pass); // none: open
                const bool changed = !m.configured || std::strcmp(m.appliedSsid, target) != 0 ||
                                     std::strcmp(m.appliedPass, pass.cStr()) != 0;
                if (changed && m.associated.load(std::memory_order_acquire)) {
                        (void)simple(m, ReqWifiDisconnect, none);
                        d.setLink(false);
                }
                if (target[0] == '\0') {
                        m.reconnectAtMs = 0;
                        continue;
                }
                if (m.associated.load(std::memory_order_acquire) && !changed) continue;
                if (!changed && m.reconnectAtMs != 0 && int32_t(m.reconnectAtMs - t) > 0) continue;
                // Lost, and not back after its tries: another looked for (the chosen one first).
                if (!changed && autoOn && m.tries >= TriesBeforePick && !m.pickNeeded) {
                        bmdsInfo("wlan0: %s not back after %u tries: looking for a saved network", target, m.tries);
                        m.pickNeeded = true;
                        m.lookAtMs = 0;
                        m.picked[0] = '\0';
                        m.tries = 0;
                        m.controlWake.release();
                        continue;
                }
                std::snprintf(m.appliedSsid, sizeof(m.appliedSsid), "%s", target);
                std::snprintf(m.appliedPass, sizeof(m.appliedPass), "%s", pass.cStr());
                m.configured = true;
                {
                        SpinLock::Locker l(m.statusLock);
                        std::snprintf(m.status.ssid, sizeof(m.status.ssid), "%s", target);
                }
                ++m.tries;
                const Error err = d.join(m.appliedSsid, m.appliedPass);
                if (err.isError()) bmdsWarn("wlan0: joining %s: %s", m.appliedSsid, err.desc());
                // Tried again after a while unless it joins (the connected event clears the wait).
                m.reconnectAtMs = nowMs() + m.backoffMs;
                if (m.reconnectAtMs == 0) m.reconnectAtMs = 1;
                m.backoffMs = m.backoffMs * 2 > MaxBackoffMs ? MaxBackoffMs : m.backoffMs * 2;
        }
}

// The network to join by itself (§38.5): the networks around scanned; the chosen one if it is there,
// else the saved one that may join by itself, of the highest priority, the strongest of those. None:
// looked for again later (30 s, doubling to 5 min), the coprocessor off meanwhile unless wanted.
void WifiDevice::pickNetwork(const char *chosen) {
        Impl &m = *_impl;
        if (m.scanLock.tryLock().isError()) return; // a scan of someone else's: looked for next time
        auto [n, err] = scanPowered(Span<AccessPoint>(m.pickAps, PickAccessPoints), nowMs() + 15'000);
        m.scanLock.unlock();
        WifiNetworks::Saved saved[WifiNetworks::MaxSaved];
        const size_t        count =
                err.isOk() ? WifiNetworks::list(Span<WifiNetworks::Saved>(saved, WifiNetworks::MaxSaved)) : 0;
        const char *best = nullptr;
        int32_t     bestPriority = 0;
        for (size_t i = 0; err.isOk() && i < n && best != chosen; ++i) { // strongest first
                const char *name = m.pickAps[i].network;
                if (name[0] == '\0') continue;
                if (chosen[0] != '\0' && std::strcmp(name, chosen) == 0) {
                        best = chosen;
                        break;
                }
                for (size_t k = 0; k < count; ++k) {
                        if (!saved[k].autoJoin || std::strcmp(saved[k].ssid, name) != 0) continue;
                        if (best == nullptr || saved[k].priority > bestPriority) {
                                best = saved[k].ssid;
                                bestPriority = saved[k].priority;
                        }
                }
        }
        if (best == nullptr) {
                m.lookAtMs = nowMs() + m.lookBackoffMs;
                if (m.lookAtMs == 0) m.lookAtMs = 1;
                bmdsInfo("wlan0: %s; looking again in %u s",
                         err.isError() ? "no scan" : "no saved network around may join by itself",
                         unsigned(m.lookBackoffMs / 1000));
                m.lookBackoffMs = m.lookBackoffMs * 2 > MaxLookMs ? MaxLookMs : m.lookBackoffMs * 2;
                return;
        }
        m.pickNeeded = false;
        m.lookBackoffMs = FirstLookMs;
        m.tries = 0;
        m.backoffMs = 2000;
        m.reconnectAtMs = 0;
        if (best == chosen) {
                m.picked[0] = '\0';
        } else {
                std::snprintf(m.picked, sizeof(m.picked), "%.32s", best);
                bmdsInfo("wlan0: joining saved network %s by itself", m.picked);
        }
        return;
}

// ---- Scans and status

Result<size_t> WifiDevice::scan(Span<AccessPoint> out, unsigned int timeoutMs) {
        Impl &m = *_impl;
        if (const Result<bool> on = SysConf::getBool(StringView(KeyEnabled)); on.isOk() && !on.value())
                return makeError<size_t>(Error::InvalidState);
        const uint32_t until = nowMs() + timeoutMs;
        Mutex::Locker  one(m.scanLock, timeoutMs);
        if (!one.isLocked()) return makeError<size_t>(Error::Timeout);
        // Powered for it, if it wasn't (and kept up a while, for the next).
        uint32_t now = nowMs();
        m.scanAskedMs.store(now == 0 ? 1 : now, std::memory_order_release);
        m.controlWake.release();
        while (!m.powered.load(std::memory_order_acquire)) {
                if (int32_t(until - nowMs()) <= 0) return makeError<size_t>(Error::NotReady);
                Task::sleep(100);
        }
        return scanPowered(out, until);
}

// A scan on the coprocessor, up: the scan lock held. The control task's and scan()'s.
Result<size_t> WifiDevice::scanPowered(Span<AccessPoint> out, uint32_t until) {
        Impl &m = *_impl;
        while (m.scanDone.tryAcquire().isOk()) {}
        Error err = simple(m, ReqWifiScanStart, [](Protobuf::Writer &w) {
                w.varint(2, 0); // not blocking: its end is an event
                w.int32(3, 0);  // the default configuration
        });
        if (err.isOk()) {
                const int32_t left = int32_t(until - nowMs());
                err = m.scanDone.acquire(left > 0 ? unsigned(left) : 1);
        }
        if (err.isError()) return makeError<size_t>(err);
        auto [n, nerr] = call(m, ReqWifiScanGetApNum, none, RpcTimeoutMs);
        if (nerr.isError()) return makeError<size_t>(nerr);
        const uint32_t found = uint32_t(Protobuf::Reader::value(n, 2));
        const uint32_t want = found < out.size() ? found : uint32_t(out.size());
        if (want == 0) return makeResult<size_t>(0);
        auto [r, rerr] =
                call(m, ReqWifiScanGetApRecords, [&](Protobuf::Writer &w) { w.int32(1, int32_t(want)); }, RpcTimeoutMs);
        if (rerr.isError()) return makeError<size_t>(rerr);
        Protobuf::Reader        records(r);
        Protobuf::Reader::Field f;
        size_t                  count = 0;
        while (count < out.size() && records.next(f)) {
                if (f.number != 3 || f.wire != 2) continue;
                AccessPoint &ap = out[count++];
                ap = AccessPoint();
                const Span<const uint8_t> b = Protobuf::Reader::bytes(f.bytes, 1);
                if (b.size() == MacAddress::Bytes) std::memcpy(ap.bssid.bytes, b.data(), b.size());
                copyText(ap.network, sizeof(ap.network), Protobuf::Reader::bytes(f.bytes, 2));
                ap.channel = uint8_t(Protobuf::Reader::value(f.bytes, 3));
                ap.rssi = int8_t(int32_t(uint32_t(Protobuf::Reader::value(f.bytes, 5))));
                ap.security = securityOf(Protobuf::Reader::value(f.bytes, 6));
        }
        return makeResult(count);
}

// ---- Firmware updates

namespace {

        // Fills @p out from @p source as far as it goes (short only at the image's end).
        Result<size_t> fill(WifiDevice::ImageSource source, void *arg, Span<uint8_t> out) {
                size_t got = 0;
                while (got < out.size()) {
                        auto [n, err] = source(arg, out.mid(got, out.size() - got));
                        if (err.isError()) return makeError<size_t>(err);
                        if (n == 0) break;
                        got += n;
                }
                return makeResult(got);
        }

        // An OTA call's answer: the coprocessor's own refusal logged, as `simple()` does.
        Error otaCall(WifiDevice::Impl &m, uint32_t id, Span<const uint8_t> data) {
                auto [p, err] = call(
                        m, id,
                        [&](Protobuf::Writer &w) {
                                if (!data.isEmpty()) w.bytes(1, data);
                        },
                        OtaTimeoutMs);
                if (err.isError()) return err;
                const int32_t r = int32_t(uint32_t(Protobuf::Reader::value(p, 1, 0)));
                if (r != 0) bmdsWarn("wlan0: firmware update: RPC %u answered 0x%x", unsigned(id), unsigned(r));
                return r == 0 ? Error(Error::Ok) : Error(Error::IoError);
        }

} // namespace

Error WifiDevice::updateFirmware(ImageSource source, void *arg, Progress progress, void *progressArg) {
        Impl &m = *_impl;
        if (const Result<bool> on = SysConf::getBool(StringView(KeyEnabled)); on.isOk() && !on.value())
                return Error::InvalidState;
        bool idle = false;
        if (!m.updating.compare_exchange_strong(idle, true, std::memory_order_acq_rel)) return Error::Busy;
        struct Ending {
                        std::atomic<bool> &flag;
                        uint8_t           *chunk = nullptr;
                        ~Ending() {
                                if (chunk != nullptr) Memory::free(chunk);
                                flag.store(false, std::memory_order_release);
                        }
        } ending{m.updating};
        // Powered for it (kept up as a scan keeps it).
        const auto keepUp = [&m] {
                const uint32_t now = nowMs();
                m.scanAskedMs.store(now == 0 ? 1 : now, std::memory_order_release);
                return;
        };
        keepUp();
        m.controlWake.release();
        const uint32_t until = nowMs() + RestartWaitMs;
        while (!m.powered.load(std::memory_order_acquire)) {
                if (int32_t(until - nowMs()) <= 0) return Error::NotReady;
                Task::sleep(100);
        }
        ending.chunk = static_cast<uint8_t *>(Memory::alloc(MemSpace::Psram, OtaChunk));
        if (ending.chunk == nullptr) return Error::NoMem;
        const Span<uint8_t> chunk(ending.chunk, OtaChunk);

        // An ESP-IDF app image: its header's magic, its description's (its version, logged).
        auto [n, rerr] = fill(source, arg, chunk);
        if (rerr.isError()) return rerr;
        static constexpr size_t DescAt = 0x20;
        uint32_t                descMagic = 0;
        if (n >= DescAt + 48) std::memcpy(&descMagic, chunk.data() + DescAt, sizeof(descMagic));
        if (n < DescAt + 48 || chunk[0] != 0xE9 || descMagic != 0xABCD5432) return Error::Invalid;
        char version[33];
        copyText(version, sizeof(version), chunk.mid(DescAt + 16, 32));
        bmdsInfo("wlan0: updating the coprocessor from %s to %s", status().firmware, version);

        Error  err = otaCall(m, ReqOtaBegin, Span<const uint8_t>());
        size_t written = 0;
        while (err.isOk() && n > 0) {
                err = otaCall(m, ReqOtaWrite, Span<const uint8_t>(chunk.data(), n));
                if (err.isError()) break;
                written += n;
                keepUp();
                if (progress != nullptr) progress(progressArg, written);
                auto [more, merr] = fill(source, arg, chunk);
                if (merr.isError()) err = merr;
                n = more;
        }
        if (err.isError()) {
                // The slot half-written is never booted; the coprocessor restarted to forget it.
                bmdsWarn("wlan0: firmware update failed after %u bytes: %s", unsigned(written), err.desc());
                m.restartAsked.store(true, std::memory_order_release);
                m.controlWake.release();
                return err;
        }
        err = otaCall(m, ReqOtaEnd, Span<const uint8_t>()); // checks the image; 1.x then restarts
        if (err.isError()) {
                bmdsWarn("wlan0: the coprocessor refused the image (%u bytes)", unsigned(written));
                m.restartAsked.store(true, std::memory_order_release);
                m.controlWake.release();
                return err;
        }
        (void)call(m, ReqOtaActivate, none, RpcTimeoutMs); // 2.x: boots it next (1.x: done already)

        // Restarted into it, then up again.
        while (m.restarted.tryAcquire().isOk()) {}
        keepUp();
        m.restartAsked.store(true, std::memory_order_release);
        m.controlWake.release();
        if (m.restarted.acquire(RestartWaitMs).isError()) return Error::Timeout;
        bmdsInfo("wlan0: the coprocessor runs %s", status().firmware);
        return Error::Ok;
}

WifiDevice::Status WifiDevice::status() {
        Impl &m = *_impl;
        if (m.associated.load(std::memory_order_acquire)) {
                auto [p, err] = call(m, ReqWifiStaGetApInfo, none, RpcTimeoutMs);
                if (err.isOk()) {
                        const Span<const uint8_t> ap = Protobuf::Reader::bytes(p, 2);
                        SpinLock::Locker          l(m.statusLock);
                        m.status.rssi = int8_t(int32_t(uint32_t(Protobuf::Reader::value(ap, 5))));
                        m.status.channel = uint8_t(Protobuf::Reader::value(ap, 3));
                }
        }
        SpinLock::Locker l(m.statusLock);
        Status           s = m.status;
        s.powered = m.powered.load(std::memory_order_acquire);
        s.associated = m.associated.load(std::memory_order_acquire);
        return s;
}

// ---- NetDevice

MacAddress WifiDevice::address() const {
        return _impl->mac;
}

Error WifiDevice::setAddress(const MacAddress &address) {
        return address == _impl->mac ? Error(Error::Ok) : Error(Error::NotSupported);
}

Error WifiDevice::setMulticast(Span<const MacAddress>) {
        return Error::Ok; // the coprocessor passes up what its station receives
}

bool WifiDevice::radio(Radio &out) const {
        Impl            &m = *_impl;
        SpinLock::Locker l(m.statusLock);
        std::snprintf(out.network, sizeof(out.network), "%s", m.status.ssid);
        out.joined = m.associated.load(std::memory_order_acquire);
        out.rssi = out.joined ? m.status.rssi : 0;
        return true;
}

// The signal while joined, every SignalMs (it has no event): the status, and the interfaces'
// watchers told when its bars would change.
void WifiDevice::refreshSignal() {
        Impl &m = *_impl;
        if (!m.associated.load(std::memory_order_acquire)) return;
        auto [p, err] = call(m, ReqWifiStaGetApInfo, none, RpcTimeoutMs);
        if (err.isError()) return;
        const int8_t rssi = int8_t(int32_t(uint32_t(Protobuf::Reader::value(Protobuf::Reader::bytes(p, 2), 5))));
        int8_t       was;
        {
                SpinLock::Locker l(m.statusLock);
                was = m.status.rssi;
                m.status.rssi = rssi;
        }
        if (NetStatus::signalBars(was) != NetStatus::signalBars(rssi)) {
                NetStatus::noteChange();
                NetStack::wake();
        }
        return;
}

NetDevice::Link WifiDevice::link() const {
        Link l;
        l.up = _impl->associated.load(std::memory_order_acquire);
        return l;
}

NetDevice::Counters WifiDevice::counters() const {
        const Impl &m = *_impl;
        Counters    c;
        c.rxFrames = m.rxFrames.load(std::memory_order_relaxed);
        c.rxBytes = m.rxBytes.load(std::memory_order_relaxed);
        c.txFrames = m.txFrames.load(std::memory_order_relaxed);
        c.txBytes = m.txBytes.load(std::memory_order_relaxed);
        c.rxNoBuffer = m.rxNoBuffer.load(std::memory_order_relaxed);
        c.rxUnclaimed = m.rxUnclaimed.load(std::memory_order_relaxed);
        c.txErrors = m.txErrors.load(std::memory_order_relaxed);
        c.txFull = m.txFull.load(std::memory_order_relaxed);
        c.linkChanges = m.linkChanges.load(std::memory_order_relaxed);
        c.rxHeld = m.rxHeld.load(std::memory_order_relaxed);
        c.rxHeldMax = m.rxHeldMax.load(std::memory_order_relaxed);
        return c;
}

void WifiDevice::setReceiver(Receiver fn, void *arg) {
        Mutex::Locker held(_impl->receiverLock, WaitForever); // a call under way finishes first
        _impl->receiver = fn;
        _impl->receiverArg = arg;
        return;
}

NetDevice::Receiver WifiDevice::receiver(void *&arg) const {
        arg = _impl->receiverArg;
        return _impl->receiver;
}

void WifiDevice::setLinkHandler(LinkHandler handler, void *arg) {
        _impl->linkArg = arg;
        _impl->linkHandler = handler;
        return;
}

void WifiDevice::setTxDone(TxDone done, void *arg) {
        _impl->txDoneArg = arg;
        _impl->txDone = done;
        return;
}

void WifiDevice::release(const RxFrame &frame) {
        if (frame.buffer >= RxBuffers) return;
        _impl->rxHeld.fetch_sub(1, std::memory_order_relaxed);
        _impl->freeBuffers.fetch_or(1u << frame.buffer, std::memory_order_acq_rel);
        return;
}

Result<uint32_t> WifiDevice::transmit(Span<const uint8_t> frame, uint32_t flags, unsigned int timeoutMs) {
        return transmit(Span<const Span<const uint8_t>>(&frame, 1), flags, timeoutMs);
}

Result<uint32_t> WifiDevice::transmit(Span<const Span<const uint8_t>> pieces, uint32_t, unsigned int timeoutMs) {
        Impl &m = *_impl;
        if (!m.associated.load(std::memory_order_acquire)) return makeError<uint32_t>(Error::NotReady);
        size_t bytes = 0;
        for (const Span<const uint8_t> &p : pieces) bytes += p.size();
        const Error err = m.link.send(HostedLink::Interface::Station, 0, pieces, timeoutMs);
        if (err.isError()) {
                (err == Error::Timeout ? m.txFull : m.txErrors).fetch_add(1, std::memory_order_relaxed);
                return makeError<uint32_t>(err);
        }
        m.txFrames.fetch_add(1, std::memory_order_relaxed);
        m.txBytes.fetch_add(bytes, std::memory_order_relaxed);
        return makeResult<uint32_t>(0);
}

Result<uint32_t> WifiDevice::transmitInPlace(Span<const Span<const uint8_t>> pieces, uint32_t flags, void *token,
                                             unsigned int timeoutMs) {
        // Copied into the transfer's buffer: the pieces are the caller's again at once.
        auto r = transmit(pieces, flags, timeoutMs);
        if (r.isOk() && _impl->txDone != nullptr) _impl->txDone(_impl->txDoneArg, token);
        return r;
}

BMDS_NAMESPACE_END
