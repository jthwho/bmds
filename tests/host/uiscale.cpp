/**
 * @file      uiscale.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#include <doctest.h>
#include <bmds/uiscale.h>

using namespace bmds;

TEST_CASE("UiScale: px rounds to the nearest pixel, never 0 for a size") {
        CHECK(UiScale::px(20, 100) == 20);
        CHECK(UiScale::px(20, 175) == 35);
        CHECK(UiScale::px(13, 150) == 20); // 19.5 rounds up
        CHECK(UiScale::px(1, 125) == 1);
        CHECK(UiScale::px(0, 300) == 0);
        CHECK(UiScale::px(-4, 150) == -6);
}

TEST_CASE("UiScale: pxColumn keeps the 4-pixel columns") {
        CHECK(UiScale::pxColumn(16, 100) == 16);
        CHECK(UiScale::pxColumn(16, 175) == 28);
        CHECK(UiScale::pxColumn(8, 125) == 12); // 10 → 12
        CHECK(UiScale::pxColumn(1, 100) == 4);
        CHECK(UiScale::pxColumn(4, 150) % 4 == 0);
}

TEST_CASE("UiScale: whole factors for bitmaps") {
        CHECK(UiScale::whole(100) == 1);
        CHECK(UiScale::whole(175) == 1);
        CHECK(UiScale::whole(200) == 2);
        CHECK(UiScale::whole(275) == 2);
        CHECK(UiScale::whole(300) == 3);
}

TEST_CASE("UiScale: text's whole factor is the nearest, ties down") {
        CHECK(UiScale::textWhole(100) == 1);
        CHECK(UiScale::textWhole(125) == 1);
        CHECK(UiScale::textWhole(150) == 1);
        CHECK(UiScale::textWhole(175) == 2);
        CHECK(UiScale::textWhole(250) == 2);
        CHECK(UiScale::textWhole(275) == 3);
}

TEST_CASE("UiScale: icon sides are the pack's, the nearest") {
        CHECK(UiScale::iconSide(16, 100) == 16);
        CHECK(UiScale::iconSide(32, 100) == 32);
        CHECK(UiScale::iconSide(16, 150) == 24);
        CHECK(UiScale::iconSide(32, 150) == 48);
        CHECK(UiScale::iconSide(16, 175) == 32); // 28: 24 and 32 tie, the larger
        CHECK(UiScale::iconSide(32, 175) == 48);
        CHECK(UiScale::iconSide(16, 200) == 32);
        CHECK(UiScale::iconSide(32, 300) == 48); // the largest there is
}

TEST_CASE("UiScale: auto from the density") {
        CHECK(UiScale::automatic(0, true) == 100);    // unknown
        CHECK(UiScale::automatic(294, true) == 175);  // the Tab5's panel
        CHECK(UiScale::automatic(61, false) == 100);  // a 24-inch monitor at 1280x720
        CHECK(UiScale::automatic(1000, true) == 300); // clamped
        CHECK(UiScale::round(160) == 150);
        CHECK(UiScale::round(163) == 175);
}

TEST_CASE("UiScale: set rounds, and tells listeners of changes only") {
        static int      calls = 0;
        static uint16_t seen = 0;
        UiScale::set(100);
        REQUIRE(UiScale::addListener(
                        [](void *, uint16_t p) {
                                ++calls;
                                seen = p;
                        },
                        nullptr)
                        .isOk());
        UiScale::set(170);
        CHECK(UiScale::percent() == 175);
        CHECK(calls == 1);
        CHECK(seen == 175);
        UiScale::set(176); // the same step
        CHECK(calls == 1);
        UiScale::set(100);
        CHECK(calls == 2);
}

TEST_CASE("UiScale: touch sizes take the larger, at the scale") {
        CHECK(UiScale::pxTouch(20, 40, 100, false) == 20);
        CHECK(UiScale::pxTouch(20, 40, 100, true) == 40);
        CHECK(UiScale::pxTouch(20, 40, 175, true) == 70);
        CHECK(UiScale::pxTouch(40, 20, 100, true) == 40); // never smaller for fingers
}

TEST_CASE("UiScale: touch mode tells listeners of changes only; on and off force it") {
        static int calls = 0;
        UiScale::setTouchMode(UiScale::TouchMode::Off);
        REQUIRE(UiScale::addListener([](void *, uint16_t) { ++calls; }, nullptr).isOk());
        UiScale::setTouch(true);
        CHECK(UiScale::touch());
        CHECK(calls == 1);
        UiScale::setTouch(true);
        CHECK(calls == 1);
        UiScale::setTouchMode(UiScale::TouchMode::Off);
        CHECK(!UiScale::touch());
        CHECK(calls == 2);
        UiScale::setTouchMode(UiScale::TouchMode::Auto); // left as it is
        CHECK(!UiScale::touch());
        CHECK(UiScale::touchMode() == UiScale::TouchMode::Auto);
        UiScale::setTouchMode(UiScale::TouchMode::On);
        CHECK(UiScale::touch());
        UiScale::setTouchMode(UiScale::TouchMode::Off);
}
