/**
 * @file      batteryview.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * The tray's battery as pixels and words (devplan/power.md §2).
 */

#include <doctest.h>

#include <string>

#include "batteryview.h"

namespace BatteryView = bmds::BatteryView;
namespace Power = bmds::Power;

namespace {

        uint32_t at(const uint32_t (&px)[BatteryView::Side * BatteryView::Side], int x, int y) {
                return px[y * BatteryView::Side + x];
        }

        Power::State state(uint8_t percent, Power::Source source, int32_t ma) {
                Power::State s;
                s.battery = true;
                s.percent = percent;
                s.source = source;
                s.millivolts = 7700;
                s.milliamps = ma;
                s.charging = ma < -20;
                s.chargeEnabled = true;
                s.chargeMa = 500;
                return s;
        }

} // namespace

TEST_CASE("BatteryView: the level drawn, its colour by the charge, a bolt on external power") {
        uint32_t px[BatteryView::Side * BatteryView::Side];
        BatteryView::draw(state(50, Power::Source::Battery, 265), px);
        CHECK(at(px, 0, 0) == 0);                          // transparent round it
        CHECK(at(px, 0, 3) == BatteryView::OutlineColor);  // the body's edge
        CHECK(at(px, 14, 7) == BatteryView::OutlineColor); // its terminal
        CHECK(at(px, 1, 7) == BatteryView::GoodColor);     // filled from the left...
        CHECK(at(px, 6, 7) == BatteryView::GoodColor);     // ...to half (6 of 11)
        CHECK(at(px, 8, 7) == BatteryView::EmptyColor);
        BatteryView::draw(state(20, Power::Source::Battery, 265), px);
        CHECK(at(px, 1, 7) == BatteryView::AmberColor);
        BatteryView::draw(state(3, Power::Source::Battery, 265), px);
        CHECK(at(px, 1, 7) == BatteryView::LowColor); // a sliver, red
        CHECK(at(px, 2, 7) == BatteryView::EmptyColor);
        BatteryView::draw(state(50, Power::Source::External, 0), px);
        CHECK(at(px, 4, 7) == BatteryView::BoltColor);
        BatteryView::draw(state(50, Power::Source::Battery, 265), px);
        CHECK(at(px, 4, 7) != BatteryView::BoltColor);
}

TEST_CASE("BatteryView: the lines") {
        char         lines[BatteryView::MaxLines][BatteryView::LineBytes];
        const size_t n = BatteryView::lines(state(58, Power::Source::Battery, 265), lines);
        REQUIRE(n == 3);
        CHECK(std::string(lines[0]) == "Battery 58%");
        CHECK(std::string(lines[1]) == "Discharging @ 265 mA (2.0 W), 7.70 V");
        CHECK(std::string(lines[2]) == "Charger on, 500 mA from USB");
        BatteryView::lines(state(58, Power::Source::External, 0), lines);
        CHECK(std::string(lines[0]) == "Battery 58%, on external power");
        CHECK(std::string(lines[1]) == "Resting, 7.70 V");
        BatteryView::lines(state(58, Power::Source::External, -300), lines);
        CHECK(std::string(lines[0]) == "Battery 58%, charging");
        CHECK(std::string(lines[1]) == "Charging @ 300 mA, 7.70 V");
        Power::State none;
        CHECK(BatteryView::lines(none, lines) == 1);
}
