/**
 * @file      audioadc.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * A device's capture chip (devplan/audio.md §28, §29): the ES7210 beside the Tab5's codec, or the
 * Olimex's ES8311's own ADC.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <bmds/config.h>
#include <bmds/error.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief How a capture chip's frame on the I2S data-in line carries the device's raw inputs, in
 *        `CaptureStream::RawChannels`' order (portable, host-tested).
 *
 * Thread safety: immutable; any thread.
 */
struct CaptureLayout {
                /** @brief The raw inputs, in the order a four-channel capture has them. */
                enum Input : uint8_t {
                        Mic1,     ///< The first built-in mic.
                        Mic2,     ///< The second built-in mic.
                        Loopback, ///< What the device plays, taken back (an echo reference).
                        Headset,  ///< The headset's (the jack's) mic.
                        Inputs
                };

                /** @brief A chip's frames to the raw inputs (`toRaw()`). */
                using Convert = void (*)(const void *data, size_t frames, float *raw);

                uint8_t slots = 0;    ///< Slots in a frame.
                uint8_t slotBits = 0; ///< Each slot's width: 16 or 32 (signed, little-endian words).
                uint8_t inputs = 0;   ///< The inputs the board has: bit `1 << Input` each.
                /// Its frames to the raw inputs: a loop of its own a chip, its slots constants in it (a
                /// table of slots read a sample cost the Tab5's capture 2.7 times the instructions).
                Convert convert = nullptr;

                /** @brief Returns a frame's bytes. */
                constexpr size_t frameBytes() const { return size_t(slots) * slotBits / 8; }

                /** @brief Returns true if the board has input @p input. */
                constexpr bool has(size_t input) const { return input < Inputs && (inputs >> input & 1) != 0; }

                /**
                 * @brief Converts @p frames frames of @p data to floats (full scale +-1.0) into @p raw,
                 *        `Inputs` a frame; an input the board hasn't is 0.
                 * @hotpath
                 */
                void toRaw(const void *data, size_t frames, float *raw) const { convert(data, frames, raw); }
};

/** @brief The capture chips' frames. */
namespace CaptureLayouts {
        /** @brief The ES7210's frames (four 16-bit slots) to the raw inputs. @hotpath */
        void es7210ToRaw(const void *data, size_t frames, float *raw);
        /** @brief The ES8311's frames (two 32-bit slots) to the raw inputs, the mics it hasn't 0. @hotpath */
        void es8311ToRaw(const void *data, size_t frames, float *raw);

        /** @brief The ES7210's 1×FS I2S TDM on the Tab5: MIC1, MIC3 (the loopback), MIC2, MIC4 (§28). */
        inline constexpr CaptureLayout Es7210 = {4, 16, 0b1111, es7210ToRaw};
        /** @brief The ES8311's ADC: the jack's mic left, the DAC's data right; no built-in mics (§29). */
        inline constexpr CaptureLayout Es8311 = {2, 32, 1 << CaptureLayout::Loopback | 1 << CaptureLayout::Headset,
                                                 es8311ToRaw};
} // namespace CaptureLayouts

/**
 * @brief A capture chip on the device's I2S bus: what the audio device starts while something
 *        captures, and how its frame reads.
 *
 * Thread safety: not thread-safe; the audio device calls it under its lock.
 */
class AudioAdc {
        public:
                AudioAdc() = default;
                AudioAdc(const AudioAdc &) = delete;
                AudioAdc &operator=(const AudioAdc &) = delete;

                /** @brief Returns the chip's name ("ES7210"), for messages. */
                virtual const char *name() const = 0;

                /** @brief Returns its frame's layout. */
                virtual const CaptureLayout &layout() const = 0;

                /**
                 * @brief Makes sure the chip answers.
                 * @return `Ok`, `DeviceError` (another chip), or the bus's error.
                 * @blocking
                 */
                virtual Error attach() = 0;

                /**
                 * @brief Starts its inputs for @p rateHz from an MCLK of @p mclkHz (running), each at
                 *        its gain (`setGain()`).
                 * @return `Ok`, `NotSupported` (the rate), `InvalidState`, `DeviceError` (a register
                 *         read back wrong), or the bus's error.
                 * @blocking
                 */
                virtual Error start(uint32_t mclkHz, uint32_t rateHz) = 0;

                /** @brief Stops its inputs. @blocking */
                virtual Error stop() = 0;

                /** @brief Returns true between `start()` and `stop()`. */
                virtual bool isRunning() const = 0;

                /**
                 * @brief Sets input @p input's (`CaptureLayout::Input`) gain in hundredths of a dB, at
                 *        once if running. An input it hasn't takes nothing (`Ok`).
                 * @blocking
                 */
                virtual Error setGain(size_t input, int32_t centiDb) = 0;

                /** @brief Returns the register the last failure was at, or -1. */
                virtual int16_t faultRegister() const = 0;

        protected:
                ~AudioAdc() = default;
};

BMDS_NAMESPACE_END
