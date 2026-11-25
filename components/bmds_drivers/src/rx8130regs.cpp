/**
 * @file      rx8130regs.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * The RX8130CE's register arithmetic (devplan/time.md §10): portable, host-tested.
 */

#include <bmds/rx8130regs.h>

BMDS_NAMESPACE_BEGIN

namespace Rx8130Regs {

        namespace {

                uint8_t toBcd(unsigned v) {
                        return static_cast<uint8_t>((v / 10) << 4 | (v % 10));
                }

                // -1: not BCD.
                int fromBcd(uint8_t b) {
                        const int hi = b >> 4, lo = b & 0x0f;
                        return hi > 9 || lo > 9 ? -1 : hi * 10 + lo;
                }

        } // namespace

        Error encode(int64_t seconds, uint8_t (&out)[TimeBytes]) {
                const DateTime t = DateTime::fromSeconds(seconds);
                if (t.year < FirstYear || t.year > LastYear) return Error::Invalid;
                out[0] = toBcd(t.second);
                out[1] = toBcd(t.minute);
                out[2] = toBcd(t.hour);
                out[3] = static_cast<uint8_t>(1u << t.weekday);
                out[4] = toBcd(t.day);
                out[5] = toBcd(t.month);
                out[6] = toBcd(static_cast<unsigned>(t.year - FirstYear));
                return Error::Ok;
        }

        Result<int64_t> decode(const uint8_t (&in)[TimeBytes]) {
                const int second = fromBcd(in[0] & 0x7f), minute = fromBcd(in[1] & 0x7f), hour = fromBcd(in[2] & 0x3f);
                const int day = fromBcd(in[4] & 0x3f), month = fromBcd(in[5] & 0x1f), year = fromBcd(in[6]);
                if (second < 0 || second > 59 || minute < 0 || minute > 59 || hour < 0 || hour > 23 || month < 1 ||
                    month > 12 || year < 0 || day < 1 || day > Calendar::daysInMonth(FirstYear + year, unsigned(month)))
                        return makeError<int64_t>(Error::CorruptData);
                const int64_t days = Calendar::daysFromCivil(FirstYear + year, unsigned(month), unsigned(day));
                return makeResult(days * Calendar::SecondsPerDay + hour * 3600 + minute * 60 + second);
        }

} // namespace Rx8130Regs

BMDS_NAMESPACE_END
