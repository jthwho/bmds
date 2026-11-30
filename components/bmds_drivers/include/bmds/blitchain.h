/**
 * @file      blitchain.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <bmds/config.h>
#include <bmds/error.h>
#include <bmds/semaphore.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief Copies a list of rectangles between pictures as one 2D-DMA job
 *        (`devplan/windows.md` §4b): a chain of transmit descriptors (a
 *        block of a source picture each) and one of receive descriptors (a
 *        block of a destination picture each), so the job's fixed cost is
 *        paid once for all of them.
 *
 * Every piece of a chain goes through the same conversion: none, or RGB565
 * widened to RGB888 by the transmit channel's converter. Never through the
 * CPU's cache: sources are written back by their writers. A fill sends one
 * line of pixels again for every row of a block (a transmit descriptor a
 * row, one receive descriptor), so it needs no picture of its size.
 * A job the hardware never finishes (no end of frame: its channels held,
 * every later call timing out) is ended by force once it is older than
 * `StuckMs`, and said in the log, so it costs a frame rather than every
 * frame after it (`devplan/windows.md` §4k).
 *
 * @par Thread Safety
 * One task at a time.
 */
class BlitChain {
        public:
                /** @brief What the pixels go through. */
                enum class Conversion : uint8_t {
                        None,           ///< Copied as they are (the same size of pixel both sides).
                        Rgb565ToRgb888, ///< 2 bytes a pixel in, 3 out.
                        Rgb888ToRgb565, ///< 3 bytes a pixel (B, G, R) in, 2 out: a 16-bit scan's (tablet-shell.md §4.6).
                };

                /** @brief A picture: @p width pixels a line (its stride), @p height lines. */
                struct Picture {
                                const uint8_t *data = nullptr;
                                uint16_t       width = 0;
                                uint16_t       height = 0;
                                uint8_t        bytesPerPixel = 2; ///< 1 to 4.
                };

                BlitChain() = default;
                ~BlitChain() { stop(); }
                BlitChain(const BlitChain &) = delete;
                BlitChain &operator=(const BlitChain &) = delete;

                /**
                 * @brief Takes a 2D-DMA pool and allocates descriptors for
                 *        @p maxPieces pieces and @p maxRows rows of fills
                 *        (internal DMA RAM, 16 bytes each).
                 * @return `Ok`, `InvalidState` (started), `Invalid` (0 pieces),
                 *         `NoMem`, or the driver's error.
                 */
                Error start(Conversion conversion, size_t maxPieces, size_t maxRows = 0);

                /**
                 * @brief Waits for a job under way (up to 1 s, a stuck one ended), frees
                 *        everything. Idempotent. A job still queued for channels after that
                 *        keeps its memory (said in the log) rather than lose it under the 2D-DMA.
                 */
                void stop();

                /** @brief Returns true between `start()` and `stop()`. */
                bool isStarted() const { return _hw != nullptr; }

                /** @brief Returns the pieces added since the last run. */
                size_t count() const { return _rxCount; }

                /** @brief Returns the most pieces a job takes (`start()`'s). */
                size_t capacity() const { return _max; }

                /** @brief Returns the jobs started since `start()`. */
                uint32_t jobs() const { return _jobs; }

                /** @brief Forgets the pieces added. */
                void clear() {
                        _txCount = 0;
                        _rxCount = 0;
                        return;
                }

                /**
                 * @brief Adds a copy of @p width × @p height pixels from
                 *        (@p fromX, @p fromY) of @p from to (@p toX, @p toY) of @p to.
                 * @return `Ok`, `Full`, `InvalidState`, or `Invalid` (outside a
                 *         picture, or pixel sizes the conversion doesn't take).
                 * @nonblocking
                 */
                Error add(const Picture &from, uint16_t fromX, uint16_t fromY, const Picture &to, uint16_t toX,
                          uint16_t toY, uint16_t width, uint16_t height);

                /**
                 * @brief As `add()`, each of @p from's rows sent @p repeat times down:
                 *        the copy's row i is @p from's row @p fromY + (@p first + i) /
                 *        @p repeat (@p first below @p repeat). A transmit descriptor a
                 *        row, as a fill's: the source's bytes read once a row written.
                 * @return As `add()` (`Full` also when the rows' descriptors don't fit).
                 * @nonblocking
                 */
                Error addRepeated(const Picture &from, uint16_t fromX, uint16_t fromY, uint16_t repeat, uint16_t first,
                                  const Picture &to, uint16_t toX, uint16_t toY, uint16_t width, uint16_t height);

