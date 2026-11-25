/**
 * @file      imumath.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * An inertial sensor's arithmetic (devplan/imu.md).
 */

#include <cmath>
#include <doctest.h>
#include <bmds/imumath.h>

using bmds::ImuMath::Orientation;
namespace M = bmds::ImuMath;

namespace {
        // Gravity's reading with the native top edge @p deg degrees clockwise from up, tilted
        // @p tilt degrees back from upright (0: standing, 90: face up).
        M::Vector at(float deg, float tilt) {
                const float r = deg * 3.14159265f / 180.0f, t = tilt * 3.14159265f / 180.0f;
                return M::Vector{std::sin(r) * std::cos(t), std::cos(r) * std::cos(t), std::sin(t)};
        }
} // namespace

TEST_CASE("ImuMath: the board's axes") {
        const int16_t   raw[3] = {100, -200, 300};
        const M::Vector v = M::remap(raw, M::Axes{-2, 1, -3}, 0.5f);
        CHECK(v.x == 100.0f);
        CHECK(v.y == 50.0f);
        CHECK(v.z == -150.0f);
}

TEST_CASE("ImuMath: which edge is up, flat, and the hysteresis at the edges") {
        CHECK(M::orientation(at(0, 0), Orientation::Unknown) == Orientation::Up);
        CHECK(M::orientation(at(90, 0), Orientation::Unknown) == Orientation::Right);
        CHECK(M::orientation(at(180, 0), Orientation::Unknown) == Orientation::Down);
        CHECK(M::orientation(at(270, 0), Orientation::Unknown) == Orientation::Left);
        // Near an edge: kept 15° past it, turned beyond.
        CHECK(M::orientation(at(55, 0), Orientation::Up) == Orientation::Up);
        CHECK(M::orientation(at(65, 0), Orientation::Up) == Orientation::Right);
        CHECK(M::orientation(at(310, 0), Orientation::Up) == Orientation::Up);
        CHECK(M::orientation(at(295, 0), Orientation::Up) == Orientation::Left);
        // Flat: in within 35° of face up or down, out past 45°.
        CHECK(M::orientation(at(0, 50), Orientation::Up) == Orientation::Up);     // 40° from the normal
        CHECK(M::orientation(at(0, 50), Orientation::Flat) == Orientation::Flat); // not out until 45°
        CHECK(M::orientation(at(0, 40), Orientation::Flat) == Orientation::Up);
        CHECK(M::orientation(at(0, 90), Orientation::Up) == Orientation::Flat);
        CHECK(M::orientation(at(0, -90), Orientation::Up) == Orientation::Flat);
        // No gravity to go by (falling): as it was.
        CHECK(M::orientation(M::Vector{0.01f, 0.02f, 0.0f}, Orientation::Left) == Orientation::Left);
}
