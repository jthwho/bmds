/**
 * @file      capturestream.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * A reader's captured audio (devplan/audio.md §28): portable, host-tested.
 */

#include <cstring>
#include <new>
#include <bmds/capturestream.h>
#include <bmds/deadline.h>
#include <bmds/memory.h>
#include <bmds/semaphore.h>

BMDS_NAMESPACE_BEGIN

namespace {

        constexpr size_t RingHeader = (sizeof(ByteRing) + 15) & ~size_t(15);
        constexpr size_t MinRingBytes = 256;

        size_t powerOfTwoAtLeast(size_t n) {
                size_t p = 1;
                while (p < n) p <<= 1;
                return p;
        }

} // namespace

CaptureStream::~CaptureStream() {
        close();
}

Error CaptureStream::open(const Format &format, size_t ringFrames, MemSpace space) {
        if (static_cast<size_t>(format.format) >= SampleFormats::Count ||
            (format.channels != 1 && format.channels != 2 && format.channels != RawChannels) || format.rateHz == 0 ||
            ringFrames == 0)
                return Error::Invalid;
        close();
        _format = format;
        _frameBytes = SampleFormats::bytesPerSample(format.format) * format.channels;
        size_t bytes = powerOfTwoAtLeast(ringFrames * _frameBytes);
        if (bytes < MinRingBytes) bytes = MinRingBytes;
        _storage = static_cast<uint8_t *>(Memory::alloc(space, RingHeader + bytes));
        if (_storage == nullptr) return Error::NoMem;
        _ring = new (_storage) ByteRing(WritableByteSpan(_storage + RingHeader, bytes));
        _space = space;
        _read.store(0, std::memory_order_relaxed);
        _dropped.store(0, std::memory_order_relaxed);
        _position.store(Position{});
        _cancelled.store(false, std::memory_order_relaxed);
        return Error::Ok;
}

void CaptureStream::close() {
        _resampler.release();
        _resampling = false;
        Memory::free(_work);
        Memory::free(_bytes);
        _work = nullptr;
        _bytes = nullptr;
        _workFrames = 0;
        if (_ring != nullptr) _ring->~ByteRing();
        _ring = nullptr;
        Memory::free(_storage);
        _storage = nullptr;
        return;
}

Error CaptureStream::prepare(uint32_t deviceRate, size_t maxFrames) {
        if (_ring == nullptr || deviceRate == 0 || maxFrames == 0) return Error::InvalidState;
        const bool raw = _format.channels == RawChannels;
        if (raw && _format.rateHz != deviceRate) return Error::Invalid;
        _resampling = !raw && _format.rateHz != deviceRate;
        // The most a period makes at the reader's rate (one more for the fraction).
        const size_t outFrames =
                _resampling
                        ? static_cast<size_t>((uint64_t(maxFrames) * _format.rateHz + deviceRate - 1) / deviceRate) + 1
                        : maxFrames;
        const size_t work = outFrames > maxFrames ? outFrames : maxFrames;
        if (work > _workFrames) {
                Memory::free(_work);
                Memory::free(_bytes);
                // The ring's space: the engine converts there once a period.
                _work = static_cast<float *>(Memory::alloc(_space, work * RawChannels * sizeof(float)));
                _bytes = static_cast<uint8_t *>(Memory::alloc(_space, work * _frameBytes));
                _workFrames = (_work != nullptr && _bytes != nullptr) ? work : 0;
                if (_workFrames == 0) return Error::NoMem;
        }
        if (_resampling) return _resampler.configure(deviceRate, _format.rateHz, outFrames, _space);
        _resampler.release();
        return Error::Ok;
}

