/**
 * @file      psramtraffic.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <atomic>
#include <cstdint>
#include <bmds/config.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief The DMA jobs on PSRAM beside the scan, under way now (devplan/tab5.md step 18): the scan's
 *        underrun interrupt notes them, so `display stats` can say what starved it.
 *
 * @par Thread Safety
 * Any task and interrupt (atomics).
 */
namespace PsramTraffic {

        /** @brief 2D-DMA drawing jobs (`BlitChain`) queued and not yet ended. */
        inline constinit std::atomic<int32_t> drawing{0};

        /** @brief PPA jobs (`Ppa`) queued and not yet ended. */
        inline constinit std::atomic<int32_t> turning{0};

} // namespace PsramTraffic

BMDS_NAMESPACE_END
