/**
 * @file      powercurve.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * The battery's charge from its resting voltage (devplan/power.md §2).
 */

#include <doctest.h>

#include <bmds/power.h>

namespace Power = bmds::Power;

TEST_CASE("Power: a Li-ion pack's charge from its resting voltage") {
        CHECK(Power::percentAt(8400, 2) == 100);
        CHECK(Power::percentAt(9000, 2) == 100); // above full
        CHECK(Power::percentAt(8200, 2) == 90);  // 4.10 V a cell
        CHECK(Power::percentAt(7640, 2) == 50);  // 3.82
        CHECK(Power::percentAt(7730, 2) == 59);  // 3.865 V: nine tenths from 3.82 (50) to 3.87 (60)
        CHECK(Power::percentAt(7000, 2) == 5);
        CHECK(Power::percentAt(6000, 2) == 0);
        CHECK(Power::percentAt(5000, 2) == 0);  // below empty
        CHECK(Power::percentAt(4100, 1) == 90); // one cell
        CHECK(Power::percentAt(7730, 0) == 0);  // no cells
        // Never falls as the voltage rises.
        uint8_t last = 0;
        for (uint32_t mv = 5800; mv <= 8600; mv += 10) {
                const uint8_t p = Power::percentAt(mv, 2);
                CHECK(p >= last);
                last = p;
        }
}
