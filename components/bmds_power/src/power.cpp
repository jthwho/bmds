/**
 * @file      power.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * The power service (devplan/power.md §2): the gauge read on a slow tick, the source and charging
 * told by the battery's current, the charge estimated from its resting voltage, the charger's
 * settings applied.
 */

#include <atomic>
#include <cstdio>
#include <cstring>
#include <new>
#include <utility>
#include <bmds/board.h>
#include <bmds/boardlines.h>
#include <bmds/configtypes.h>
#include <bmds/i2cbus.h>
#include <bmds/interrupt.h>
#include <bmds/log.h>
#include <bmds/memory.h>
#include <bmds/mutex.h>
#include <bmds/notifications.h>
#include <bmds/system.h>
#include <bmds/update.h>
#include <bmds/vfs.h>

#if CONFIG_SD_ENABLE_SDIO_SUPPORT
#include <bmds/wifidevice.h>
#endif

#include "idle.h"
#include <bmds/waitlist.h>
#include <bmds/power.h>
#include <bmds/semaphore.h>
#include <bmds/spinlock.h>
#include <bmds/staticobject.h>
#include <bmds/sysconf.h>
#include <bmds/task.h>
#include <bmds/usbdevice.h>
#include <hal/usb_serial_jtag_ll.h>

BMDS_NAMESPACE_BEGIN

namespace {

        constexpr const char *KeyCharge = "power/charge";
        constexpr const char *KeyChargeCurrent = "power/charge-current";
        constexpr const char *KeyShutdownAt = "power/shutdown-at";
        constexpr const char *KeyUsbA = "power/usb-a";
        constexpr const char *KeyExt5v = "power/ext5v";

        // Low battery (devplan/power.md §2): told at these, then off at `power/shutdown-at` (or a
        // cell this low) after a last warning's grace, unless external power comes.
        constexpr uint8_t      WarnAt[] = {15, 5};
        constexpr uint32_t     CellShutdownMv = 3100;
        constexpr unsigned int ShutdownGraceMs = 30'000;
        constexpr unsigned int StillOnMs = 3000; // after the pulses: on still, external power holds it

        // INA226 (TI): registers, big-endian 16-bit.
        constexpr uint8_t  RegConfig = 0x00, RegShunt = 0x01, RegBus = 0x02, RegMaker = 0xfe;
        constexpr uint16_t MakerTi = 0x5449;
        // 64 samples averaged, 1.1 ms each for the shunt and the bus, both continuously: a reading
        // every 141 ms, quiet enough for a 5 s tick.
        constexpr uint16_t     Ina226Config = 0x4000 | (3u << 9) | (4u << 6) | (4u << 3) | 7u;
        constexpr uint32_t     BusMicroVolts = 1250;  // a count
        constexpr int32_t      ShuntNanoVolts = 2500; // a count
        constexpr unsigned int BusMs = 50;

        // The battery's current that says where the power comes from (mA, out positive).
        constexpr int32_t      ChargingBelowMa = -20; // into it: charging (external power)
        constexpr int32_t      BatteryAboveMa = 40;   // out of it: the board runs from it
        constexpr unsigned int SmoothMs = 60'000;     // the charge's average

        struct Service {
                        I2cDevice            *gauge = nullptr;
                        Task                  task;
                        Semaphore             wake{4, 0};
                        SysConf::Watcher      settings;
                        SpinLock              lock;
                        Power::State          state;
                        uint32_t              smoothedMv = 0; // the resting voltage's average
                        std::atomic<bool>     applyAsked{true};
                        bool                  autoFast = false; // `auto`'s choice: the higher current
                        uint8_t               noComputer = 0;   // readings on external power with no computer seen
                        uint8_t               warned = 0;       // low-battery warnings told since it last charged
                        uint32_t              shutdownAtMs = 0; // the low battery's power-off then (0: none due)
                        int16_t               loggedKey = -1;   // logState()'s: the state last logged (-1: none)
                        int16_t               pendingKey = -1;  // a different one seen, waiting to settle
                        uint8_t               pendingReadings = 0;
                        Mutex                 watchLock;        // the watchers' list, and their telling
                        Power::Watcher       *watchers = nullptr;
                        std::atomic<uint32_t> changes{0};
        };

        constinit StaticObject<Service> service;
        constinit bool                  started = false;

        Error readWord(I2cDevice &d, uint8_t reg, uint16_t &out) {
                uint8_t     buf[2];
                const Error err = d.writeRead(ByteSpan(&reg, 1), WritableByteSpan(buf, 2), BusMs);
                if (err.isOk()) out = uint16_t(buf[0] << 8 | buf[1]);
                return err;
        }

