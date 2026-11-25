/**
 * @file      imufile.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * /dev/imuN: a program's motion stream (devplan/imu.md §3).
 */

#include <cstring>
#include <new>
#include <bmds/deadline.h>
#include <bmds/display.h>
#include <bmds/filehandle.h>
#include <bmds/imu.h>
#include <bmds/imufile.h>
#include <bmds/interrupt.h>
#include <bmds/memory.h>
#include <bmds/semaphore.h>
#include <bmds/vfs.h>

BMDS_NAMESPACE_BEGIN

namespace {

        constexpr size_t RingHeader = (sizeof(ByteRing) + 15) & ~size_t(15);

        size_t powerOfTwoAtLeast(size_t n) {
                size_t p = 1;
                while (p < n) p <<= 1;
                return p;
        }

        // The first value in @p table at least @p v (the last if none).
        uint32_t roundUp(uint32_t v, std::initializer_list<uint32_t> table) {
                uint32_t last = 0;
                for (uint32_t t : table) {
                        if (t >= v) return t;
                        last = t;
                }
                return last;
        }

} // namespace

Error ImuFile::addFiles() {
        static constexpr const char *Names[] = {"imu0", "imu"};
        for (const char *name : Names) {
                Vfs::DeviceFile file;
                file.name = name;
                file.open = [](void *, uint8_t flags) -> Result<FileHandle::Ptr> {
                        if ((flags & Vfs::Write) != 0 || (flags & Vfs::Read) == 0)
                                return makeError<FileHandle::Ptr>(Error::Invalid); // read only
                        void *mem = Memory::alloc(MemSpace::Psram, sizeof(ImuFile));
                        if (mem == nullptr) return makeError<FileHandle::Ptr>(Error::NoMem);
                        auto                   *f = ::new (mem) ImuFile();
                        Error                   err = f->configure(Config{});
                        Result<FileHandle::Ptr> handle =
                                err.isOk() ? FileHandle::open(*f, FileHandle::Read) : makeError<FileHandle::Ptr>(err);
                        if (handle.error().isError()) f->handleClosed(0);
                        return handle;
                };
                file.arg = nullptr;
                if (Error err = Vfs::addDeviceFile(file); err.isError()) return err;
        }
        return Error::Ok;
}

Result<ImuFile::Config> ImuFile::resolve(const Config &asked) {
        if ((asked.flags & ~(Accel | Gyro)) != 0) return makeError<Config>(Error::Invalid);
        Config c;
        c.rateHz = asked.rateHz == 0 ? 100 : roundUp(asked.rateHz, {25, 50, 100, 200, 400});
        c.accelRangeG = asked.accelRangeG == 0 ? 4 : roundUp(asked.accelRangeG, {2, 4, 8, 16});
        c.gyroRangeDps = asked.gyroRangeDps == 0 ? 1000 : roundUp(asked.gyroRangeDps, {125, 250, 500, 1000, 2000});
        c.ringRecords = asked.ringRecords == 0 ? c.rateHz : asked.ringRecords;
        if (c.ringRecords > 10 * 400) c.ringRecords = 10 * 400; // ten seconds at the fastest
        c.wakeRecords = asked.wakeRecords == 0 ? (c.rateHz + 9) / 10 : asked.wakeRecords;
        if (c.wakeRecords > c.ringRecords) c.wakeRecords = c.ringRecords;
        c.flags = asked.flags == 0 ? (Accel | Gyro) : asked.flags;
        return makeResult(c);
}

ImuFile::~ImuFile() {
        if (_ring != nullptr) _ring->~ByteRing();
        Memory::free(_storage);
}

Error ImuFile::openRingLocked() {
        if (_ring != nullptr) _ring->~ByteRing();
        Memory::free(_storage);
        _ring = nullptr;
        const size_t bytes = powerOfTwoAtLeast(size_t(_config.ringRecords) * sizeof(Record));
        _storage = static_cast<uint8_t *>(Memory::alloc(MemSpace::Psram, RingHeader + bytes));
        if (_storage == nullptr) return Error::NoMem;
        _ring = new (_storage) ByteRing(WritableByteSpan(_storage + RingHeader, bytes));
        return Error::Ok;
}

