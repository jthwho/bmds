/**
 * @file      systempwm.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstdint>
#include <bmds/config.h>
#include <bmds/error.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief PWM channels a driver holds for the board (a panel's backlight, devplan/tab5.md §3.4):
 *        channel N is `io/pwmN`'s, so while a driver holds it the setting and `/dev/pwmchip0`
 *        are refused it. Started after the I/O ports (`Io::init()`'s stage).
 *
 * @par Thread Safety
 * Any task; each call takes the PWM ports' lock.
 */
namespace SystemPwm {

        /**
         * @brief Takes channel @p channel for @p owner (a name that outlives the hold) on GPIO @p pin,
         *        at @p hz with @p permille of each period on. A user's use of the channel
         *        (`io/pwmN`) is stopped first.
         * @return `Ok`, `Invalid`, `NotReady` (the ports not started), `Busy` (another driver's,
         *         or its pin held), or `NotSupported` (no LEDC timer free for @p hz).
         * @blocking
         */
        Error start(unsigned channel, int8_t pin, uint32_t hz, uint16_t permille, const char *owner);

        /**
         * @brief Sets the share of each period on, from the next period.
         * @return `Ok`, `Invalid`, or `InvalidState` (not held by a driver).
         * @blocking
         */
        Error setDuty(unsigned channel, uint16_t permille);

        /** @brief Lets channel @p channel go (its pin as it was before). Idempotent. @blocking */
        void stop(unsigned channel);

} // namespace SystemPwm

BMDS_NAMESPACE_END
