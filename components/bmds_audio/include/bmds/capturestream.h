/**
 * @file      capturestream.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <bmds/bytering.h>
#include <bmds/config.h>
#include <bmds/error.h>
#include <bmds/interrupt.h>
#include <bmds/memspace.h>
#include <bmds/mutex.h>
#include <bmds/resampler.h>
#include <bmds/result.h>
#include <bmds/sampleformat.h>
#include <bmds/seqlocked.h>
#include <bmds/span.h>
#include <bmds/waitlist.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief A reader's stream of captured audio (`devplan/audio.md` §28): the engine pushes each
 *        period of the device's inputs in; the reader takes them out in its format, channels and
 *        rate. A full ring drops its oldest frames, so a late reader catches up to now.
 *
 * One or two channels are the input the device chose (a stereo pair, or one input in both),
 * converted and resampled; four are every input raw, at the device's rate.
 *
 * Thread safety: `push()` on the engine's task, `read()` and the rest on the reader's; the ring
 * is under a mutex (a period's copy at a time).
 */
class CaptureStream {
        public:
                /** @brief What the reader takes. */
                struct Format {
                                SampleFormat format = SampleFormat::S16Le;
                                uint8_t      channels = 2; ///< 1, 2, or `RawChannels`.
                                uint32_t     rateHz = 48000;
                };

                /** @brief Channels that take every input raw (at the device's rate). */
                static constexpr uint8_t RawChannels = 4;

                /** @brief The newest frame captured, as a count and a time. */
                struct Position {
                                uint64_t frames = 0; ///< Frames captured into the ring since it opened (its rate).
                                int64_t  ns = 0;     ///< `Clock::monotonicNs()` of the newest's capture (0: none).
                };

                explicit CaptureStream(const char *label = "capture") : _label(label) {}
                ~CaptureStream();

                CaptureStream(const CaptureStream &) = delete;
                CaptureStream &operator=(const CaptureStream &) = delete;

                /**
                 * @brief Allocates a ring of at least @p ringFrames frames of @p format in @p space.
                 * @return `Ok`, `Invalid`, or `NoMem`.
                 */
                Error open(const Format &format, size_t ringFrames, MemSpace space);

                /** @brief Frees it (detached first). */
                void close();

                bool isOpen() const { return _ring != nullptr; }

                const Format &format() const { return _format; }

                size_t frameBytes() const { return _frameBytes; }

                const char *label() const { return _label; }

                /**
                 * @brief Sets it up for the device's rate, periods of up to @p maxFrames (the
                 *        resampler's history, forgotten). Before it is attached.
                 * @return `Ok`, `Invalid` (raw channels at another rate), or `NoMem`.
                 */
                Error prepare(uint32_t deviceRate, size_t maxFrames);

                /**
                 * @brief Takes a period: @p stereo, `frames` frames of the chosen input as stereo
                 *        floats, and @p raw, the same frames of every input (`RawChannels`
                 *        floats each), the newest captured at @p ns.
                 * @hotpath The engine's.
                 */
                void push(const float *stereo, const float *raw, size_t frames, int64_t ns);

                /**
                 * @brief Reads whole frames into @p buf: all it asks for unless @p nonBlocking
                 *        (then what is there; `WouldBlock` if none).
                 * @return The bytes read, with `Interrupted`, `InvalidState` (cancelled) after some.
                 * @blocking Unless @p nonBlocking.
                 */
                Result<size_t> read(WritableByteSpan buf, bool nonBlocking, Interrupt *interrupt);

                /** @brief Empties it and forgets the resampler's history (detached). */
                void reset();

                /** @brief Wakes a reader, which returns (`InvalidState`) until `reset()`. */
                void cancel();

                /** @brief Sets the gain (linear) applied to what it takes. */
                void setGain(float gain) { _gain.store(gain, std::memory_order_relaxed); }

                size_t queuedFrames() const;

                size_t capacityFrames() const;

                Position position() const { return _position.load(); }

                uint64_t readFrames() const { return _read.load(std::memory_order_relaxed); }

                /** @brief Frames dropped because the ring was full. */
                uint32_t droppedFrames() const { return _dropped.load(std::memory_order_relaxed); }

                /** @brief Woken as frames come and when it is cancelled. */
                WaitList &waiters() { return _waiters; }

                /** @brief Also woken as frames come (a full-duplex fd's writers'), or null. */
                void setAlsoWake(WaitList *list) { _alsoWake = list; }

                /** @brief Returns true while a device feeds it. */
                bool isAttached() const { return _attached.load(std::memory_order_acquire); }

                /** @brief The device's: it feeds it, or no longer (a stop: readers are woken). */
                void setAttached(bool attached) {
                        _attached.store(attached, std::memory_order_release);
                        if (!attached) _waiters.notify();
                        return;
                }

                /** @brief The resampler's delay, at the device's rate. */
                size_t resamplerDelayFrames() const { return _resampling ? _resampler.delayFrames() : 0; }

        private:
                // Adds @p frames frames of @p data (the reader's format) to the ring, dropping the
                // oldest to fit. Under _lock.
                void putLocked(const uint8_t *data, size_t frames);

                const char           *_label;
                Format                _format;
                size_t                _frameBytes = 0;
                uint8_t              *_storage = nullptr;
                MemSpace              _space = MemSpace::Psram;
                ByteRing             *_ring = nullptr;
                Mutex                 _lock;
                Resampler             _resampler;
                bool                  _resampling = false;
                float                *_work = nullptr;  // a period's floats (the resampler's output, the gain's)
                uint8_t              *_bytes = nullptr; // a period converted
                size_t                _workFrames = 0;
                std::atomic<float>    _gain{1.0f};
                std::atomic<bool>     _cancelled{false};
                std::atomic<bool>     _attached{false};
                std::atomic<uint64_t> _read{0};
                std::atomic<uint32_t> _dropped{0};
                SeqLocked<Position>   _position;
                WaitListOf<4>         _waiters;
                WaitList             *_alsoWake = nullptr;
};

BMDS_NAMESPACE_END
