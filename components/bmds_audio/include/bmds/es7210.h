/**
 * @file      es7210.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstdint>
#include <bmds/audioadc.h>
#include <bmds/config.h>
#include <bmds/error.h>
#include <bmds/es7210regs.h>
#include <bmds/i2cbus.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief The Everest ES7210 four-channel ADC (`devplan/audio.md` §28): an I2S slave putting its
 *        four inputs on one data line in its 1×FS I2S TDM mode, 16-bit words.
 *
 * Thread safety: not thread-safe; the audio device calls it under its lock.
 */
class Es7210 final : public AudioAdc {
        public:
                /** @brief Its inputs. */
                static constexpr size_t Inputs = 4;

                Es7210(I2cBus &bus, uint8_t address) : _bus(bus), _address(address) {}

                Es7210(const Es7210 &) = delete;
                Es7210 &operator=(const Es7210 &) = delete;

                /** @brief Returns "ES7210". */
                const char *name() const override { return "ES7210"; }

                /** @brief Its frame: four 16-bit slots, MIC1, MIC3, MIC2, MIC4 (`devplan/audio.md` §28). */
                const CaptureLayout &layout() const override;

                /**
                 * @brief Reads its identity.
                 * @return `Ok`, `DeviceError` (another chip), or the bus's error.
                 * @blocking
                 */
                Error attach() override;

                /** @brief Returns the chip id read at `attach()` (0x7210). */
                uint16_t chipId() const { return _chipId; }

                /**
                 * @brief Resets it and starts its four inputs for @p rateHz from an MCLK of
                 *        @p mclkHz, each at its gain (`setGain()`). MCLK must be running.
                 * @return `Ok`, `NotSupported` (no clock plan), `DeviceError` (a register read
                 *         back wrong), or the bus's error.
                 * @blocking
                 */
                Error start(uint32_t mclkHz, uint32_t rateHz) override;

                /** @brief Powers its inputs and ADCs down. @blocking */
                Error stop() override;

                /** @brief Returns true between `start()` and `stop()`. */
                bool isRunning() const override { return _running; }

                /** @brief Sets input @p input's gain (hundredths of a dB), at once if running. @blocking */
                Error setGain(size_t input, int32_t centiDb) override;

                /** @brief Returns input @p input's gain as set (hundredths of a dB). */
                int32_t gain(size_t input) const;

                /** @brief Returns the register that failed last, or -1. */
                int16_t faultRegister() const override { return _faultReg; }

        private:
                static constexpr unsigned int TimeoutMs = 50;

                Error put(uint8_t reg, uint8_t value);

                I2cBus    &_bus;
                I2cDevice *_device = nullptr;
                uint8_t    _address;
                uint16_t   _chipId = 0;
                bool       _running = false;
                int16_t    _faultReg = -1;
                // The mics 30 dB; MIC3 (the left output's loopback on the Tab5) as the device sets it.
                uint8_t _gain[Inputs] = {10, 10, 0, 10};
};

BMDS_NAMESPACE_END