                /**
                 * @brief As `addRepeated()`, @p from's rows starting again from its first after
                 *        its last (a tile repeated down): the copy's row i is @p from's row
                 *        ((@p down + i) / @p repeat) modulo its height. A transmit descriptor for
                 *        each run of @p from's rows (each row with @p repeat above 1).
                 * @return As `add()` (`Full` also when the descriptors don't fit).
                 * @nonblocking
                 */
                Error addTiled(const Picture &from, uint16_t fromX, uint32_t down, uint16_t repeat, const Picture &to,
                               uint16_t toX, uint16_t toY, uint16_t width, uint16_t height);

                /**
                 * @brief Returns the transmit descriptors `addTiled()` takes for those
                 *        arguments (@p rows of a picture @p height rows tall).
                 */
                static size_t tiledDescriptors(uint16_t rows, uint32_t down, uint16_t repeat, uint16_t height);

                /**
                 * @brief Adds a fill of @p width × @p height pixels at (@p toX,
                 *        @p toY) of @p to with the @p width pixels at @p line
                 *        (in the destination's format, DMA-readable), sent once a
                 *        row. Only without a conversion.
                 * @return As `add()`.
                 * @nonblocking
                 */
                Error addFill(const uint8_t *line, const Picture &to, uint16_t toX, uint16_t toY, uint16_t width,
                              uint16_t height);

                /**
                 * @brief As `addFill()`, from @p lineRows rows of the colour at @p line (@p width
                 *        pixels each, one after the other): a transmit descriptor sends up to
                 *        @p lineRows rows, so a tall fill takes that many times fewer.
                 * @return As `add()`.
                 * @nonblocking
                 */
                Error addFill(const uint8_t *line, uint16_t lineRows, const Picture &to, uint16_t toX, uint16_t toY,
                              uint16_t width, uint16_t height);

                /**
                 * @brief Runs the pieces added as one job, waits until they are
                 *        written, and forgets them.
                 * @return `Ok` (also for no pieces), `InvalidState`, `Timeout`, or
                 *         the driver's error.
                 * @blocking
                 */
                Error run(unsigned int timeoutMs);

                /**
                 * @brief Starts the pieces added as one job and forgets them,
                 *        without waiting: the next `add()`, `addFill()` or `run()`
                 *        waits for it, or `wait()`. Sources stay untouched until then.
                 * @return `Ok` (also for no pieces), `InvalidState`, or the driver's error.
                 * @nonblocking
                 */
                Error submit();

                /**
                 * @brief Waits for the job under way, if any.
                 * @return `Ok` or `Timeout`.
                 * @blocking
                 */
                Error wait(unsigned int timeoutMs);

                /** @brief Returns true while a job is under way (or not yet seen done). */
                bool isBusy() const { return _busy; }

                /** @brief The age past which a job is taken as stuck: far longer than any picture's copy takes. */
                static constexpr unsigned int StuckMs = 250;

                /** @brief Returns how many jobs were ended by force since `start()`. */
                uint32_t stuckJobs() const { return _stuck; }

        private:
                struct Hardware;

                Hardware  *_hw = nullptr;
                Semaphore  _done{1, 0};
                bool       _busy = false; // a job enqueued and not yet seen done
                std::atomic<bool> _counted{false}; // in PsramTraffic::drawing (cleared once: its end or a recovery)
                uint64_t          _submittedUs = 0;             // when the job under way was enqueued
                std::atomic<bool> _picked{false};               // the job under way has its channels (the ISR's)
                std::atomic<bool> _overrun{false};              // its receive descriptors ran out (the ISR's)
                uint32_t          _stuck = 0;                   // jobs ended by force
                uint32_t          _jobs = 0;                    // jobs started
                uint16_t          _jobPieces = 0, _jobRows = 0; // the job under way's receive and transmit descriptors
                size_t     _txCount = 0;  // transmit descriptors written
                size_t     _rxCount = 0;  // receive descriptors (pieces) written
                size_t     _max = 0;      // pieces
                size_t     _maxTx = 0;    // transmit descriptors
                Conversion _conversion = Conversion::None;

                Error recover();
                bool  converts(const Picture &from, const Picture &to) const; // its pixels' sizes, in and out

                friend struct BlitChainIsr;
};

BMDS_NAMESPACE_END
