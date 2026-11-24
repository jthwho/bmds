/**
 * @file      netdevice.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * A network device, any kind (devplan/tab5.md §3.7): what the IP stack, the commands and the
 * statistics need of Ethernet and Wi-Fi alike.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <bmds/config.h>
#include <bmds/error.h>
#include <bmds/ethernet.h>
#include <bmds/result.h>
#include <bmds/span.h>
#include <bmds/stringview.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief A time on a 1588 clock: seconds and nanoseconds.
 *
 * @par Thread Safety
 * A value type.
 */
struct PtpTime {
                uint64_t seconds = 0;     ///< 48 bits on the wire.
                uint32_t nanoseconds = 0; ///< Below 1e9.

                /** @brief Returns the time as nanoseconds (to year 2262). */
                constexpr int64_t toNs() const {
                        return static_cast<int64_t>(seconds) * 1'000'000'000 + static_cast<int64_t>(nanoseconds);
                }

                /** @brief Returns @p ns (at least 0) as a time. */
                static constexpr PtpTime fromNs(int64_t ns) {
                        if (ns < 0) ns = 0;
                        return {static_cast<uint64_t>(ns / 1'000'000'000), static_cast<uint32_t>(ns % 1'000'000'000)};
                }
};

/**
 * @brief Who a stamped frame's departure time goes to (`NetDevice::transmitStamped()`).
 *
 * `stamped()` is called from whichever task reclaims the frame (a sender's or the device's), not
 * with the driver's locks held; it must not block.
 */
class TxStampSink {
        public:
                /** @brief Frame @p ticket, sent with @p cookie, left at @p time. @nonblocking */
                virtual void stamped(uint32_t cookie, uint32_t ticket, const PtpTime &time) = 0;

        protected:
                ~TxStampSink() = default;
};

/**
 * @brief A network device: 802.3 frames in and out, its link, its address and multicast groups,
 *        its counters (devplan/tab5.md §3.7). `EthernetDevice` is one; Wi-Fi's station is another.
 *        What only one kind has (Ethernet's 1588 clock and real-time flows, its PHY) stays that
 *        kind's: `kind()` tells which a device is.
 *
 * Received frames go to one receiver without a copy: it gets the device's buffer and gives it back
 * with `release()`, at once or later, from any task. Every device is in one registry
 * (`device()`, `count()`), by the order they were added.
 *
 * @par Thread Safety
 * Thread-safe in tasks. Not ISR-safe. The registry is filled at boot.
 */
class NetDevice {
        public:
                /** @brief Devices the system can have, of every kind. */
                static constexpr size_t MaxDevices = 4;

                /**
                 * @brief Received frames a device may have out with its receiver at once, at most (a
                 *        receiver's queue is this long).
                 */
                static constexpr size_t MaxRxHeld = 32;

                /** @brief Frames a device may have queued to send at once, at most. */
                static constexpr size_t MaxTxQueued = 16;

                /** @brief A frame buffer: a whole frame and more, in whole cache lines (128 bytes). */
                static constexpr size_t BufferBytes = 1536;

                /** @brief Kinds of device. */
                enum class Kind : uint8_t {
                        Ethernet, ///< `EthernetDevice`.
                        Wifi,     ///< A Wi-Fi station.
                };

                /** @brief Transmit flags. */
                enum TxFlag : uint32_t {
                        TxStamp = 1u << 0,    ///< Record the departure time (a device with a 1588 clock).
                        TxRealTime = 1u << 1, ///< Not bulk: never waits behind the bulk limit.
                        TxPriority = 1u << 2, ///< Not bulk, not a flow's: within the priority limit.
                };

                /** @brief The link. */
                struct Link {
                                bool     up = false;
                                bool     fullDuplex = false;
                                uint16_t speedMbps = 0; ///< 0 while down.
                };

