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
#include <bmds/board.h>
#include <bmds/boardlines.h>
#include <bmds/configtypes.h>
#include <bmds/i2cbus.h>
#include <bmds/log.h>
#include <bmds/power.h>
#include <bmds/semaphore.h>
#include <bmds/spinlock.h>
#include <bmds/staticobject.h>
#include <bmds/sysconf.h>
#include <bmds/task.h>

BMDS_NAMESPACE_BEGIN

namespace {

        constexpr const char *KeyCharge = "power/charge";
        constexpr const char *KeyChargeCurrent = "power/charge-current";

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
                        I2cDevice        *gauge = nullptr;
                        Task              task;
                        Semaphore         wake{4, 0};
                        SysConf::Watcher  settings;
                        SpinLock          lock;
                        Power::State      state;
                        uint32_t          smoothedMv = 0; // the resting voltage's average
                        std::atomic<bool> applyAsked{true};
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

        // The charger's settings onto its lines (the task's: they are on an expander).
        void applyCharger(Service &s) {
                const BoardPower &p = board().power;
                bool              on = true, fast = false;
                if (p.chargeOn.isValid()) {
                        const Result<bool> v = SysConf::getBool(StringView(KeyCharge));
                        on = !v.isOk() || v.value();
                        if (BoardLines::set(p.chargeOn, on, 100).isError())
                                bmdsWarn("power: the charger's enable didn't answer");
                }
                if (p.chargeFast.isValid()) {
                        String v;
                        (void)SysConf::get(StringView(KeyChargeCurrent), v);
                        fast = v.view() == "1a";
                        if (BoardLines::set(p.chargeFast, fast, 100).isError())
                                bmdsWarn("power: the charger's current didn't answer");
                }
                SpinLock::Locker l(s.lock);
                s.state.chargeEnabled = on;
                s.state.chargeMa = fast ? p.chargeFastMa : p.chargeMa;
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

                bool sourceChanged = false;
                {
                        SpinLock::Locker l(s.lock);
                        Power::State    &st = s.state;
                        sourceChanged = st.source != source || st.charging != charging || st.chargeStatus != status;
                        const bool changed = sourceChanged || st.percent != percent || !st.battery;
                        st.battery = true;
                        st.source = source;
                        st.charging = charging;
                        st.percent = percent;
                        st.millivolts = mv;
                        st.milliamps = ma;
                        st.chargeStatus = status;
                        ++st.readings;
                        if (changed) ++st.changes;
                }
                if (sourceChanged)
                        bmdsInfo("power: %s%s, %ld.%02ld V, %+ld mA, %u%% (charger status line %s)",
                                 Power::sourceName(source), charging ? ", charging" : "", long(mv / 1000),
                                 long(mv % 1000 / 10), long(ma), unsigned(percent),
                                 status < 0    ? "none"
                                 : status != 0 ? "high"
                                               : "low");
                return;
        }

        void taskEntry(void *arg) {
                auto &s = *static_cast<Service *>(arg);
                for (;;) {
                        if (s.applyAsked.exchange(false, std::memory_order_acq_rel)) applyCharger(s);
                        readOnce(s);
                        (void)s.wake.acquire(Power::ReadMs);
                        while (s.wake.tryAcquire().isOk()) {}
                }
        }

} // namespace

Error Power::init() {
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
                current.defaultValue = "0.5a";
                current.choices = "0.5a|1a";
                current.help = "The charger's current: 1 A only from a supply that gives it (from a laptop's USB "
                               "port the supply sags and the USB link drops)";
                if (auto [id, err] = SysConf::declareKernel(current); err.isError()) return err;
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

bool Power::hasBattery() {
        return started;
}

Power::State Power::state() {
        if (!started) return State{};
        SpinLock::Locker l(service->lock);
        return service->state;
}

void Power::refresh() {
        if (started) service->wake.release();
        return;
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