        Error writeWord(I2cDevice &d, uint8_t reg, uint16_t value) {
                const uint8_t buf[3] = {reg, uint8_t(value >> 8), uint8_t(value)};
                return d.write(ByteSpan(buf, 3), BusMs);
        }

        // A change told: counted, then each watcher (the power task's).
        void tell(Service &s) {
                s.changes.fetch_add(1, std::memory_order_acq_rel);
                Mutex::Locker l(s.watchLock, WaitForever);
                for (Power::Watcher *w = s.watchers; w != nullptr; w = w->next) w->notify(w->arg);
                return;
        }

        // The charger's settings onto its lines (the task's: they are on an expander).
        // The switchable supplies onto their lines (the task's: they are on an expander).
        void applySupplies() {
                const BoardPower &p = board().power;
                const struct {
                                const BoardLine &line;
                                const char      *key;
                } supplies[] = {{p.usbA, KeyUsbA}, {p.ext5v, KeyExt5v}};
                for (const auto &supply : supplies) {
                        if (!supply.line.isValid()) continue;
                        const Result<bool> v = SysConf::getBool(StringView(supply.key));
                        if (BoardLines::set(supply.line, !v.isOk() || v.value(), 100).isError())
                                bmdsWarn("power: %s's switch didn't answer", supply.key);
                }
                return;
        }

        void applyCharger(Service &s) {
                const BoardPower &p = board().power;
                bool              on = true, fast = false;
                if (p.chargeOn.isValid()) {
                        const Result<bool> v = SysConf::getBool(StringView(KeyCharge));
                        on = !v.isOk() || v.value();
                        if (BoardLines::set(p.chargeOn, on, 100).isError())
                                bmdsWarn("power: the charger's enable didn't answer");
                }
                bool automatic = false;
                if (p.chargeFast.isValid()) {
                        String v;
                        (void)SysConf::get(StringView(KeyChargeCurrent), v);
                        automatic = v.view() == "auto";
                        fast = automatic ? s.autoFast : v.view() == "1a";
                        if (BoardLines::set(p.chargeFast, fast, 100).isError())
                                bmdsWarn("power: the charger's current didn't answer");
                }
                const uint16_t ma = fast ? p.chargeFastMa : p.chargeMa;
                bool           changed = false;
                {
                        SpinLock::Locker l(s.lock);
                        changed = s.state.chargeEnabled != on || s.state.chargeMa != ma ||
                                  s.state.chargeAuto != automatic;
                        s.state.chargeEnabled = on;
                        s.state.chargeMa = ma;
                        s.state.chargeAuto = automatic;
                }
                if (changed) tell(s);
                return;
        }

        // A computer on the console's USB port: the USB device's configured, else the USB-Serial/JTAG
        // seeing frames (a host sends one a millisecond; a charger none). Its frame number read twice.
        bool computerOnConsolePort() {
                const UsbDevice::Status d = UsbDevice::status();
                if (d.on) return d.configured;
                const uint32_t first = usb_serial_jtag_ll_get_frame_num();
                Task::sleep(3);
                return usb_serial_jtag_ll_get_frame_num() != first;
        }

        // `auto`'s current (devplan/power.md §2): the lower on battery and with a computer on the port
        // (its supply may not give more: the link would drop); the higher only after two readings on
        // external power with no computer, so a computer plugged in never meets the higher first.
        void chooseAuto(Service &s, Power::Source source) {
                const BoardPower &p = board().power;
                if (!p.chargesFromConsolePort || !p.chargeFast.isValid()) return;
                bool want = false;
                if (source == Power::Source::External && !computerOnConsolePort()) {
                        if (s.noComputer < 2) ++s.noComputer;
                        want = s.noComputer >= 2;
                } else {
                        s.noComputer = 0;
                }
                if (want == s.autoFast) return;
                s.autoFast = want;
                bmdsInfo("power: charging from USB at up to %u mA (%s)", unsigned(want ? p.chargeFastMa : p.chargeMa),
                         want                                ? "a charger"
                         : source == Power::Source::External ? "a computer"
                                                             : "on battery");
                applyCharger(s); // `auto` or not: applyCharger() reads which
                return;
        }

