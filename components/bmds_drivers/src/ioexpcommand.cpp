/**
 * @file      ioexpcommand.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * `ioexp` (devplan/tab5.md §3.2): the board's IO expanders, each pin's wiring, direction and level
 * now. The SoC's pads are `io`'s (bmds_io, below the drivers, can't reach the expanders); these
 * are the board's other control lines. Its output is a userspace interface: append only.
 */

#include <bmds/board.h>
#include <bmds/boardlines.h>
#include <bmds/command.h>
#include <bmds/ioexpander.h>
#include <bmds/shell.h>

BMDS_NAMESPACE_BEGIN

namespace {

        constexpr unsigned int TimeoutMs = 100;

        const BoardExpanderPin *wiring(const BoardExpander &e, uint8_t pin) {
                for (const BoardExpanderPin &p : e.pins)
                        if (p.pin == pin) return &p;
                return nullptr;
        }

        int runIoexp(CommandContext &ctx) {
                if (ctx.args().size() != 1) return ctx.usage();
                const Board &b = board();
                if (b.expanders.isEmpty()) {
                        ctx.printf("This board has no IO expanders.\n");
                        return Shell::ExitSuccess;
                }
                int status = Shell::ExitSuccess;
                for (size_t i = 0; i < b.expanders.size(); ++i) {
                        const BoardExpander &e = b.expanders[i];
                        IoExpander          *chip = BoardLines::expander(i);
                        ctx.printf("ioexp%u  %s on i2c%u at 0x%02x%s\n", unsigned(i),
                                   chip != nullptr ? chip->name() : "(not found)", unsigned(e.i2c), unsigned(e.address),
                                   chip != nullptr ? "" : ": its lines can't be set");
                        if (chip == nullptr) {
                                status = Shell::ExitFailure;
                                continue;
                        }
                        ctx.printf("  PIN  DIR  LEVEL  WIRED TO\n");
                        for (uint8_t pin = 0; pin < chip->pinCount(); ++pin) {
                                auto [high, err] = chip->level(pin, TimeoutMs);
                                const BoardExpanderPin *w = wiring(e, pin);
                                ctx.printf("  %-3u  %-3s  %-5s  %s%s%s\n", unsigned(pin),
                                           chip->isOutput(pin) ? "out" : "in",
                                           err.isError() ? "?" : (high ? "high" : "low"), w != nullptr ? w->label : "-",
                                           w != nullptr && w->note[0] != '\0' ? ": " : "", w != nullptr ? w->note : "");
                                if (err.isError()) status = Shell::ExitFailure;
                        }
                }
                return status;
        }

} // namespace

BMDS_SHELL_COMMAND(ioexp, runIoexp, "",
                   "The board's IO expanders: each pin's wiring, direction and level (devplan/tab5.md)")

BMDS_NAMESPACE_END
