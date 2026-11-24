/**
 * @file      boardlines.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstddef>
#include <bmds/board.h>
#include <bmds/config.h>
#include <bmds/error.h>
#include <bmds/result.h>

BMDS_NAMESPACE_BEGIN

class IoExpander;

/**
 * @brief The board's control and sense lines (`BoardLine`), whether an SoC
 *        GPIO or an IO expander's pin (devplan/tab5.md §3.2): how drivers set
 *        and read them without knowing which.
 *
 * `init()` attaches the board's expanders (`Board::expanders`) and runs its
 * power-on steps (`Board::powerOn`), after the I2C buses and before any
 * driver. A line is set up by its first `set()`: an output at that level
 * (the level before the direction, so it doesn't glitch), or, for an
 * open-drain line not asserted, an input left to its pull.
 *
 * A GPIO line costs a register write; an expander's an I2C transfer (hence
 * the timeouts): neither belongs in an interrupt or a hot path. A driver
 * that needs a GPIO's interrupt (a card detect) checks `isGpio()` and sets
 * that pin up itself.
 *
 * @par Thread Safety
 * Thread-safe after `init()`. Not ISR-safe.
 */
namespace BoardLines {

        /** @brief Boot stage: attaches the board's IO expanders and runs its power-on steps. */
        Error init();

        /**
         * @brief Sets @p line asserted or not (an output; an open-drain line not asserted is let go).
         * @return `Ok`, `Invalid` (an invalid line), `NotExist` (its expander isn't there), or the
         *         bus's error.
         * @blocking An expander's line waits for its bus.
         */
        Error set(const BoardLine &line, bool asserted, unsigned int timeoutMs);

        /**
         * @brief Reads whether @p line is asserted (an input's level, or an output's pin).
         * @return As `set()`.
         * @blocking An expander's line waits for its bus.
         */
        Result<bool> isAsserted(const BoardLine &line, unsigned int timeoutMs);

        /**
         * @brief Returns the board's IO expander @p index (`Board::expanders`), or null if it isn't
         *        there (not listed, or it didn't answer at `init()`).
         */
        IoExpander *expander(size_t index);

} // namespace BoardLines

BMDS_NAMESPACE_END