        void notify(const char *title, const char *body, bool critical, int32_t timeoutMs) {
                Notification n;
                n.urgency = critical ? Notification::Urgency::Critical : Notification::Urgency::Normal;
                std::snprintf(n.app, sizeof(n.app), "Power");
                std::snprintf(n.icon, sizeof(n.icon), "battery");
                std::snprintf(n.title, sizeof(n.title), "%s", title);
                std::snprintf(n.body, sizeof(n.body), "%s", body);
                n.timeoutMs = timeoutMs;
                if (Notifications::post(n, 0, nullptr).isError()) bmdsWarn("power: %s (no notification)", title);
                return;
        }

        // Low battery, on battery only: a warning at each of `WarnAt` (once, until it charges), and at
        // `power/shutdown-at` a last one, then off after the grace unless external power comes.
        void watchLow(Service &s, Power::Source source, uint8_t percent, int32_t mv) {
                const BoardPower &p = board().power;
                if (source != Power::Source::Battery) {
                        if (s.shutdownAtMs != 0) {
                                bmdsInfo("power: external power: not turning off");
                                notify("Power is back", "The board stays on.", false, Notification::DefaultTimeout);
                        }
                        s.warned = 0;
                        s.shutdownAtMs = 0;
                        return;
                }
                const Result<int32_t> at = SysConf::getInt(StringView(KeyShutdownAt));
                const int32_t         shutdownAt = at.isOk() ? at.value() : 3;
                const bool            empty = (shutdownAt > 0 && percent <= shutdownAt) ||
                                   (mv > 0 && uint32_t(mv) < CellShutdownMv * p.cells);
                const uint32_t now = uint32_t(System::uptimeUs() / 1000);
                if (empty && Power::canPowerOff()) {
                        if (s.shutdownAtMs == 0) {
                                s.shutdownAtMs = now + ShutdownGraceMs;
                                if (s.shutdownAtMs == 0) s.shutdownAtMs = 1;
                                char body[120];
                                std::snprintf(body, sizeof(body),
                                              "The battery is at %u%%: the board turns off in %u seconds unless "
                                              "it is plugged in. Save your work.",
                                              unsigned(percent), unsigned(ShutdownGraceMs / 1000));
                                bmdsWarn("power: the battery is empty (%u%%, %ld mV): off in %u s", unsigned(percent),
                                         long(mv), unsigned(ShutdownGraceMs / 1000));
                                notify("Battery empty", body, true, Notification::NoTimeout);
                        } else if (int32_t(now - s.shutdownAtMs) >= 0) {
                                bmdsWarn("power: the battery is empty: turning off");
                                (void)Power::powerOff();
                        }
                        return;
                }
                for (size_t i = 0; i < sizeof(WarnAt); ++i) {
                        if (percent > WarnAt[i] || (s.warned & (1u << i)) != 0) continue;
                        s.warned = uint8_t(s.warned | ((2u << i) - 1)); // this one and those above it
                        char body[96];
                        std::snprintf(body, sizeof(body), "%u%% left. Plug the board in to charge it.",
                                      unsigned(percent));
                        notify("Battery low", body, i + 1 == sizeof(WarnAt), Notification::DefaultTimeout);
                        break;
                }
                return;
        }