Error ImuFile::configure(const Config &asked) {
        auto [c, err] = resolve(asked);
        if (err.isError()) return err;
        Imu::removeStream(*this); // not fed while its ring changes
        {
                Mutex::Locker locker(_lock, WaitForever);
                _config = c;
                _skip = 0;
                _dropped.store(0, std::memory_order_relaxed);
                _delivered.store(0, std::memory_order_relaxed);
                err = openRingLocked();
        }
        if (err.isOk()) err = Imu::addStream(*this);
        return err;
}

ImuFile::Config ImuFile::config() {
        Mutex::Locker locker(_lock, WaitForever);
        return _config;
}

ImuFile::Status ImuFile::status() {
        Status             s;
        const Imu::Running r = Imu::running();
        {
                Mutex::Locker locker(_lock, WaitForever);
                s.rateHz = _config.rateHz;
                s.flags = _config.flags;
                s.queued = _ring != nullptr ? static_cast<uint32_t>(_ring->available() / sizeof(Record)) : 0;
        }
        s.chipRateHz = r.rateHz;
        s.accelRangeG = r.accelRangeG;
        s.gyroRangeDps = r.gyroRangeDps;
        s.dropped = _dropped.load(std::memory_order_relaxed);
        s.delivered = _delivered.load(std::memory_order_relaxed);
        // The turn running (the setting is only what the next start takes).
        auto [d, derr] = Display::display(0);
        s.rotationDegrees = derr.isOk() && d->isRunning() ? uint32_t(d->turn()) * 90 : uint32_t(Display::rotation()) * 90;
        return s;
}

void ImuFile::push(const Record *records, size_t n, uint32_t chipRateHz) {
        const uint32_t every = chipRateHz / (_config.rateHz != 0 ? _config.rateHz : chipRateHz);
        bool           any = false;
        {
                Mutex::Locker locker(_lock, WaitForever);
                if (_ring == nullptr) return;
                for (size_t i = 0; i < n; ++i) {
                        if (_skip != 0) {
                                --_skip;
                                continue;
                        }
                        _skip = every > 0 ? every - 1 : 0;
                        Record r = records[i];
                        if ((_config.flags & Accel) == 0) r.accel[0] = r.accel[1] = r.accel[2] = 0;
                        if ((_config.flags & Gyro) == 0) r.gyro[0] = r.gyro[1] = r.gyro[2] = 0;
                        // Full: the oldest record goes.
                        if (_ring->freeSpace() < sizeof(Record)) {
                                _ring->consume(sizeof(Record));
                                _dropped.fetch_add(1, std::memory_order_relaxed);
                        }
                        (void)_ring->push(ByteSpan(reinterpret_cast<const uint8_t *>(&r), sizeof(r)));
                        any = true;
                }
        }
        if (any) _waiters.notify();
        return;
}

Result<size_t> ImuFile::read(WritableByteSpan buf, unsigned int timeoutMs) {
        const size_t wanted = buf.size() / sizeof(Record) * sizeof(Record);
        if (wanted == 0) return makeError<size_t>(Error::Invalid);
        Semaphore       wake(1, 0);
        WaitList::Entry entry(_waiters, wake);
        const Deadline  deadline(timeoutMs);
        for (;;) {
                size_t got = 0;
                {
                        Mutex::Locker locker(_lock, WaitForever);
                        if (_ring == nullptr) return makeError<size_t>(Error::InvalidState);
                        const size_t ready = _ring->available() / sizeof(Record) * sizeof(Record);
                        got = _ring->pop(buf.first(ready < wanted ? ready : wanted));
                }
                if (got > 0) {
                        // What there is: a reader waits for one record, not for all it asked.
                        _delivered.fetch_add(got / sizeof(Record), std::memory_order_relaxed);
                        return makeResult(got);
                }
                if (!entry.isAdded()) return makeError<size_t>(Error::Busy);
                const Error err = Interrupt::wait(Interrupt::current(), wake, deadline);
                if (err.isError()) return makeError<size_t>(err);
        }
}

Result<size_t> ImuFile::write(ByteSpan, unsigned int) {
        return makeError<size_t>(Error::NotSupported);
}

uint8_t ImuFile::readiness() {
        Mutex::Locker locker(_lock, WaitForever);
        if (_ring == nullptr) return 0;
        return _ring->available() / sizeof(Record) >= _config.wakeRecords ? Readable : 0;
}

void ImuFile::handleClosed(uint8_t) {
        Imu::removeStream(*this);
        this->~ImuFile();
        Memory::free(this);
        return;
}

BMDS_NAMESPACE_END
