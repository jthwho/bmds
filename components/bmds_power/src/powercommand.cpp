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
                const char *flow = s.charging                           ? "charging"
                                   : s.source == Power::Source::Battery ? "discharging"
                                                                        : "resting";
                ctx.printf("Battery:  %u%%, %ld.%03ld V, %+ld mA (%s)\n", unsigned(s.percent),
                           long(s.millivolts / 1000), long(s.millivolts % 1000), long(s.milliamps), flow);
                ctx.printf("Power:    %s\n", Power::sourceName(s.source));
                ctx.printf("Charger:  %s, %u mA (power/charge, power/charge-current)", s.chargeEnabled ? "on" : "off",
                           unsigned(s.chargeMa));
                if (s.chargeStatus >= 0) ctx.printf("; its status line %s", s.chargeStatus != 0 ? "high" : "low");
                ctx.printf("\n");
                return Shell::ExitSuccess;
        }

} // namespace

BMDS_SHELL_COMMAND(power, runPower, "",
                   "The battery: its charge (estimated from its voltage), voltage and current; where the power "
                   "comes from; the charger (power/charge, power/charge-current)")

BMDS_NAMESPACE_END