        // Readings a changed state holds before it is logged (a minute): the charger's status line
        // flickers every half minute or so while it can't charge (a laptop's port), the current
        // hovers at the thresholds as charging starts; the log tells only what stays.
        constexpr uint8_t LogSettleReadings = uint8_t(60'000 / Power::ReadMs);

        void logState(Service &s, Power::Source source, bool charging, int8_t status, int32_t mv, int32_t ma,
                      uint8_t percent) {
                const int16_t key = int16_t(uint8_t(source) | (charging ? 0x10 : 0) | ((status + 1) << 8));
                if (key == s.loggedKey) {
                        s.pendingKey = -1; // back to what was logged: nothing to tell
                        return;
                }
                if (s.loggedKey >= 0) { // the first reading is logged at once
                        if (key != s.pendingKey) {
                                s.pendingKey = key;
                                s.pendingReadings = 1;
                                return;
                        }
                        if (++s.pendingReadings < LogSettleReadings) return;
                }
                s.loggedKey = key;
                s.pendingKey = -1;
                bmdsInfo("power: %s%s, %ld.%02ld V, %+ld mA, %u%% (charger status line %s)", Power::sourceName(source),
                         charging ? ", charging" : "", long(mv / 1000), long(mv % 1000 / 10), long(ma),
                         unsigned(percent),
                         status < 0    ? "none"
                         : status != 0 ? "high"
                                       : "low");
                return;
        }

        void settingsChanged(void *arg) {
                auto &s = *static_cast<Service *>(arg);
                s.applyAsked.store(true, std::memory_order_release);
                s.wake.release();
                return;
        }

        // One reading: the state updated, a change told.
        void readOnce(Service &s) {
                const BoardPower &p = board().power;
                uint16_t          bus = 0, shunt = 0;
                if (readWord(*s.gauge, RegBus, bus).isError() || readWord(*s.gauge, RegShunt, shunt).isError()) {
                        SpinLock::Locker l(s.lock);
                        s.state.battery = false;
                        return;
                }
                const int32_t mv = int32_t(uint32_t(bus) * BusMicroVolts / 1000);
                // The shunt's voltage (signed) over its resistance; out of the battery positive.
                // (init() leaves a board without a shunt out: the 1 only keeps the compiler content.)
                const int64_t shuntMicroOhm = p.shuntMicroOhm != 0 ? p.shuntMicroOhm : 1;
                int32_t       ma = int32_t(int64_t(int16_t(shunt)) * ShuntNanoVolts / shuntMicroOhm);
                if (!p.chargeNegative) ma = -ma;
                int8_t status = -1;
                if (p.chargeStatus.isValid()) {
                        const Result<bool> v = BoardLines::isAsserted(p.chargeStatus, 100);
                        if (v.isOk()) status = v.value() ? 1 : 0;
                }
                // At rest: the pack's voltage less what its resistance drops (adds, charging).
                const int32_t rest = mv + ma * int32_t(p.packMilliOhm) / 1000;
                if (s.smoothedMv == 0)
                        s.smoothedMv = uint32_t(rest > 0 ? rest : 0);
                else
                        s.smoothedMv = uint32_t(int64_t(s.smoothedMv) +
                                                (int64_t(rest) - int64_t(s.smoothedMv)) * Power::ReadMs / SmoothMs);
                const uint8_t       percent = Power::percentAt(s.smoothedMv, p.cells);
                const bool          charging = ma < ChargingBelowMa;
                const Power::Source source = ma > BatteryAboveMa ? Power::Source::Battery : Power::Source::External;

                bool sourceChanged = false, changed = false;
                {
                        SpinLock::Locker l(s.lock);
                        Power::State    &st = s.state;
                        sourceChanged = st.source != source || st.charging != charging || st.chargeStatus != status;
                        changed = sourceChanged || st.percent != percent || !st.battery;
                        st.battery = true;
                        st.source = source;
                        st.charging = charging;
                        st.percent = percent;
                        st.millivolts = mv;
                        st.milliamps = ma;
                        st.chargeStatus = status;
                        ++st.readings;
                }
                if (changed) tell(s);
                chooseAuto(s, source);
                watchLow(s, source, percent, mv);
                if (sourceChanged) Idle::sourceChanged();
#if CONFIG_SD_ENABLE_SDIO_SUPPORT
                // Wi-Fi's `auto` power saving follows (network.md §38.3 step 9): told at each reading
                // (nothing unless it changed), as wlan0 may come after the first.
                if (WifiDevice *w = WifiDevice::instance(); w != nullptr)
                        w->setOnBattery(source == Power::Source::Battery);
#endif
                logState(s, source, charging, status, mv, ma, percent);
                return;
        }

        void taskEntry(void *arg) {
                auto &s = *static_cast<Service *>(arg);
                for (;;) {
                        if (s.applyAsked.exchange(false, std::memory_order_acq_rel)) {
                                applyCharger(s);
                                applySupplies();
                        }
                        readOnce(s);
                        (void)s.wake.acquire(Power::ReadMs);
                        while (s.wake.tryAcquire().isOk()) {}
                }
        }

} // namespace

namespace {

