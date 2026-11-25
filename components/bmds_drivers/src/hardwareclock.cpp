/**
 * @file      hardwareclock.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * The battery-backed RTC (devplan/time.md §10): the RX8130CE on the Tab5.
 */

#include <atomic>
#include <cstdio>
#include <cstring>
#include <bmds/board.h>
#include <bmds/clock.h>
#include <bmds/command.h>
#include <bmds/hardwareclock.h>
#include <bmds/i2cbus.h>
#include <bmds/log.h>
#include <bmds/mutex.h>
#include <bmds/rx8130regs.h>
#include <bmds/shell.h>
#include <bmds/staticobject.h>
#include <bmds/system.h>

BMDS_NAMESPACE_BEGIN

namespace R = Rx8130Regs;

namespace {

        constexpr unsigned int BusMs = 50;

        constinit I2cDevice          *device = nullptr;
        constinit StaticObject<Mutex> lockObject; // made by init(), before `device` is set
        constinit HardwareClock::Wake woke = HardwareClock::Wake::None;

        Error readBytes(uint8_t reg, uint8_t *out, size_t n) {
                if (device == nullptr) return Error::NotSupported;
                return device->writeRead(ByteSpan(&reg, 1), WritableByteSpan(out, n), BusMs);
        }

        Error writeBytes(uint8_t reg, const uint8_t *data, size_t n) {
                uint8_t buf[1 + R::TimeBytes];
                if (n > R::TimeBytes) return Error::Invalid;
                if (device == nullptr) return Error::NotSupported;
                buf[0] = reg;
                for (size_t i = 0; i < n; ++i) buf[1 + i] = data[i];
                return device->write(ByteSpan(buf, 1 + n), BusMs);
        }

        // Sets @p mask's bits in @p reg to @p bits.
        Error update(uint8_t reg, uint8_t mask, uint8_t bits) {
                if (device == nullptr) return Error::NotSupported;
                auto [v, err] = device->readRegister(reg, BusMs);
                if (err.isError()) return err;
                return device->writeRegister(reg, static_cast<uint8_t>((v & ~mask) | (bits & mask)), BusMs);
        }

        // The timer and alarm stopped, their flags cleared (the interrupt line let go).
        Error cancelLocked() {
                Error err = update(R::Control0, R::Ctrl0Tie | R::Ctrl0Aie, 0);
                if (err.isOk()) err = update(R::Extension, R::ExtTe, 0);
                if (err.isOk()) err = update(R::Flag, R::FlagTf | R::FlagAf, 0);
                return err;
        }

        // The system clock's time came from this chip at boot and nothing has set or steered it
        // since: nothing to write back.
        constinit std::atomic<bool> fromChipOnly{false};
        constinit uint32_t          lastWriteMs = 0; // a steered clock is written hourly
        constexpr uint32_t          SteeredWriteMs = 3600'000;

        // The clock's writer: a better source set the system clock (a step), or steers it.
        void writer(bool step) {
                fromChipOnly.store(false, std::memory_order_release);
                const uint32_t now = uint32_t(System::uptimeUs() / 1000);
                if (!step && lastWriteMs != 0 && now - lastWriteMs < SteeredWriteMs) return;
                const Error err = HardwareClock::write();
                if (err.isError())
                        bmdsWarn("rtc: not written: %s", err.desc());
                else
                        lastWriteMs = now != 0 ? now : 1;
                return;
        }

        // Shutdown: the system clock, steered since it was last written, written once more.
        void atShutdown() {
                if (Clock::isSet() && !fromChipOnly.load(std::memory_order_acquire)) (void)HardwareClock::write();
                return;
        }

} // namespace

