/**
 * @file      es7210regs.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * The ES7210's register arithmetic (devplan/audio.md §28): portable, host-tested.
 */

#include <bmds/es7210regs.h>

BMDS_NAMESPACE_BEGIN

namespace Es7210Regs {

        namespace {
                // The codes past 30 dB (10): 33, 34.5, 36, 37.5 dB.
                constexpr int32_t HighGains[] = {3300, 3450, 3600, 3750};
        } // namespace

        uint8_t gainCode(int32_t centiDb) {
                if (centiDb <= 0) return 0;
                for (int i = 3; i >= 0; --i)
                        if (centiDb >= HighGains[i]) return static_cast<uint8_t>(11 + i);
                const int32_t steps = centiDb / 300;
                return static_cast<uint8_t>(steps > 10 ? 10 : steps);
        }

        int32_t gainCentiDb(uint8_t code) {
                if (code <= 10) return 300 * code;
                return HighGains[(code > 14 ? 14 : code) - 11];
        }

        Result<ClockPlan> clockPlan(uint32_t mclkHz, uint32_t rateHz) {
                // Espressif's table (es7210.c's coeff_div): MAINCLK = dll << 7 | doubler << 6 | adc_div.
                static constexpr struct {
                                uint32_t mclk, rate;
                                uint8_t  mainClock, osr;
                } Plans[] = {
                        {12288000, 48000, 0xc1, 0x20}, {11289600, 44100, 0xc1, 0x20}, {8192000, 32000, 0xc1, 0x20},
                        {4096000, 16000, 0xc1, 0x20},  {12288000, 32000, 0x03, 0x20}, {12288000, 16000, 0xc3, 0x20},
                        {12288000, 24000, 0x81, 0x20}, {12288000, 12000, 0x82, 0x20}, {12288000, 8000, 0x83, 0x20},
                        {11289600, 22050, 0x81, 0x20}, {11289600, 11025, 0x82, 0x20},
                };
                for (const auto &p : Plans)
                        if (p.mclk == mclkHz && p.rate == rateHz) return makeResult(ClockPlan{p.mainClock, p.osr});
                return makeError<ClockPlan>(Error::NotSupported);
        }

} // namespace Es7210Regs

BMDS_NAMESPACE_END
