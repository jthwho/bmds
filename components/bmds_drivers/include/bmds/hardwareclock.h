/**
 * @file      hardwareclock.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstdint>
#include <bmds/config.h>
#include <bmds/error.h>
#include <bmds/result.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief The board's battery-backed real-time clock (devplan/time.md §10), where it has one (the
 *        Tab5's RX8130CE): the system clock set from it at boot when nothing better has; written
 *        each time a better source sets the system clock, and at shutdown; its wake-up timer and
 *        alarm switch the board on from off.
 *
 * Thread safety: every call is serialized (a bus transaction or a few at a time).
 */
namespace HardwareClock {

        /** @brief What switched the board on, as the clock's flags said at boot. */
        enum class Wake : uint8_t {
                None,  ///< Not the clock.
                Timer, ///< Its wake-up timer ran out.
                Alarm, ///< Its alarm matched.
        };

        /** @brief Boot stage: the chip found, its wake flags read and cleared, the system clock set. */
        Error init();

        /** @brief Returns true if the board has one and it answered at boot. */
        bool exists();

        /** @brief What it read. */
        struct Reading {
                        int64_t seconds = 0;     ///< UTC seconds since the epoch.
                        bool    lost = false;    ///< Its supply and cell ran out at some point: not the time.
                        bool    cellLow = false; ///< The backup cell is low.
        };

        /** @brief Reads it. @blocking */
        Result<Reading> read();

        /** @brief Writes the system clock's time into it (to the nearest second). @blocking */
        Error write();

        /**
         * @brief Wakes the board @p seconds from now, rounded up to the next whole minute (its
         *        alarm's resolution), at most 28 days ahead, once it is off.
         * @param actual Set to the seconds it will be, if not null.
         * @return `Ok`, `NotSupported` (no clock, or it can't switch the board on), `InvalidState`
         *         (it has lost the time), or `Invalid` (more than 28 days).
         * @blocking
         */
        Error wakeIn(uint32_t seconds, uint32_t *actual);

        /**
         * @brief Wakes the board at @p utcSeconds (its alarm: to the minute, within a month).
         * @return `Ok`, `NotSupported`, or `Invalid` (past, or more than 28 days ahead).
         * @blocking
         */
        Error wakeAt(int64_t utcSeconds);

        /** @brief Cancels a wake-up set. @blocking */
        Error cancelWake();

        /** @brief Returns what switched the board on this boot. */
        Wake bootWake();

        /** @brief Returns @p wake's name ("none", "timer", "alarm"). */
        const char *wakeName(Wake wake);

} // namespace HardwareClock

BMDS_NAMESPACE_END
