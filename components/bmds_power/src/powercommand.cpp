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
#include <bmds/console.h>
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

        int runPowerOff(CommandContext &ctx) {
                if (ctx.args().size() != 1) return ctx.usage();
                if (!Power::canPowerOff()) {
                        ctx.eprintf("poweroff: this board can't turn its own power off ('reboot' restarts it)\n");
                        return Shell::ExitFailure;
                }
                ctx.print("Turning off...\n");
                (void)ctx.shell().console().flush(FlushMs);
                const Error err = Power::powerOff(); // returns only where it can't
                ctx.eprintf("poweroff: %s\n", err.desc());
                return Shell::ExitFailure;
        }

} // namespace

BMDS_SHELL_COMMAND(poweroff, runPowerOff, "",
                   "Turn the board off: files written back and the system shut down as for a restart, then its "
                   "power cut (the power button starts it again). Still on after that (external power holding it "
                   "up): it restarts")

BMDS_SHELL_COMMAND(power, runPower, "",
                   "The battery: its charge (estimated from its voltage), voltage and current; where the power "
                   "comes from; the charger (power/charge, power/charge-current)")

BMDS_NAMESPACE_END