                /** @brief Counters since boot (a kind leaves at 0 what it hasn't). */
                struct Counters {
                                uint64_t rxFrames = 0;
                                uint64_t rxBytes = 0;
                                uint64_t txFrames = 0;
                                uint64_t txBytes = 0;
                                uint32_t rxErrors = 0;    ///< Frames with an error in their status (dropped).
                                uint32_t rxNoBuffer = 0;  ///< Times the ring ran out of buffers.
                                uint32_t rxMissed = 0;    ///< Frames the MAC dropped (its missed-frame counter).
                                uint32_t rxOverflow = 0;  ///< Frames lost to its receive FIFO overflowing.
                                uint32_t rxUnclaimed = 0; ///< Frames with no receiver to take them.
                                uint32_t txErrors = 0;    ///< Frames whose status reported an error.
                                uint32_t txFull = 0;      ///< Sends that waited for a free descriptor.
                                uint32_t interrupts = 0;
                                uint32_t linkChanges = 0;
                                uint32_t rxHeld = 0;           ///< Buffers receivers hold now.
                                uint32_t rxHeldMax = 0;        ///< The most they have held at once.
                                uint32_t txQueuedMax = 0;      ///< The most descriptors queued in the ring at once.
                                uint64_t rxChecksummed = 0;    ///< Frames whose checksums the MAC checked.
                                uint64_t txInPlace = 0;        ///< Frames the DMA read in place (`transmitInPlace()`).
                                uint64_t txRealTime = 0;       ///< Frames sent with `TxRealTime`.
                                uint32_t txRealTimeWaited = 0; ///< Of those, ones that found the ring full.
                                uint32_t rxBulkDropped = 0;    ///< Frames dropped as bulk held its share of buffers.
                                uint32_t rxRestarts = 0;       ///< Times the receive path wedged and the MAC was reset.
                                uint64_t rxRealTime = 0;       ///< Frames given to real-time flows.
                                uint32_t rxRealTimeDropped = 0; ///< Of those for flows, ones past a flow's depth.
                };

                /** @brief A received frame, owned by its receiver until `release()`. */
                struct RxFrame {
                                uint8_t *data = nullptr;
                                uint16_t length = 0; ///< Without the FCS.
                                uint8_t  buffer = 0; ///< The device's slot (for `release()`).
                                bool     stamped = false;
                                bool     checksummed =
                                        false; ///< The device found its IPv4 and TCP/UDP/ICMP checksums good.
                                PtpTime stamp; ///< The hardware arrival time, if `stamped`.
                };

                /**
                 * @brief Takes a received frame, on the device's task: it must not block, and must
                 *        call `release()` for the frame once (now or later). It may only read the
                 *        frame there; a receiver that writes into it releases it from another task.
                 */
                using Receiver = void (*)(void *arg, NetDevice &device, const RxFrame &frame);

                /**
                 * @brief Told that a frame sent in place (`transmitInPlace()`) is done: its buffers
                 *        are the caller's again. Runs in a sender or on the device's task, without
                 *        the driver's locks; must not block or send.
                 */
                using TxDone = void (*)(void *arg, void *token);

                /** @brief Told of a link change (`link()`), on the device's task; must not block. */
                using LinkHandler = void (*)(void *arg, NetDevice &device);

                /** @brief The most pieces a frame sent in place may have. */
                static constexpr size_t MaxInPlacePieces = 4;

                /**
                 * @brief Adds @p device to the registry (a driver's boot stage).
                 * @return `Ok`, or `Full`.
                 */
                static Error add(NetDevice &device);

                /** @brief Returns device @p index (in the order added), or `NotExist`. */
                static Result<NetDevice *> device(size_t index);

                /** @brief Returns the devices registered. */
                static size_t count();

                /** @brief Returns the device named @p name ("eth0", "wlan0"), or nullptr. */
                static NetDevice *find(StringView name);

                NetDevice() = default;
                NetDevice(const NetDevice &) = delete;
                NetDevice &operator=(const NetDevice &) = delete;

                /** @brief Returns its kind. */
                virtual Kind kind() const = 0;

                /** @brief Returns its name ("eth0", "wlan0"). */
                virtual const char *name() const = 0;

                /** @brief Returns the station address. @nonblocking */
                virtual MacAddress address() const = 0;

                /** @brief Returns the address it came with. */
                virtual MacAddress factoryAddress() const = 0;

                /**
                 * @brief Sets the station address.
                 * @return `Ok`, `Invalid` (a group or zero address), or `NotSupported`.
                 */
                virtual Error setAddress(const MacAddress &address) = 0;

                /**
                 * @brief Sets the multicast groups to receive (broadcast always is).
                 * @return `Ok`, or `Invalid` for an address that isn't a group's.
                 */
                virtual Error setMulticast(Span<const MacAddress> groups) = 0;

                /** @brief Returns the link. @nonblocking */
                virtual Link link() const = 0;

                /** @brief Returns the counters. @nonblocking */
                virtual Counters counters() const = 0;

                /** @brief Returns true if it checks received frames' checksums (`RxFrame::checksummed`). */
                virtual bool checksumsReceived() const = 0;

                /**
                 * @brief Sets the receiver of every frame (nullptr: frames are dropped and counted).
                 *        A call to the old receiver that has begun is waited for.
                 * @blocking Briefly.
                 */
                virtual void setReceiver(Receiver receiver, void *arg) = 0;

                /** @brief Returns the receiver and its argument (to pass frames on to it). */
                virtual Receiver receiver(void *&arg) const = 0;

