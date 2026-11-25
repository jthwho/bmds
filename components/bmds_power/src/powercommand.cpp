/**
 * @file      powercommand.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * `power`: the battery and the charger (devplan/power.md §2).
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <bmds/clock.h>
#include <bmds/console.h>
#include <bmds/hardwareclock.h>
#include <bmds/imu.h>
#include <bmds/power.h>
#include <bmds/shell.h>
#include <bmds/task.h>

BMDS_NAMESPACE_BEGIN

namespace {

        int runPower(CommandContext &ctx) {
                if (ctx.args().size() != 1) return ctx.usage();
                if (!Power::hasBattery()) {
                        ctx.printf("This board has no battery reading\n");
                        return Shell::ExitSuccess;
                }
                Power::State s = Power::state();
                // A first reading not taken yet (just after boot): asked for, and waited for briefly.
                for (int i = 0; i < 10 && s.readings == 0; ++i) {
                        Power::refresh();
                        Task::sleep(100);
                        s = Power::state();
                }
                if (!s.battery) {
                        ctx.eprintf("power: the battery's gauge doesn't answer\n");
                        return Shell::ExitFailure;
                }
                const long ma = long(s.milliamps < 0 ? -s.milliamps : s.milliamps);
                ctx.printf("Battery:  %u%%, %ld.%03ld V, ", unsigned(s.percent), long(s.millivolts / 1000),
                           long(s.millivolts % 1000));
                if (s.charging)
                        ctx.printf("charging @ %ld mA\n", ma);
                else if (s.source == Power::Source::Battery)
                        ctx.printf("discharging @ %ld mA\n", ma);
                else
                        ctx.printf("resting\n");
                ctx.printf("Power:    %s\n", Power::sourceName(s.source));
                ctx.printf("Charger:  %s, at most %u mA from USB%s (power/charge, power/charge-current)",
                           s.chargeEnabled ? "on" : "off", unsigned(s.chargeMa),
                           s.chargeAuto ? ", chosen by itself" : "");
                if (s.chargeStatus >= 0) ctx.printf("; its status line %s", s.chargeStatus != 0 ? "high" : "low");
                ctx.printf("\n");
                return Shell::ExitSuccess;
        }

        constexpr unsigned int FlushMs = 500; // the message out before the console goes

        // "90", "90s", "10m", "2h", "3d": seconds (0: not one).
        uint32_t parseDuration(const char *text) {
                char         *end = nullptr;
                unsigned long v = std::strtoul(text, &end, 10);
                if (end == text) return 0;
                unsigned long unit = 1;
                if (*end == 'm')
                        unit = 60;
                else if (*end == 'h')
                        unit = 3600;
                else if (*end == 'd')
                        unit = 86400;
                else if (*end != 's' && *end != '\0')
                        return 0;
                if (*end != '\0' && end[1] != '\0') return 0;
                return v == 0 || v > 2'000'000'000ul / unit ? 0 : static_cast<uint32_t>(v * unit);
        }

        // "HH:MM", local: the next time it comes (UTC seconds; 0: not one).
        int64_t parseClockTime(const char *text) {
                unsigned hour = 0, minute = 0;
                char     tail = 0;
                if (std::sscanf(text, "%u:%u%c", &hour, &minute, &tail) != 2 || hour > 23 || minute > 59) return 0;
                const Timestamp now = Clock::now();
                const DateTime  local = Clock::localTime(now).local;
                int64_t         ahead = (int64_t(hour) * 3600 + minute * 60) -
                                (int64_t(local.hour) * 3600 + local.minute * 60 + local.second);
                if (ahead <= 0) ahead += Calendar::SecondsPerDay;
                return now.seconds() + ahead;
        }

        int runPowerOff(CommandContext &ctx) {
                const auto args = ctx.args();
                if (args.size() < 1 || args.size() > 4) return ctx.usage();
                if (!Power::canPowerOff()) {
                        ctx.eprintf("poweroff: this board can't turn its own power off ('reboot' restarts it)\n");
                        return Shell::ExitFailure;
                }
                // -m: woken by moving it (devplan/imu.md), with or without a time.
                size_t     at = 1;
                const bool motion = args.size() >= 2 && std::strcmp(args[1], "-m") == 0;
                if (motion) ++at;
                if (args.size() - at != 0 && args.size() - at != 2) return ctx.usage();
                if (motion) {
                        const Error err = Imu::wakeOnMotion();
                        if (err.isError()) {
                                ctx.eprintf("poweroff: %s\n", err == Error::NotSupported
                                                                      ? "this board's motion sensor can't switch it on"
                                                                      : err.desc());
                                return Shell::ExitFailure;
                        }
                        ctx.printf("Moving it switches it on\n");
                }
                // Woken again by the battery-backed clock (devplan/time.md §10).
                if (args.size() - at == 2) {
                        Error err = Error::Ok;
                        if (std::strcmp(args[at], "-w") == 0) {
                                const uint32_t seconds = parseDuration(args[at + 1]);
                                if (seconds == 0) return ctx.usage();
                                uint32_t actual = 0;
                                err = HardwareClock::wakeIn(seconds, &actual);
                                if (err.isOk()) ctx.printf("Waking in %lu s\n", static_cast<unsigned long>(actual));
                        } else if (std::strcmp(args[at], "-a") == 0) {
                                if (!Clock::isSet()) {
                                        ctx.eprintf("poweroff: the clock isn't set, so it can't wake at a time\n");
                                        return Shell::ExitFailure;
                                }
                                const int64_t when = parseClockTime(args[at + 1]);
                                if (when == 0) return ctx.usage();
                                err = HardwareClock::wakeAt(when);
                                if (err.isOk()) ctx.printf("Waking at %s\n", args[at + 1]);
                        } else {
                                return ctx.usage();
                        }
                        if (err.isError()) {
                                ctx.eprintf("poweroff: %s\n", err == Error::NotSupported
                                                                      ? "this board's clock can't switch it on"
                                                                      : err.desc());
                                return Shell::ExitFailure;
                        }
                }
                ctx.print("Turning off...\n");
                (void)ctx.shell().console().flush(FlushMs);
                const Error err = Power::powerOff(); // returns only where it can't
                ctx.eprintf("poweroff: %s\n", err.desc());
                return Shell::ExitFailure;
        }

} // namespace

BMDS_SHELL_COMMAND(poweroff, runPowerOff, "[-w DURATION | -a HH:MM]",
                   "Turn the board off: files written back and the system shut down as for a restart, then its "
                   "power cut (the power button starts it again; -w 90s|10m|2h|3d, to the minute, or -a HH:MM, local "
                   "time, have its battery-backed clock start it; -m, moving it). Still on after that (external power "
                   "holding it up): it "
                   "restarts")

BMDS_SHELL_COMMAND(power, runPower, "",
                   "The battery: its charge (estimated from its voltage), voltage and current; where the power "
                   "comes from; the charger (power/charge, power/charge-current)")

BMDS_NAMESPACE_END
