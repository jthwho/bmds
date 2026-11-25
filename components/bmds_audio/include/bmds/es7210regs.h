/**
 * @file      es7210regs.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstdint>
#include <bmds/config.h>
#include <bmds/result.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief The Everest ES7210's registers and the arithmetic on them that doesn't need the chip
 *        (`devplan/audio.md` §28): portable, so the host tests check it.
 *
 * Names follow Espressif's driver (esp_codec_dev's es7210, Apache-2.0, read as reference, not
 * vendored), whose values are the ones written where the datasheet is silent.
 */
namespace Es7210Regs {

        inline constexpr uint8_t Reset = 0x00;        ///< Reset and the state machine.
        inline constexpr uint8_t ClockOff = 0x01;     ///< Clock gates (a bit set: that clock off).
        inline constexpr uint8_t MainClock = 0x02;    ///< ADC clock divider, doubler, DLL.
        inline constexpr uint8_t PowerDown = 0x06;    ///< Power-downs.
        inline constexpr uint8_t Osr = 0x07;          ///< ADC oversampling.
        inline constexpr uint8_t Mode = 0x08;         ///< Master or slave.
        inline constexpr uint8_t TimeControl0 = 0x09; ///< The chip's initial state period.
        inline constexpr uint8_t TimeControl1 = 0x0a; ///< The power-up state period.
        inline constexpr uint8_t Sdp1 = 0x11;         ///< Word length and format.
        inline constexpr uint8_t Sdp2 = 0x12;         ///< TDM.
        inline constexpr uint8_t Adc34Hpf2 = 0x20;    ///< High-pass filters.
        inline constexpr uint8_t Adc34Hpf1 = 0x21;
        inline constexpr uint8_t Adc12Hpf1 = 0x22;
        inline constexpr uint8_t Adc12Hpf2 = 0x23;
        inline constexpr uint8_t ChipId1 = 0x3d;   ///< 0x72.
        inline constexpr uint8_t ChipId0 = 0x3e;   ///< 0x10.
        inline constexpr uint8_t Analog = 0x40;    ///< Analog power, VMID.
        inline constexpr uint8_t Mic12Bias = 0x41; ///< MIC1/MIC2 bias voltage.
        inline constexpr uint8_t Mic34Bias = 0x42;
        inline constexpr uint8_t Mic1Gain = 0x43;   ///< MIC1's PGA: bit 4 on, bits 3:0 the gain (+1 a mic).
        inline constexpr uint8_t Mic1Power = 0x47;  ///< MIC1's power (+1 a mic).
        inline constexpr uint8_t Mic12Power = 0x4b; ///< MIC1/MIC2's bias, ADC and PGA power.
        inline constexpr uint8_t Mic34Power = 0x4c;
        inline constexpr uint8_t LastRegister = 0x4c;

        /** @brief The expected chip id (0x3d, 0x3e). */
        inline constexpr uint16_t ExpectedChipId = 0x7210;

        /** @brief The PGA's range in hundredths of a dB: 0 to 30 dB in 3 dB steps, then 33, 34.5, 36, 37.5. */
        inline constexpr int32_t MinGainCentiDb = 0;
        inline constexpr int32_t MaxGainCentiDb = 3750;

        /** @brief The gain code (bits 3:0) for @p centiDb: the nearest at or below it, clamped. */
        uint8_t gainCode(int32_t centiDb);

        /** @brief The gain a code sets, in hundredths of a dB. */
        int32_t gainCentiDb(uint8_t code);

        /** @brief The clock registers for a slave taking @p rateHz from an MCLK of @p mclkHz. */
        struct ClockPlan {
                        uint8_t mainClock; ///< 0x02.
                        uint8_t osr;       ///< 0x07.
        };

        /** @return The plan, or `NotSupported` (no entry for that MCLK and rate). */
        Result<ClockPlan> clockPlan(uint32_t mclkHz, uint32_t rateHz);

} // namespace Es7210Regs

BMDS_NAMESPACE_END
