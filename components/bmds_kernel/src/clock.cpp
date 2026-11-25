/**
 * @file      clock.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#include <atomic>
#include <cstring>
#include <bmds/clock.h>
#include <bmds/detail/platform.h>
#include <bmds/seqlocked.h>

BMDS_NAMESPACE_BEGIN

namespace {

        // The zone's rules, and its name when set by name: one value, so
        // they always agree.
        struct KernelZone {
                        TimeZone        rules;
                        Clock::ZoneName name;
        };

        constinit SeqLocked<ClockModel>            model;
        constinit SeqLocked<KernelZone>            zone;
        constinit std::atomic<Clock::ZoneResolver> resolver{nullptr};

        // What the leap-second file and PTP say of TAI less UTC: the change in effect when the file
        // was read, the next one after it, and PTP's. Whole words, for SeqLocked.
        struct Leap {
                        int64_t nextAt = 0;  // UTC seconds; 0: none listed
                        int64_t expires = 0; // UTC seconds
                        int16_t offset = 0;  // the file's, before nextAt
                        int16_t nextOffset = 0;
                        int16_t ptpOffset = 0;
                        uint8_t haveFile = 0;
                        uint8_t havePtp = 0;
        };

        constinit SeqLocked<Leap> leap;

        // An unset clock made to start (at boot) at 1955-11-05 06:15 local time in @p rules: the UTC
        // that reads so. The offset is taken twice, the second time at the first guess, so a zone whose
        // daylight saving changes near there still lands on 6:15.
        void startUnset(const TimeZone &rules) {
                if (model.load().source() != ClockSource::None) return;
                const int64_t local = ClockModel::UnsetEpoch.ns;
                const int64_t guess =
                        local - int64_t(rules.localTime(ClockModel::UnsetEpoch).utcOffset) * 1'000'000'000;
                const int64_t start = local - int64_t(rules.localTime(Timestamp{guess}).utcOffset) * 1'000'000'000;
                model.update([&](ClockModel &m) { m.setUnsetStart(Timestamp{start}); });
                return;
        }

        // A name as the database has them: no path, no ".".
        bool validName(StringView name) {
                return !name.isEmpty() && name.size() <= Clock::MaxZoneName && name[0] != '/' &&
                       name.indexOf('.') == StringView::NPos;
        }

        // Looks @p name up; what the zone becomes. NotExist: refused.
        Error resolve(StringView name, KernelZone &out) {
                out = KernelZone();
                std::memcpy(out.name.name, name.data(), name.size());
                const Clock::ZoneResolver r = resolver.load(std::memory_order_acquire);
                const Error               err = r != nullptr ? r(name, out.rules) : Error(Error::NotReady);
                if (err == Error::NotExist) {
                        out.name.pending = Clock::ZonePending::Unknown;
                        out.rules = TimeZone();
                } else if (err.isError()) {
                        out.name.pending = Clock::ZonePending::NoDatabase;
                        out.rules = TimeZone();
                }
                return err;
        }

} // namespace

int64_t Clock::monotonicNs() {
        return Detail::monotonicUs() * 1000;
}

Timestamp Clock::now() {
        return model.load().wallAt(monotonicNs());
}

bool Clock::isSet() {
        return model.load().source() != ClockSource::None;
}

ClockStatus Clock::status() {
        return model.load().status(monotonicNs());
}

void Clock::setLeapSeconds(const LeapSeconds::Table *table) {
        // At the list's own update, not now: the clock may not be set yet (1955), and the real now
        // is later than the update. A list names at most the one change still to come.
        const int64_t now = table != nullptr ? table->updated : 0;
        leap.update([&](Leap &l) {
                l.haveFile = table != nullptr;
                if (table == nullptr) return;
                l.offset = LeapSeconds::offsetAt(*table, now);
                const LeapSeconds::Entry *next = LeapSeconds::nextAfter(*table, now);
                l.nextAt = next != nullptr ? next->at : 0;
                l.nextOffset = next != nullptr ? next->offset : l.offset;
                l.expires = table->expires;
        });
        return;
}

void Clock::setPtpUtcOffset(int16_t seconds, bool valid) {
        const Leap l = leap.load();
        if ((l.havePtp != 0) == valid && (!valid || l.ptpOffset == seconds)) return;
        leap.update([&](Leap &m) {
                m.havePtp = valid;
                m.ptpOffset = valid ? seconds : 0;
        });
        return;
}

Clock::TaiOffset Clock::taiOffset() {
        const Leap    l = leap.load();
        const int64_t now = Clock::now().ns / Timestamp::NsPerSecond;
        TaiOffset     t;
        t.haveFile = l.haveFile != 0;
        if (t.haveFile) {
                const bool passed = l.nextAt != 0 && now >= l.nextAt;
                t.seconds = passed ? l.nextOffset : l.offset;
                t.fileSeconds = t.seconds;
                t.source = TaiSource::File;
                t.expiresNs = l.expires * Timestamp::NsPerSecond;
                t.stale = now >= l.expires;
                // 1588's flags: the UTC day that ends at the change.
                constexpr int64_t Day = 86'400;
                if (!passed && l.nextAt != 0 && now / Day == (l.nextAt - 1) / Day) {
                        t.leap61 = l.nextOffset > l.offset;
                        t.leap59 = l.nextOffset < l.offset;
                }
        }
        if (l.havePtp != 0) {
                t.seconds = l.ptpOffset;
                t.source = TaiSource::Ptp;
        }
        return t;
}

Timestamp Clock::taiNow() {
        const Timestamp utc = now();
        return Timestamp{utc.ns + int64_t(taiOffset().seconds) * Timestamp::NsPerSecond};
}

void Clock::saveResetRecord() {
        const ClockModel m = model.load();
        if (m.source() == ClockSource::None) return;
        Detail::ClockRecord record;
        // Read the two time bases back to back, so the offset is tight.
        const int64_t persistentNs = Detail::persistentTimeUs() * 1000;
        record.wallMinusPersistentNs = m.wallAt(monotonicNs()).ns - persistentNs;
        record.frequencyPpb = m.frequencyPpb();
        Detail::saveClockRecord(record);
        return;
}

namespace {
        constinit std::atomic<Clock::HardwareClockWriter> hardwareClockWriter{nullptr};
} // namespace

void Clock::setHardwareClockWriter(HardwareClockWriter writer) {
        hardwareClockWriter.store(writer, std::memory_order_release);
        return;
}

Error Clock::set(Timestamp wall, ClockSource source) {
        if (source == ClockSource::None) return Error::Invalid;
        model.update([&](ClockModel &m) { m.set(monotonicNs(), wall, source); });
        Detail::setLibcTime(wall.ns);
        saveResetRecord();
        // A battery-backed clock follows a better source (not itself).
        if (source != ClockSource::Rtc) {
                const HardwareClockWriter writer = hardwareClockWriter.load(std::memory_order_acquire);
                if (writer != nullptr) writer(true);
        }
        return Error();
}

int64_t Clock::adjust(int64_t offsetNs) {
        const int64_t previous = model.update([&](ClockModel &m) { return m.adjust(monotonicNs(), offsetNs); });
        saveResetRecord();
        const HardwareClockWriter writer = hardwareClockWriter.load(std::memory_order_acquire);
        if (writer != nullptr) writer(false);
        return previous;
}

Error Clock::setFrequency(int32_t ppb) {
        const Error err = model.update([&](ClockModel &m) { return m.setFrequency(monotonicNs(), ppb); });
        if (err.isOk()) saveResetRecord();
        return err;
}

namespace {

        // The zone @p tz names (rules, or a name: resolved, or pending), into @p next.
        Error prepareZone(StringView tz, KernelZone &next) {
                if (!TimeZone::isName(tz)) {
                        const Result<TimeZone> parsed = TimeZone::parse(tz);
                        if (parsed.error().isError()) return parsed.error();
                        next.rules = parsed.value();
                        return Error();
                }
                const StringView name = tz.startsWith(':') ? tz.mid(1) : tz;
                if (!validName(name)) return Error::Invalid;
                const Error err = resolve(name, next);
                return err == Error::NotExist ? err : Error();
        }

} // namespace

Error Clock::setTimeZone(StringView tz) {
        KernelZone  next;
        const Error err = prepareZone(tz, next);
        if (err.isOk()) {
                zone.store(next);
                startUnset(next.rules);
        }
        return err;
}

Error Clock::checkTimeZone(StringView tz) {
        KernelZone next;
        return prepareZone(tz, next);
}

TimeZone Clock::timeZone() {
        return zone.load().rules;
}

Clock::ZoneName Clock::zoneName() {
        return zone.load().name;
}

void Clock::setZoneResolver(ZoneResolver r) {
        resolver.store(r, std::memory_order_release);
        retryZoneName();
        return;
}

void Clock::retryZoneName() {
        const ZoneName pending = zone.load().name;
        if (pending.pending == ZonePending::None) return;
        KernelZone next;
        (void)resolve(pending.view(), next);
        // Only if it wasn't set again meanwhile.
        bool changed = false;
        zone.update([&](KernelZone &z) {
                if (z.name.pending == ZonePending::None || z.name.view() != pending.view()) return;
                z = next;
                changed = true;
        });
        if (changed) startUnset(next.rules);
        return;
}

LocalTime Clock::localTime(Timestamp time) {
        return zone.load().rules.localTime(time);
}

BMDS_NAMESPACE_END