Error HardwareClock::init() {
        const BoardRtc &rtc = board().rtc;
        if (rtc.chip != BoardRtcChip::Rx8130) return Error::Ok;
        I2cBus *bus = I2cBus::bus(rtc.i2c);
        if (bus == nullptr) return Error::NotExist;
        auto [d, derr] = bus->device(rtc.address, 400'000, BusMs);
        if (derr.isError()) return derr;
        auto [flags, ferr] = d->readRegister(R::Flag, BusMs);
        if (ferr.isError()) {
                bmdsWarn("rtc: no RX8130CE at 0x%02x: %s", unsigned(rtc.address), ferr.desc());
                return Error::NotExist;
        }
        lockObject.create();
        {
                Mutex::Locker locker(*lockObject, WaitForever);
                device = d;
                woke = (flags & R::FlagAf) != 0 ? Wake::Alarm : (flags & R::FlagTf) != 0 ? Wake::Timer : Wake::None;
                // The backup cell's switch-over and charge (M5Stack's setting: the cell is charged
                // through R38 too), the wake-up set before the power-off undone.
                Error err = update(R::Control1, R::Ctrl1Inien | R::Ctrl1Chgen, R::Ctrl1Inien | R::Ctrl1Chgen);
                if (err.isOk()) err = cancelLocked();
                if (err.isError()) bmdsWarn("rtc: setting it up: %s", err.desc());
        }
        // Its flag says the alarm came while it was off; the power button may have been first.
        if (woke != Wake::None) bmdsInfo("rtc: its %s had come (the board's wake-up, unless the button was first)",
                                         wakeName(woke));
        auto [r, rerr] = read();
        if (rerr.isError()) {
                bmdsWarn("rtc: unreadable: %s", rerr.desc());
        } else if (r.lost) {
                bmdsWarn("rtc: it lost the time (its supply and cell ran out); set the clock or let NTP");
        } else if (!Clock::isSet()) {
                // After a power-off: the RTC domain's record is gone, this is the time to start from.
                (void)Clock::set(Timestamp::fromSeconds(r.seconds), ClockSource::Rtc);
                fromChipOnly.store(true, std::memory_order_release);
                const DateTime t = DateTime::fromSeconds(r.seconds);
                bmdsInfo("rtc: the clock set from it: %04d-%02u-%02u %02u:%02u:%02u UTC", int(t.year), t.month, t.day,
                         t.hour, t.minute, t.second);
        }
        if (r.cellLow) bmdsWarn("rtc: its backup cell is low");
        Clock::setHardwareClockWriter(writer);
        (void)System::addRestartHook(atShutdown);
        return Error::Ok;
}

bool HardwareClock::exists() {
        return device != nullptr;
}

Result<HardwareClock::Reading> HardwareClock::read() {
        if (device == nullptr) return makeError<Reading>(Error::NotSupported);
        Mutex::Locker locker(*lockObject, WaitForever);
        uint8_t       regs[R::TimeBytes];
        Error         err = readBytes(R::Seconds, regs, sizeof(regs));
        auto [flags, ferr] = err.isOk() ? device->readRegister(R::Flag, BusMs) : makeError<uint8_t>(err);
        if (ferr.isError()) return makeError<Reading>(ferr);
        Reading r;
        r.lost = (flags & R::FlagVlf) != 0;
        r.cellLow = (flags & R::FlagVblf) != 0;
        auto [s, derr] = R::decode(regs);
        if (derr.isError()) {
                r.lost = true; // a damaged time is a lost one
                return makeResult(r);
        }
        r.seconds = s;
        return makeResult(r);
}

Error HardwareClock::write() {
        if (device == nullptr) return Error::NotSupported;
        // To the nearest second: the chip counts whole seconds, its divider restarted by STOP.
        const Timestamp now = Clock::now();
        const int64_t   seconds = (now.ns + Timestamp::NsPerSecond / 2) / Timestamp::NsPerSecond;
        uint8_t         regs[R::TimeBytes];
        Error           err = R::encode(seconds, regs);
        if (err.isError()) return err;
        Mutex::Locker locker(*lockObject, WaitForever);
        err = update(R::Control0, R::Ctrl0Stop, R::Ctrl0Stop);
        if (err.isOk()) err = writeBytes(R::Seconds, regs, sizeof(regs));
        const Error start = update(R::Control0, R::Ctrl0Stop, 0); // always restarted
        if (err.isOk()) err = start;
        // The time is good again: the low-supply flag cleared.
        if (err.isOk()) err = update(R::Flag, R::FlagVlf, 0);
        return err;
}

// The alarm, not the wake-up timer: the timer's interrupt is a pulse, which doesn't switch the
// Tab5 on (tried, 2026-11-24: its flag was set at the next boot, the board still off); the
// alarm's holds the line low until its flag is cleared at boot.
Error HardwareClock::wakeIn(uint32_t seconds, uint32_t *actual) {
        if (device == nullptr || !board().rtc.wakesBoard) return Error::NotSupported;
        auto [r, rerr] = read();
        if (rerr.isError()) return rerr;
        if (r.lost) return Error::InvalidState;
        // To the minute: the next whole one at or after the time asked for.
        int64_t at = r.seconds + (seconds == 0 ? 1 : seconds);
        at = (at + 59) / 60 * 60;
        const Error err = wakeAt(at);
        if (err.isOk() && actual != nullptr) *actual = static_cast<uint32_t>(at - r.seconds);
        return err;
}

Error HardwareClock::wakeAt(int64_t utcSeconds) {
        if (device == nullptr || !board().rtc.wakesBoard) return Error::NotSupported;
        // The chip keeps the system clock's time (UTC): its alarm compares minute, hour and day.
        auto [r, rerr] = read();
        if (rerr.isError()) return rerr;
        if (r.lost || utcSeconds <= r.seconds || utcSeconds - r.seconds > 28 * Calendar::SecondsPerDay)
                return Error::Invalid;
        const DateTime t = DateTime::fromSeconds(utcSeconds);
        auto           bcd = [](unsigned v) {
                return static_cast<uint8_t>((v / 10) << 4 | (v % 10));
        };
        const uint8_t alarm[3] = {bcd(t.minute), bcd(t.hour), bcd(t.day)};
        Mutex::Locker locker(*lockObject, WaitForever);
        Error         err = cancelLocked();
        if (err.isOk()) err = update(R::Extension, R::ExtWada, R::ExtWada); // the third byte: a day of the month
        if (err.isOk()) err = writeBytes(R::AlarmMinute, alarm, 3);
        if (err.isOk()) err = update(R::Control0, R::Ctrl0Aie, R::Ctrl0Aie);
        return err;
}

Error HardwareClock::cancelWake() {
        if (device == nullptr) return Error::NotSupported;
        Mutex::Locker locker(*lockObject, WaitForever);
        return cancelLocked();
}

HardwareClock::Wake HardwareClock::bootWake() {
        return woke;
}

const char *HardwareClock::wakeName(Wake wake) {
        switch (wake) {
                case Wake::Timer: return "wake-up timer";
                case Wake::Alarm: return "alarm";
                case Wake::None: break;
        }
        return "none";
}

namespace {

        // `rtc [save | load]` (devplan/time.md §10).
        int runRtc(CommandContext &ctx) {
                const auto args = ctx.args();
                if (args.size() > 2) return ctx.usage();
                if (!HardwareClock::exists()) {
                        ctx.eprintf("rtc: this board has no battery-backed clock\n");
                        return Shell::ExitFailure;
                }
                const char *what = args.size() == 2 ? args[1] : "";
                if (std::strcmp(what, "save") == 0) {
                        const Error err = HardwareClock::write();
                        if (err.isError()) ctx.eprintf("rtc: %s\n", err.desc());
                        return err.isOk() ? Shell::ExitSuccess : Shell::ExitFailure;
                }
                auto [r, err] = HardwareClock::read();
                if (err.isError()) {
                        ctx.eprintf("rtc: %s\n", err.desc());
                        return Shell::ExitFailure;
                }
                if (std::strcmp(what, "load") == 0) {
                        if (r.lost) {
                                ctx.eprintf("rtc: it has lost the time\n");
                                return Shell::ExitFailure;
                        }
                        (void)Clock::set(Timestamp::fromSeconds(r.seconds), ClockSource::Rtc);
                        return Shell::ExitSuccess;
                }
                if (*what != '\0') return ctx.usage();
                if (r.lost) {
                        ctx.printf("RTC:      the time lost (set the clock, or let NTP: it is written then)\n");
                } else {
                        const DateTime t = DateTime::fromSeconds(r.seconds);
                        const int64_t  diff = r.seconds - Clock::now().seconds();
                        ctx.printf("RTC:      %04d-%02u-%02u %02u:%02u:%02u UTC (%+lld s from the system clock)\n",
                                   int(t.year), t.month, t.day, t.hour, t.minute, t.second,
                                   static_cast<long long>(diff));
                }
                ctx.printf("Cell:     %s\n", r.cellLow ? "low" : "good");
                ctx.printf("At boot:  %s\n", HardwareClock::bootWake() == HardwareClock::Wake::None
                                                     ? "no wake-up had come"
                                                     : HardwareClock::bootWake() == HardwareClock::Wake::Alarm
                                                               ? "its wake-up alarm had come"
                                                               : "its wake-up timer had run out");
                return Shell::ExitSuccess;
        }

} // namespace

BMDS_SHELL_COMMAND(rtc, runRtc, "[save | load]",
                   "The battery-backed clock: show it, save the system clock into it, or set the system clock from it")

BMDS_NAMESPACE_END