void CaptureStream::push(const float *stereo, const float *raw, size_t frames, int64_t ns) {
        if (_ring == nullptr || _workFrames == 0 || frames == 0) return;
        if (frames > _workFrames) frames = _workFrames;
        const float  gain = _gain.load(std::memory_order_relaxed);
        const bool   isRaw = _format.channels == RawChannels;
        const float *source = isRaw ? raw : stereo;
        const size_t floats = frames * (isRaw ? RawChannels : 2);
        size_t       made = frames;
        if (_resampling) {
                float *in = _resampler.inputSpace(frames);
                if (in == nullptr) return; // can't: the period is longer than prepared
                std::memcpy(in, stereo, frames * 2 * sizeof(float));
                _resampler.commit(frames);
                const size_t outFrames = _workFrames;
                std::memset(_work, 0, outFrames * 2 * sizeof(float));
                made = _resampler.process(_work, outFrames, gain);
                source = _work;
        } else if (gain != 1.0f) {
                for (size_t i = 0; i < floats; ++i) _work[i] = source[i] * gain;
                source = _work;
        }
        if (made == 0) return;
        // Raw: four channels are two stereo frames each to the converter.
        if (isRaw)
                SampleFormats::fromFloat(_format.format, 2, source, made * 2, _bytes);
        else
                SampleFormats::fromFloat(_format.format, _format.channels, source, made, _bytes);
        {
                Mutex::Locker locker(_lock, WaitForever);
                putLocked(_bytes, made);
        }
        const Position p = _position.load();
        _position.store(Position{p.frames + made, ns});
        _waiters.notify();
        if (_alsoWake != nullptr) _alsoWake->notify();
        return;
}

void CaptureStream::putLocked(const uint8_t *data, size_t frames) {
        const size_t capacity = _ring->capacity() / _frameBytes;
        if (frames > capacity) {
                // Longer than the ring: its newest part.
                _dropped.fetch_add(static_cast<uint32_t>(frames - capacity), std::memory_order_relaxed);
                data += (frames - capacity) * _frameBytes;
                frames = capacity;
        }
        const size_t need = frames * _frameBytes;
        const size_t free = _ring->freeSpace();
        if (need > free) {
                // Full: the oldest whole frames go.
                const size_t dropFrames = (need - free + _frameBytes - 1) / _frameBytes;
                _ring->consume(dropFrames * _frameBytes);
                _dropped.fetch_add(static_cast<uint32_t>(dropFrames), std::memory_order_relaxed);
        }
        (void)_ring->push(ByteSpan(data, need));
        return;
}

Result<size_t> CaptureStream::read(WritableByteSpan buf, bool nonBlocking, Interrupt *interrupt) {
        if (_ring == nullptr) return makeError<size_t>(Error::InvalidState);
        const size_t wanted = buf.size() / _frameBytes * _frameBytes;
        if (wanted == 0) return makeError<size_t>(Error::Invalid);
        Semaphore       wake(1, 0);
        WaitList::Entry entry(_waiters, wake);
        const Deadline  forever(WaitForever);
        size_t          done = 0;
        for (;;) {
                if (_cancelled.load(std::memory_order_acquire) ||
                    (!_attached.load(std::memory_order_acquire) && queuedFrames() == 0)) {
                        // Cancelled, or nothing comes (its device stopped): what there was.
                        if (done > 0) break;
                        return makeError<size_t>(Error::InvalidState);
                }
                {
                        Mutex::Locker locker(_lock, WaitForever);
                        const size_t  ready = _ring->available() / _frameBytes * _frameBytes;
                        const size_t  take = ready < wanted - done ? ready : wanted - done;
                        if (take > 0) done += _ring->pop(buf.mid(done, take));
                }
                if (done == wanted) break;
                if (nonBlocking) {
                        if (done > 0) break;
                        return makeError<size_t>(Error::WouldBlock);
                }
                if (!entry.isAdded()) return makeError<size_t>(Error::Busy);
                const Error err = Interrupt::wait(interrupt, wake, forever);
                if (err.isError()) {
                        _read.fetch_add(done / _frameBytes, std::memory_order_relaxed);
                        return Result<size_t>(done, err);
                }
        }
        _read.fetch_add(done / _frameBytes, std::memory_order_relaxed);
        return makeResult(done);
}

void CaptureStream::reset() {
        if (_ring != nullptr) {
                Mutex::Locker locker(_lock, WaitForever);
                _ring->consume(_ring->available());
        }
        if (_resampling) _resampler.reset();
        _cancelled.store(false, std::memory_order_release);
        return;
}

void CaptureStream::cancel() {
        _cancelled.store(true, std::memory_order_release);
        _waiters.notify();
        return;
}

size_t CaptureStream::queuedFrames() const {
        return _ring == nullptr || _frameBytes == 0 ? 0 : _ring->available() / _frameBytes;
}

size_t CaptureStream::capacityFrames() const {
        return _ring == nullptr || _frameBytes == 0 ? 0 : _ring->capacity() / _frameBytes;
}

BMDS_NAMESPACE_END
