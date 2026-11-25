/**
 * @file      batteryview.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <bmds/config.h>
#include <bmds/power.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief The tray's battery as pixels and words (devplan/power.md §2): pure, host-tested.
 *
 * @par Thread Safety
 * Reentrant.
 */
namespace BatteryView {

        /** @brief The picture's side, in pixels. */
        constexpr uint16_t Side = 16;

        /** @brief A line's bytes, with its NUL. */
        constexpr size_t LineBytes = 48;

        /** @brief The most lines `lines()` writes. */
        constexpr size_t MaxLines = 3;

        /** @brief Below this charge the level is red (and amber below `LowPercent`'s double). */
        constexpr uint8_t LowPercent = 15;

        constexpr uint32_t OutlineColor = 0xff303030;
        constexpr uint32_t EmptyColor = 0xffd8d8d8;
        constexpr uint32_t GoodColor = 0xff30b040;
        constexpr uint32_t AmberColor = 0xffe0a000;
        constexpr uint32_t LowColor = 0xffd02020;
        constexpr uint32_t BoltColor = 0xff202020;

        /**
         * @brief Draws a battery (ARGB): its outline, filled to the charge (green, amber below
         *        30 %, red below 15 %), a bolt across it while on external power.
         */
        void draw(const Power::State &state, uint32_t (&out)[Side * Side]);

        /** @brief Writes the menu's lines (the tooltip is the first two). @return How many. */
        size_t lines(const Power::State &state, char (&out)[MaxLines][LineBytes]);

} // namespace BatteryView

BMDS_NAMESPACE_END
