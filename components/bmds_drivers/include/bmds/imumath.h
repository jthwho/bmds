/**
 * @file      imumath.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstdint>
#include <bmds/config.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief An inertial sensor's arithmetic that doesn't need the chip (`devplan/imu.md`): scaling,
 *        the board's axes, which way up the screen is. Portable, so the host tests check it.
 *
 * The frame is the display's: x to the right of the panel's native orientation, y up it, z out of
 * the screen towards the viewer. At rest an accelerometer reads the push of what holds it up:
 * lying face up, z = +1 g; standing on its bottom edge, y = +1 g.
 */
namespace ImuMath {

        /** @brief The chip's axis each of x, y, z takes: 1-3 (its x, y, z), negative to flip it. */
        struct Axes {
                        int8_t x = 1, y = 2, z = 3;
        };

        /** @brief Three axes in the display's frame. */
        struct Vector {
                        float x = 0, y = 0, z = 0;
        };

        /** @brief @p raw (the chip's x, y, z) times @p scale, turned into the display's frame by @p axes. */
        Vector remap(const int16_t (&raw)[3], const Axes &axes, float scale);

        /**
         * @brief Which edge of the screen is up, by gravity (as the accelerometer reads it, in g):
         *        the quarter turns the picture needs to stand upright, like `display/rotation`'s.
         */
        enum class Orientation : uint8_t {
                Up = 0,      ///< The panel's native top edge is up.
                Right = 1,   ///< Turned a quarter clockwise: its right edge is up.
                Down = 2,    ///< Upside down.
                Left = 3,    ///< Its left edge is up.
                Flat = 4,    ///< Lying flat (face up or down): no edge is up.
                Unknown = 5, ///< Not read yet.
        };

        /**
         * @brief The orientation @p accel shows, given the one it had: a quadrant is left only 15°
         *        past its edge, and the screen is flat when gravity lies within 35° of its normal
         *        (and stands again past 45°), so a tablet held near an edge doesn't flicker.
         */
        Orientation orientation(const Vector &accel, Orientation previous);

        /** @brief Returns @p o's name ("up", "right", "down", "left", "flat", "unknown"). */
        const char *orientationName(Orientation o);

} // namespace ImuMath

BMDS_NAMESPACE_END
