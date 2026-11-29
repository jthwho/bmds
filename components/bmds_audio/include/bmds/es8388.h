/**
 * @file      es8388.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstdint>
#include <bmds/audiocodec.h>
#include <bmds/board.h>
#include <bmds/config.h>
#include <bmds/es8388regs.h>
#include <bmds/i2cbus.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief The Everest ES8388 stereo codec, played only (`devplan/audio.md` §28): an I2S slave
 *        taking 32-bit words, its DACs through the output mixers to LOUT1/ROUT1. Its ADC is
 *        powered down (on the Tab5 its inputs go nowhere; the ES7210 captures).
 *
 * Thread safety: not thread-safe; the audio device calls it under its lock.
 */
class Es8388 final : public AudioCodec {
        public:
                /** @brief The controls (`audio ctl`): their order is the interface once shipped. */
                enum Control : uint8_t {
                        DacVolume,
                        DacMute,
                        DacRamp,
                        OutVolume,
                        ControlCount
                };

                Es8388(I2cBus &bus, uint8_t address, BoardLine power);

                const char              *name() const override { return "ES8388"; }
                Error                    attach() override;
                void                     identity(char *out, size_t size) const override;
                Error                    start(uint32_t mclkHz, uint32_t rateHz) override;
                Error                    stop() override;
                bool                     isRunning() const override { return _running; }
                uint8_t                  outputChannels() const override { return 2; }
                Error                    setVolume(int32_t centiDb) override;
                Span<const AudioControl> controls() const override;
                int32_t                  controlValue(size_t index) const override;
                Error                    setControl(size_t index, int32_t value) override;
                Span<const uint8_t>      registerList() const override;
                Result<uint8_t>          readRegister(uint8_t reg) override;
                Error                    writeRegister(uint8_t reg, uint8_t value) override;
                int16_t                  expectedRegister(uint8_t reg) const override;

        private:
                static constexpr unsigned int TimeoutMs = 50;

                // Writes and reads back; records a fault in _fault under @p what.
                Error put(uint8_t reg, uint8_t value, const char *what);
                // Writes without reading back (the reset bit, registers the datasheet doesn't name).
                Error raw(uint8_t reg, uint8_t value, const char *what);
                // Mutes and powers the chip down while MCLK runs (stop(), and start() first).
                Error powerDown(const char *what);
                // Applies control @p index to the chip.
                Error apply(size_t index);

                I2cBus    &_bus;
                I2cDevice *_device = nullptr;
                BoardLine  _power;
                uint8_t    _address;
                uint8_t    _control1 = 0; // CONTROL1 as read at attach() (the chip has no id)
                bool       _running = false;
                int32_t    _values[ControlCount];
                uint8_t    _shadow[Es8388Regs::LastRegister + 1] = {};
                uint8_t    _written[(Es8388Regs::LastRegister + 1 + 7) / 8] = {};
};

BMDS_NAMESPACE_END