        // The battery's part: its gauge, settings and task (a board without one: none).
        Error initBattery() {
                const BoardPower &p = board().power;
                if (p.gauge != BoardGauge::Ina226 || p.cells == 0 || p.shuntMicroOhm == 0) return Error::Ok; // none
                I2cBus *bus = I2cBus::bus(p.i2c);
                if (bus == nullptr) return Error::NotExist;
                auto [gauge, gerr] = bus->device(p.address, 400'000, BusMs);
                if (gerr.isError()) return gerr;
                uint16_t maker = 0;
                if (Error err = readWord(*gauge, RegMaker, maker); err.isError() || maker != MakerTi) {
                        bmdsWarn("power: no INA226 at 0x%02x (%s)", unsigned(p.address),
                                 err.isError() ? err.desc() : "another chip");
                        return Error::NotExist;
                }
                if (Error err = writeWord(*gauge, RegConfig, Ina226Config); err.isError()) return err;

                // The charger's settings, where the board has its lines.
                if (p.chargeOn.isValid()) {
                        Config::Param charge;
                        charge.key = KeyCharge;
                        charge.type = Config::Type::Bool;
                        charge.defaultValue = "true";
                        charge.help = "Charge the battery from external power";
                        if (auto [id, err] = SysConf::declareKernel(charge); err.isError()) return err;
                }
                if (p.chargeFast.isValid()) {
                        Config::Param current;
                        current.key = KeyChargeCurrent;
                        current.type = Config::Type::Enum;
                        current.defaultValue = p.chargesFromConsolePort ? "auto" : "0.5a";
                        current.choices = p.chargesFromConsolePort ? "auto|0.5a|1a" : "0.5a|1a";
                        current.help =
                                "What the charger takes from USB (about 0.3 or 0.6 A into the battery): 1 A only from "
                                "a supply that gives it (from a laptop's USB port the supply sags and the USB link "
                                "drops); "
                                "auto: 1 A from a charger, 0.5 A with a computer on the port";
                        if (auto [id, err] = SysConf::declareKernel(current); err.isError()) return err;
                }

                // The supplies, where the board switches them.
                const struct {
                                const BoardLine &line;
                                const char      *key;
                                const char      *help;
                } supplies[] = {{p.usbA, KeyUsbA, "The USB-A port's 5 V (off: what is plugged into it is unpowered)"},
                                {p.ext5v, KeyExt5v,
                                 "5 V out on the board's connectors (the Tab5's Grove, M-Bus and side header)"}};
                for (const auto &supply : supplies) {
                        if (!supply.line.isValid()) continue;
                        Config::Param on;
                        on.key = supply.key;
                        on.type = Config::Type::Bool;
                        on.defaultValue = "true";
                        on.help = supply.help;
                        if (auto [id, err] = SysConf::declareKernel(on); err.isError()) return err;
                }
                if (p.powerOff.isValid()) {
                        Config::Param at;
                        at.key = KeyShutdownAt;
                        at.type = Config::Type::Int;
                        at.defaultValue = "3";
                        at.min = 0;
                        at.max = 20;
                        at.help = "On battery, the charge (percent) at which the board turns itself off, after a "
                                  "warning and 30 seconds (0: only when a cell is nearly flat)";
                        if (auto [id, err] = SysConf::declareKernel(at); err.isError()) return err;
                }
                service.create();
                Service &s = *service;
                s.gauge = gauge;
                if (Error err = s.settings.start(StringView("power"), settingsChanged, &s); err.isError()) return err;
                Task::Config tc;
                tc.name = "power";
                tc.stackBytes = 3072;
                tc.priority = 2;
                if (Error err = s.task.start(tc, taskEntry, &s); err.isError()) return err;
                started = true;
                return Error::Ok;
        }

} // namespace

// The battery (where there is one), then idle on every board with a display (after: its delays
// for the battery are declared only where there is one).
Error Power::init() {
        const Error battery = initBattery();
        const Error idle = Idle::init();
        if (idle.isError()) bmdsWarn("power: idle: %s", idle.desc());
        return battery;
}

bool Power::hasBattery() {
        return started;
}

Power::State Power::state() {
        if (!started) return State{};
        State s;
        {
                SpinLock::Locker l(service->lock);
                s = service->state;
        }
        s.changes = service->changes.load(std::memory_order_acquire);
        return s;
}

void Power::refresh() {
        if (started) service->wake.release();
        return;
}

Error Power::Watcher::start(Notify fn, void *argument) {
        if (!started || fn == nullptr) return Error::InvalidState;
        Mutex::Locker l(service->watchLock, WaitForever);
        if (notify != nullptr) return Error::InvalidState;
        notify = fn;
        arg = argument;
        next = service->watchers;
        service->watchers = this;
        return Error::Ok;
}

void Power::Watcher::stop() {
        if (notify == nullptr || !started) return;
        Mutex::Locker l(service->watchLock, WaitForever);
        for (Watcher **w = &service->watchers; *w != nullptr; w = &(*w)->next) {
                if (*w == this) {
                        *w = next;
                        break;
                }
        }
        next = nullptr;
        notify = nullptr;
        arg = nullptr;
        return;
}

namespace {

