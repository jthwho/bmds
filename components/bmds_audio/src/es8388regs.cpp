/**
 * @file      es8388regs.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * The ES8388's register arithmetic (devplan/audio.md §28): portable, host-tested.
 */

#include <bmds/es8388regs.h>

BMDS_NAMESPACE_BEGIN

namespace Es8388Regs {

        uint8_t volumeRegister(int32_t centiDb) {
                if (centiDb >= MaxVolumeCentiDb) return 0x00;
                if (centiDb <= MinVolumeCentiDb) return 0xc0;
                // 0.5 dB a step down from 0 dB; a fraction of a step rounds down (quieter).
                return static_cast<uint8_t>((-centiDb + 49) / 50);
        }

        int32_t volumeCentiDb(uint8_t reg) {
                return reg >= 0xc0 ? MinVolumeCentiDb : -50 * static_cast<int32_t>(reg);
        }

        uint8_t outVolumeRegister(int32_t centiDb) {
                if (centiDb >= MaxOutCentiDb) return 0x21;
                if (centiDb <= MinOutCentiDb) return 0x00;
                // 1.5 dB a step up from −45 dB, rounded down.
                return static_cast<uint8_t>((centiDb - MinOutCentiDb) / 150);
        }

        Result<uint8_t> clockRegister(uint32_t mclkHz, uint32_t rateHz) {
                if (rateHz < 8000 || rateHz > 48000 || mclkHz % rateHz != 0)
                        return makeError<uint8_t>(Error::NotSupported);
                // DACFsRatio's codes for the whole-number ratios (datasheet, DACCONTROL2).
                static constexpr struct {
                                uint16_t ratio;
                                uint8_t  code;
                } Ratios[] = {{128, 0x00}, {192, 0x01}, {256, 0x02}, {384, 0x03},
                              {512, 0x04}, {576, 0x05}, {768, 0x06}, {1024, 0x07}};
                const uint32_t ratio = mclkHz / rateHz;
                for (const auto &r : Ratios)
                        if (r.ratio == ratio) return makeResult(r.code); // DACFsMode 0: single speed
                return makeError<uint8_t>(Error::NotSupported);
        }

} // namespace Es8388Regs

BMDS_NAMESPACE_END
