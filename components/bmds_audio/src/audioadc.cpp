/**
 * @file      audioadc.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * A capture chip's frame to the device's raw inputs (devplan/audio.md §29): portable, host-tested.
 */

#include <bmds/audioadc.h>

BMDS_NAMESPACE_BEGIN

namespace CaptureLayouts {

        // Each a straight line a frame, its slots constants: loads at fixed offsets, no branch.

        void es7210ToRaw(const void *data, size_t frames, float *raw) {
                constexpr float Scale = 1.0f / 32768.0f;
                const auto     *in = static_cast<const int16_t *>(data);
                for (size_t f = 0; f < frames; ++f, in += 4, raw += CaptureLayout::Inputs) {
                        raw[CaptureLayout::Mic1] = float(in[0]) * Scale;     // MIC1
                        raw[CaptureLayout::Mic2] = float(in[2]) * Scale;     // MIC2
                        raw[CaptureLayout::Loopback] = float(in[1]) * Scale; // MIC3
                        raw[CaptureLayout::Headset] = float(in[3]) * Scale;  // MIC4
                }
                return;
        }

        void es8311ToRaw(const void *data, size_t frames, float *raw) {
                constexpr float Scale = 1.0f / 2147483648.0f;
                const auto     *in = static_cast<const int32_t *>(data);
                for (size_t f = 0; f < frames; ++f, in += 2, raw += CaptureLayout::Inputs) {
                        raw[CaptureLayout::Mic1] = 0.0f;
                        raw[CaptureLayout::Mic2] = 0.0f;
                        raw[CaptureLayout::Loopback] = float(in[1]) * Scale; // the right slot: the DAC's data
                        raw[CaptureLayout::Headset] = float(in[0]) * Scale;  // the left slot: the ADC
                }
                return;
        }

} // namespace CaptureLayouts

BMDS_NAMESPACE_END
