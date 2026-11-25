/**
 * @file      es8388regs.h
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
 * @brief The Everest ES8388's registers and the arithmetic on them that doesn't need the chip
 *        (`devplan/audio.md` §28): portable, so the host tests check it.
 *
 * Names are the ES8388 datasheet's (rev 5.0). Values the datasheet leaves out are Espressif's
 * (esp_codec_dev's es8388.c, Apache-2.0, read as reference, not vendored), noted where written.
 */
namespace Es8388Regs {

        inline constexpr uint8_t Control1 = 0x00;     ///< SCPReset, SameFs, EnRef, VMIDSEL.
        inline constexpr uint8_t Control2 = 0x01;     ///< Low-power references.
        inline constexpr uint8_t ChipPower = 0x02;    ///< The digital and DLL power-downs, the state machines' resets.
        inline constexpr uint8_t AdcPower = 0x03;     ///< The ADC side's power-downs.
        inline constexpr uint8_t DacPower = 0x04;     ///< PdnDACL/R, LOUT1/ROUT1, LOUT2/ROUT2 enables.
        inline constexpr uint8_t MasterMode = 0x08;   ///< Master or slave, MCLK divided by two.
        inline constexpr uint8_t DacControl1 = 0x17;  ///< DAC serial port: L/R swap, word length, format.
        inline constexpr uint8_t DacControl2 = 0x18;  ///< DACFsMode, DACFsRatio (MCLK / rate).
        inline constexpr uint8_t DacControl3 = 0x19;  ///< Ramp rate, soft ramp, mute.
        inline constexpr uint8_t DacVolumeL = 0x1a;   ///< DAC left digital volume (0.5 dB steps down).
        inline constexpr uint8_t DacVolumeR = 0x1b;   ///< DAC right digital volume.
        inline constexpr uint8_t DacControl16 = 0x26; ///< The mixers' line inputs.
        inline constexpr uint8_t DacControl17 = 0x27; ///< Left DAC to the left mixer, its gain.
        inline constexpr uint8_t DacControl20 = 0x2a; ///< Right DAC to the right mixer, its gain.
        inline constexpr uint8_t DacControl21 = 0x2b; ///< One LRCK for the ADC and DAC; DLL, MCLK.
        inline constexpr uint8_t DacControl23 = 0x2d; ///< VROI (the outputs' reference resistance).
        inline constexpr uint8_t Out1VolumeL = 0x2e;  ///< LOUT1 volume (1.5 dB steps).
        inline constexpr uint8_t Out1VolumeR = 0x2f;  ///< ROUT1 volume.
        inline constexpr uint8_t Out2VolumeL = 0x30;  ///< LOUT2 volume.
        inline constexpr uint8_t Out2VolumeR = 0x31;  ///< ROUT2 volume.
        inline constexpr uint8_t LastRegister = 0x34; ///< DACCONTROL30, the last the datasheet names.

        /** @brief 0x35, 0x37, 0x39: not in the datasheet (Espressif: the DLL off, for 8 kHz). */
        inline constexpr uint8_t Dll1 = 0x35, Dll2 = 0x37, Dll3 = 0x39;

        /** @brief The DAC's digital volume in hundredths of a dB (0x00: 0 dB to 0xc0: −96 dB). */
        inline constexpr int32_t MinVolumeCentiDb = -9600;
        inline constexpr int32_t MaxVolumeCentiDb = 0;

        /** @brief The outputs' volume in hundredths of a dB (0x00: −45 dB to 0x21: +4.5 dB). */
        inline constexpr int32_t MinOutCentiDb = -4500;
        inline constexpr int32_t MaxOutCentiDb = 450;

        /** @brief The DAC volume register for @p centiDb (clamped, rounded down to 0.5 dB). */
        uint8_t volumeRegister(int32_t centiDb);

        /** @brief The volume a DAC volume register's @p reg sets, in hundredths of a dB. */
        int32_t volumeCentiDb(uint8_t reg);

        /** @brief The output volume register for @p centiDb (clamped, rounded down to 1.5 dB). */
        uint8_t outVolumeRegister(int32_t centiDb);

        /**
         * @brief Returns DACCONTROL2's value (single speed, the ratio) for @p rateHz from an MCLK
         *        of @p mclkHz.
         * @return The value, or `NotSupported`: a ratio the chip doesn't take, or a rate outside
         *         single speed's 8 to 48 kHz (double speed isn't used).
         */
        Result<uint8_t> clockRegister(uint32_t mclkHz, uint32_t rateHz);

} // namespace Es8388Regs

BMDS_NAMESPACE_END
