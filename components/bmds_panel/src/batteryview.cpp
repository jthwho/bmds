/**
 * @file      batteryview.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * The tray's battery as pixels and words (devplan/power.md §2).
 */

#include <cstdio>
#include <cstring>

#include "batteryview.h"

BMDS_NAMESPACE_BEGIN

namespace {

        void fill(uint32_t (&out)[BatteryView::Side * BatteryView::Side], int x, int y, int w, int h, uint32_t c) {
                for (int j = y; j < y + h; ++j)
                        for (int i = x; i < x + w; ++i)
                                if (i >= 0 && j >= 0 && i < BatteryView::Side && j < BatteryView::Side)
                                        out[j * BatteryView::Side + i] = c;
                return;
        }

} // namespace

void BatteryView::draw(const Power::State &state, uint32_t (&out)[Side * Side]) {
        fill(out, 0, 0, Side, Side, 0); // transparent round it
        // The body 13 by 9 (its outline one pixel), the terminal 2 by 4 on the right.
        fill(out, 0, 3, 13, 9, OutlineColor);
        fill(out, 13, 5, 2, 5, OutlineColor);
        fill(out, 1, 4, 11, 7, EmptyColor);
        const uint8_t  p = state.percent > 100 ? 100 : state.percent;
        const uint32_t level = p < LowPercent ? LowColor : p < 2 * LowPercent ? AmberColor : GoodColor;
        int            width = (11 * p + 50) / 100;
        if (width == 0 && p > 0) width = 1; // a sliver while anything is left
        fill(out, 1, 4, width, 7, level);
        // On external power: a bolt down its middle.
        if (state.source == Power::Source::External) {
                static constexpr int8_t Bolt[][2] = {{7, 2}, {6, 3}, {6, 4}, {5, 5}, {5, 6},  {4, 7},  {5, 7}, {6, 7},
                                                     {7, 7}, {8, 7}, {7, 8}, {7, 9}, {6, 10}, {6, 11}, {5, 12}};
                for (const auto &b : Bolt) fill(out, b[0], b[1], 1, 1, BoltColor);
        }
        return;
}

size_t BatteryView::lines(const Power::State &state, char (&out)[MaxLines][LineBytes]) {
        if (!state.battery) {
                std::snprintf(out[0], LineBytes, "Battery: not read");
                return 1;
        }
        std::snprintf(out[0], LineBytes, "Battery %u%%%s", unsigned(state.percent),
                      state.charging                            ? ", charging"
                      : state.source == Power::Source::External ? ", on external power"
                                                                : "");
        // The current as a direction and an amount, never a sign: charging, discharging, or resting.
        const long ma = long(state.milliamps < 0 ? -state.milliamps : state.milliamps);
        const long mw = long(int64_t(state.millivolts) * ma / 1000);
        const long v = long(state.millivolts / 1000), cv = long(state.millivolts % 1000 / 10);
        // Formatted wide, then as much as a line holds (any real reading fits).
        char wide[96];
        if (state.charging)
                std::snprintf(wide, sizeof(wide), "Charging @ %ld mA, %ld.%02ld V", ma, v, cv);
        else if (state.source == Power::Source::Battery)
                std::snprintf(wide, sizeof(wide), "Discharging @ %ld mA (%ld.%ld W), %ld.%02ld V", ma, mw / 1000,
                              mw % 1000 / 100, v, cv);
        else
                std::snprintf(wide, sizeof(wide), "Resting, %ld.%02ld V", v, cv);
        const size_t n = std::strlen(wide) < LineBytes - 1 ? std::strlen(wide) : LineBytes - 1;
        std::memcpy(out[1], wide, n);
        out[1][n] = '\0';
        if (state.chargeEnabled)
                std::snprintf(out[2], LineBytes, "Charger on, %u mA from USB%s", unsigned(state.chargeMa),
                              state.chargeAuto ? " (auto)" : "");
        else
                std::snprintf(out[2], LineBytes, "Charger off");
        return 3;
}

BMDS_NAMESPACE_END
