/**
 * @file      imumath.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * An inertial sensor's arithmetic (devplan/imu.md): portable, host-tested.
 */

#include <cmath>
#include <bmds/imumath.h>

BMDS_NAMESPACE_BEGIN

namespace ImuMath {

        namespace {

                float pick(const int16_t (&raw)[3], int8_t axis, float scale) {
                        const int   i = axis < 0 ? -axis : axis;
                        const float v = (i >= 1 && i <= 3) ? float(raw[i - 1]) * scale : 0.0f;
                        return axis < 0 ? -v : v;
                }

                constexpr float Pi = 3.14159265f;
                constexpr float FlatIn = 0.819f;  // cos 35°: gravity this near the normal, flat
                constexpr float FlatOut = 0.707f; // cos 45°: and standing again past this
                constexpr float KeepDeg = 60.0f;  // a quadrant (±45°) kept 15° past its edge

        } // namespace

        Vector remap(const int16_t (&raw)[3], const Axes &axes, float scale) {
                return Vector{pick(raw, axes.x, scale), pick(raw, axes.y, scale), pick(raw, axes.z, scale)};
        }

        Orientation orientation(const Vector &a, Orientation previous) {
                const float g = std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
                if (g < 0.3f) return previous; // falling, or no reading: nothing to go by
                const float normal = std::fabs(a.z) / g;
                const bool  wasFlat = previous == Orientation::Flat;
                if (normal > (wasFlat ? FlatOut : FlatIn)) return Orientation::Flat;
                // 0° with the native top up, 90° with the right edge up.
                float deg = std::atan2(a.x, a.y) * 180.0f / Pi;
                if (deg < 0) deg += 360.0f;
                const auto q = static_cast<uint8_t>(previous);
                if (q < 4) {
                        float d = std::fabs(deg - 90.0f * q);
                        if (d > 180.0f) d = 360.0f - d;
                        if (d < KeepDeg) return previous;
                }
                return static_cast<Orientation>(static_cast<uint8_t>(std::lround(deg / 90.0f)) % 4);
        }

        const char *orientationName(Orientation o) {
                switch (o) {
                        case Orientation::Up: return "up";
                        case Orientation::Right: return "right";
                        case Orientation::Down: return "down";
                        case Orientation::Left: return "left";
                        case Orientation::Flat: return "flat";
                        case Orientation::Unknown: break;
                }
                return "unknown";
        }

} // namespace ImuMath

BMDS_NAMESPACE_END
