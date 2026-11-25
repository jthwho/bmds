/**
 * @file      rx8130regs.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstdint>
#include <bmds/config.h>
#include <bmds/datetime.h>
#include <bmds/result.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief The Epson RX8130CE real-time clock's registers and the arithmetic on them that doesn't
 *        need the chip (`devplan/time.md` §10): portable, so the host tests check it. Names are
 *        the datasheet's; M5Stack's driver (M5Unified's RX8130_Class, MIT) read as reference.
 */
namespace Rx8130Regs {

        inline constexpr uint8_t Seconds = 0x10;     ///< BCD; then minutes, hours, the weekday (a bit a day,
                                                     ///< bit 0 Sunday), day, month, year (00-99: 2000-2099).
        inline constexpr uint8_t AlarmMinute = 0x17; ///< BCD; bit 7 set: not compared. Then the hour, the day.
        inline constexpr uint8_t Timer0 = 0x1a;      ///< The wake-up timer's count, low byte; 0x1b the high.
        inline constexpr uint8_t Extension = 0x1c;   ///< TSEL (2:0), WADA (3), TE (4).
        inline constexpr uint8_t Flag = 0x1d;        ///< VBLF (7), TF (4), AF (3), VLF (1).
        inline constexpr uint8_t Control0 = 0x1e;    ///< STOP (6), TIE (4), AIE (3).
        inline constexpr uint8_t Control1 = 0x1f;    ///< INIEN (4), CHGEN (5): the backup cell's switch and charge.

        inline constexpr uint8_t FlagVblf = 0x80; ///< The backup cell is low.
        inline constexpr uint8_t FlagTf = 0x10;   ///< The wake-up timer ran out.
        inline constexpr uint8_t FlagAf = 0x08;   ///< The alarm matched.
        inline constexpr uint8_t FlagVlf = 0x02;  ///< The supply fell too low: the time is lost.
        inline constexpr uint8_t ExtTe = 0x10;    ///< The wake-up timer runs.
        inline constexpr uint8_t ExtWada = 0x08;  ///< The alarm's third byte is a day of the month.
        inline constexpr uint8_t Ctrl0Stop = 0x40;
        inline constexpr uint8_t Ctrl0Tie = 0x10;
        inline constexpr uint8_t Ctrl0Aie = 0x08;
        inline constexpr uint8_t Ctrl1Inien = 0x10;
        inline constexpr uint8_t Ctrl1Chgen = 0x20;

        /** @brief The time registers' bytes. */
        inline constexpr size_t TimeBytes = 7;

        /** @brief The years it holds. */
        inline constexpr int32_t FirstYear = 2000, LastYear = 2099;

        /**
         * @brief The time registers for @p seconds since the epoch (UTC).
         * @return `Ok`, or `Invalid` outside 2000-2099.
         */
        Error encode(int64_t seconds, uint8_t (&out)[TimeBytes]);

        /**
         * @brief The seconds since the epoch the time registers @p in hold.
         * @return The seconds, or `CorruptData` (not BCD, out of range, a day the month hasn't).
         */
        Result<int64_t> decode(const uint8_t (&in)[TimeBytes]);


} // namespace Rx8130Regs

BMDS_NAMESPACE_END