        // A watch as a file (the SDK's power_watch), as net_watch's: a read gives the changes
        // since boot after one since the last read, waiting while there was none.
        class WatchStream final : public Stream {
                public:
                        Error start() {
                                _seen.store(service->changes.load());
                                return _watcher.start(changed, this);
                        }

                        Result<size_t> read(WritableByteSpan buf, unsigned int timeoutMs) override {
                                if (buf.size() < sizeof(uint32_t) || buf.size() % sizeof(uint32_t) != 0)
                                        return makeError<size_t>(Error::Invalid);
                                Deadline deadline(timeoutMs);
                                if (_readLock.lock(deadline).isError()) return makeError<size_t>(Error::Timeout);
                                Result<size_t> result;
                                for (;;) {
                                        const uint32_t now = service->changes.load();
                                        if (now != _seen.load()) {
                                                _seen.store(now);
                                                std::memcpy(buf.data(), &now, sizeof(now));
                                                result = makeResult(sizeof(now));
                                                break;
                                        }
                                        const Error err = Interrupt::waitCurrent(_changed, deadline);
                                        if (err.isError()) {
                                                result = makeError<size_t>(err);
                                                break;
                                        }
                                }
                                _readLock.unlock();
                                return result;
                        }

                        Result<size_t> write(ByteSpan, unsigned int) override {
                                return makeError<size_t>(Error::NotSupported);
                        }

                        uint8_t readiness() override { return service->changes.load() != _seen.load() ? Readable : 0; }

                        WaitList *readinessWaiters() override { return &_pollers; }

                        // Its only handle went: the watch ends.
                        void handleClosed(uint8_t) override {
                                _watcher.stop();
                                this->~WatchStream();
                                Memory::free(this);
                                return;
                        }

                private:
                        static void changed(void *arg) {
                                auto *self = static_cast<WatchStream *>(arg);
                                self->_changed.release();
                                self->_pollers.notify();
                                return;
                        }

                        Power::Watcher        _watcher;
                        std::atomic<uint32_t> _seen{0};
                        Mutex                 _readLock;
                        Semaphore             _changed{1, 0};
                        WaitListOf<4>         _pollers;
        };

} // namespace

Result<FileHandle::Ptr> Power::openWatch() {
        if (!started) return makeError<FileHandle::Ptr>(Error::InvalidState);
        void *memory = Memory::alloc(MemSpace::Psram, sizeof(WatchStream));
        if (memory == nullptr) return makeError<FileHandle::Ptr>(Error::NoMem);
        auto *stream = ::new (memory) WatchStream();
        Error err = stream->start();
        if (err.isOk()) {
                auto [handle, herr] = FileHandle::open(*stream, FileHandle::Read);
                if (herr.isOk()) return makeResult(std::move(handle));
                err = herr;
        }
        stream->~WatchStream();
        Memory::free(stream);
        return makeError<FileHandle::Ptr>(err);
}

bool Power::canPowerOff() {
        return board().power.powerOff.isValid();
}

Error Power::powerOff() {
        const BoardPower &p = board().power;
        if (!p.powerOff.isValid()) return Error::NotSupported;
        bmdsInfo("power: turning off");
        // The next start isn't a crash (Update::watch()), however it comes back.
        {
                Vfs::Context context;
                (void)Vfs::mkdir(StringView("/flash/update"), context);
                auto [file, err] =
                        Vfs::open(StringView(Update::PowerOffPath), Vfs::Write | Vfs::Create | Vfs::Truncate, context);
                if (err.isError()) bmdsWarn("power: the power-off's note not written: %s", err.desc());
        }
        (void)Vfs::sync(); // the card's directories and allocation written back
        System::shutDown();
        const unsigned     pulses = p.powerOffPulses != 0 ? p.powerOffPulses : 1u;
        const unsigned int pulseMs = p.powerOffPulseMs != 0 ? p.powerOffPulseMs : 100u;
        for (unsigned i = 0; i < pulses; ++i) {
                (void)BoardLines::set(p.powerOff, true, 100);
                Task::sleep(pulseMs);
                (void)BoardLines::set(p.powerOff, false, 100);
                Task::sleep(pulseMs);
        }
        Task::sleep(StillOnMs);
        bmdsWarn("power: still on after the power-off pulses (external power holds it up?): restarting");
        System::restart();
}

const char *Power::sourceName(Source source) {
        switch (source) {
                case Source::Battery: return "on battery";
                case Source::External: return "on external power";
                case Source::Unknown: break;
        }
        return "not read yet";
}

BMDS_NAMESPACE_END
