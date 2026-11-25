/**
 * @file      powercurve.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * A Li-ion cell's charge against its resting voltage (devplan/power.md §2): pure, host-tested.
 */

#include <bmds/power.h>

BMDS_NAMESPACE_BEGIN

uint8_t Power::percentAt(uint32_t millivolts, uint8_t cells) {
        if (cells == 0) return 0;
        // A cell's resting voltage (mV) and its charge (%), highest first; straight between.
        struct Point {
                        uint16_t mv;
                        uint8_t  percent;
        };
        static constexpr Point Curve[] = {{4200, 100}, {4100, 90}, {4000, 80}, {3920, 70}, {3870, 60}, {3820, 50},
                                          {3790, 40},  {3770, 30}, {3730, 20}, {3680, 10}, {3500, 5},  {3000, 0}};
        const uint32_t         cell = millivolts / cells;
        if (cell >= Curve[0].mv) return 100;
        for (size_t i = 1; i < sizeof(Curve) / sizeof(Curve[0]); ++i) {
                if (cell < Curve[i].mv) continue;
                const Point &hi = Curve[i - 1], &lo = Curve[i];
                return uint8_t(lo.percent +
                               (cell - lo.mv) * uint32_t(hi.percent - lo.percent) / uint32_t(hi.mv - lo.mv));
        }
        return 0;
}

BMDS_NAMESPACE_END
