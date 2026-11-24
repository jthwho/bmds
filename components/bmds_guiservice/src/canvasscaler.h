/**
 * @file      canvasscaler.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstdint>
#include <bmds/config.h>
#include <bmds/error.h>
#include <bmds/ppa.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief A logical canvas's picture stretched to its device size (`devplan/uiscale.md` §6) by the
 *        PPA: one engine for the service's connections, a job at a time.
 *
 * @par Thread Safety
 * Any task (a lock), after `init()`.
 */
namespace CanvasScaler {

        /** @brief Makes the lock (the service's start); the PPA starts at the first job. */
        void init();

        /** @brief Returns the PPA's factor (16ths) for the UI scale @p percent: 175 % is 28. */
        constexpr uint16_t scale16(uint16_t percent) {
                return uint16_t(uint32_t(percent) * 16 / 100);
        }

        /**
         * @brief Stretches the top left @p width × @p height of @p from (its pixels written back
         *        from the cache) by @p scale16 into the top left of @p to (DMA memory), waiting.
         * @return `Ok`, `InvalidState` (no `init()`), or the PPA's error.
         * @blocking The job.
         */
        Error stretch(const Ppa::Picture &from, uint16_t width, uint16_t height, const Ppa::Picture &to,
                      uint16_t scale16);

} // namespace CanvasScaler

BMDS_NAMESPACE_END