                /** @brief Sets who is told of link changes (nullptr: nobody). */
                virtual void setLinkHandler(LinkHandler handler, void *arg) = 0;

                /** @brief Sets who is told when frames sent in place are done (before sending any). */
                virtual void setTxDone(TxDone done, void *arg) = 0;

                /** @brief Gives a received frame's buffer back. Any task. @nonblocking */
                virtual void release(const RxFrame &frame) = 0;

                /**
                 * @brief Sends @p frame (destination, source, type and payload; no FCS), copying it.
                 * @return A ticket; `Invalid` for a frame too long or short, `NotReady` while the
                 *         link is down, `Timeout`.
                 * @blocking
                 */
                virtual Result<uint32_t> transmit(Span<const uint8_t> frame, uint32_t flags,
                                                  unsigned int timeoutMs) = 0;

                /** @brief As `transmit()`, the frame gathered from @p pieces, in order. @blocking */
                virtual Result<uint32_t> transmit(Span<const Span<const uint8_t>> pieces, uint32_t flags,
                                                  unsigned int timeoutMs) = 0;

                /**
                 * @brief As `transmit()`, the device reading the pieces where they are until it
                 *        passes @p token to the `setTxDone()` function (a device that copies them
                 *        passes it at once).
                 * @return As `transmit()`. On an error the frame isn't sent and @p token isn't passed.
                 * @blocking
                 */
                virtual Result<uint32_t> transmitInPlace(Span<const Span<const uint8_t>> pieces, uint32_t flags,
                                                         void *token, unsigned int timeoutMs) = 0;

                /**
                 * @brief As `transmit()` with `TxStamp`: the departure time goes to @p sink with
                 *        @p cookie. A device without a clock sends it unstamped (`NotSupported`
                 *        isn't returned: the sink simply hears nothing).
                 * @blocking
                 */
                virtual Result<uint32_t> transmitStamped(Span<const Span<const uint8_t>> pieces, uint32_t flags,
                                                         TxStampSink &sink, uint32_t cookie, unsigned int timeoutMs) {
                        (void)sink;
                        (void)cookie;
                        return transmit(pieces, flags & ~uint32_t(TxStamp), timeoutMs);
                }

                /** @brief A radio's state (`radio()`): the network and its signal. */
                struct Radio {
                                char   network[33] = {}; ///< The network joined or being joined ("" none).
                                int8_t rssi = 0;         ///< The signal in dBm while joined (0: not known).
                                bool   joined = false;
                };

                /**
                 * @brief Fills @p out with its radio's state, if it has a radio (Wi-Fi). Called
                 *        with the IP stack's lock held: cached, never asks the device.
                 * @return True for a radio.
                 * @nonblocking
                 */
                virtual bool radio(Radio &out) const {
                        (void)out;
                        return false;
                }

                /** @brief A network's security, as a scan finds it. */
                enum class Security : uint8_t {
                        Open,       ///< None (a passphrase isn't asked for).
                        Wep,        ///< WEP.
                        Wpa,        ///< WPA (TKIP).
                        Wpa2,       ///< WPA2 personal (or WPA/WPA2).
                        Wpa2Wpa3,   ///< WPA2 or WPA3 personal, as the station can.
                        Wpa3,       ///< WPA3 personal (SAE).
                        Enterprise, ///< 802.1X: not joined by a passphrase.
                        Other,      ///< Something else (WAPI, OWE, DPP).
                };

                /** @brief Returns @p security's name ("WPA2", "open"). */
                static const char *securityName(Security security);

                /** @brief A network a scan found: one access point of it. */
                struct AccessPoint {
                                char       network[33] = {}; ///< Its SSID ("" hidden).
                                MacAddress bssid;
                                uint8_t    channel = 0;
                                int8_t     rssi = 0; ///< dBm.
                                Security   security = Security::Open;
                };

                /**
                 * @brief Scans for the networks around, if it has a radio: the access points
                 *        found, strongest first, as many as @p out holds. Powers the radio for it
                 *        (and a while after) if it was off.
                 * @return The access points written; `NotSupported` (no radio), `InvalidState`
                 *         (disabled), `NotReady` (it didn't come up), `Timeout`.
                 * @blocking Several seconds (all of it at most @p timeoutMs).
                 */
                virtual Result<size_t> scan(Span<AccessPoint> out, unsigned int timeoutMs) {
                        (void)out;
                        (void)timeoutMs;
                        return makeError<size_t>(Error::NotSupported);
                }

                /** @brief Stamps of frames queued for @p sink go nowhere from now on. @blocking Briefly. */
                virtual void forgetStampSink(TxStampSink &sink) { (void)sink; }

        protected:
                ~NetDevice() = default;
};

BMDS_NAMESPACE_END
