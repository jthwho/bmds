/**
 * @file      rx8130.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * The RX8130CE's register arithmetic (devplan/time.md §10).
 */

#include <doctest.h>
#include <bmds/rx8130regs.h>

namespace R = bmds::Rx8130Regs;

TEST_CASE("Rx8130: the time registers, both ways") {
        // 2026-11-24 21:07:05 UTC, a Tuesday.
        const int64_t t = bmds::Calendar::daysFromCivil(2026, 11, 24) * 86400 + 21 * 3600 + 7 * 60 + 5;
        uint8_t       regs[R::TimeBytes] = {};
        REQUIRE(R::encode(t, regs).isOk());
        CHECK(regs[0] == 0x05);
        CHECK(regs[1] == 0x07);
        CHECK(regs[2] == 0x21);
        CHECK(regs[3] == 0x04); // Tuesday: bit 2
        CHECK(regs[4] == 0x24);
        CHECK(regs[5] == 0x11);
        CHECK(regs[6] == 0x26);
        CHECK(R::decode(regs).value() == t);
        // The ends of its range, and past them.
        const int64_t first = bmds::Calendar::daysFromCivil(2000, 1, 1) * 86400;
        const int64_t last = bmds::Calendar::daysFromCivil(2100, 1, 1) * 86400 - 1;
        REQUIRE(R::encode(first, regs).isOk());
        CHECK(R::decode(regs).value() == first);
        REQUIRE(R::encode(last, regs).isOk());
        CHECK(R::decode(regs).value() == last);
        CHECK(R::encode(first - 1, regs) == bmds::Error::Invalid);
        CHECK(R::encode(last + 1, regs) == bmds::Error::Invalid);
        // A leap day decodes; one in a common year doesn't.
        uint8_t leap[R::TimeBytes] = {0x00, 0x00, 0x00, 0x01, 0x29, 0x02, 0x28};
        CHECK(R::decode(leap).isOk());
        leap[6] = 0x27;
        CHECK(R::decode(leap).error() == bmds::Error::CorruptData);
        // Not BCD, an hour too many: damaged.
        uint8_t bad[R::TimeBytes] = {0x0a, 0x00, 0x00, 0x01, 0x01, 0x01, 0x26};
        CHECK(R::decode(bad).error() == bmds::Error::CorruptData);
        bad[0] = 0x00;
        bad[2] = 0x24;
        CHECK(R::decode(bad).error() == bmds::Error::CorruptData);
}
