/**
 * @file      surface.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <bmds/blitchain.h>
#include <bmds/config.h>
#include <bmds/error.h>
#include <bmds/memory.h>
#include <bmds/rect.h>
#include <bmds/result.h>
#include <bmds/semaphore.h>
#include <bmds/span.h>
#include <bmds/waitlist.h>

BMDS_NAMESPACE_BEGIN

class Deadline;
class Ppa;
class Scanout;
struct ScanoutIsr;

/**
 * @brief A picture in PSRAM, RGB888 (B, G, R bytes), single or double
 *        buffered (`devplan/display.md` §5c, `devplan/windows.md` §0).
 *
 * Drawing is the same whatever the buffering and goes to the right buffer:
 * the only one, or with two the one not shown. A double-buffered surface
 * shows what was drawn when `present()` swaps it, at the start of the next
 * frame (the scanout makes the swap; without one it is made at once), and
 * the changes drawn since the last present are copied into the other buffer
 * before the next drawing, so both stay whole. The changes are kept as a
 * bitmap of tiles (`TileWidth` × `TileHeight`): marking is cheap whatever
 * is drawn, and the copy is of whole tiles. While a swap is pending,
 * drawing waits for it (a mailbox mode, which doesn't, is planned).
 *
 * The CPU never writes the buffers: drawing is by 2D-DMA, from internal
 * RAM. Rows written into PSRAM start and end on 4 bytes, so copies take x
 * and widths in multiples of 4 pixels (`Align`); fills take any rectangle,
 * their edges' groups of 4 pixels read, patched and written back. Small
 * pictures with transparency (a pointer) are drawn the same way
 * (`patch()`).
 *
 * Turned (`Turn`, devplan/tab5.md §3.5: a landscape desktop on a portrait
 * panel), it is drawn into one buffer as it is seen and scanned from two
 * others, turned: each present waits for the last swap, has the PPA turn
 * the tiles it and the present before it changed into the back one, and
 * asks for the swap. Drawing never waits for a swap; everything that reads
 * the surface (`shown()`, `drawn()`) reads the picture as drawn. It holds
 * the PPA while started.
 *
 * @par Thread Safety
 * One drawing task at a time; `frames()` and `waitShown()` from any task.
 */
class Surface {
        public:
                /** @brief How many buffers. */
                enum class Buffering : uint8_t {
                        Single, ///< Drawn while shown (a drawing can tear): no memory beside the picture.
                        Double, ///< Drawn behind, shown by `present()` at a frame's start.
                };

                /** @brief Counts since `start()`. */
                struct Stats {
                                uint32_t presents = 0;      ///< Presents asked for.
                                uint32_t forwards = 0;      ///< Rectangles copied into the other buffer after swaps.
                                uint64_t forwardPixels = 0; ///< Their pixels.
                                uint64_t forwardUs = 0;     ///< Copying them.
                                uint32_t forwardUsMax = 0;
                                uint64_t waitUs = 0; ///< Drawing waiting for a pending swap.
                                uint32_t waitUsMax = 0;
                                uint64_t damageTiles = 0;    ///< Tiles changed, summed over presents (double buffered).
                                uint32_t damageTilesMax = 0; ///< The most one present changed.
                                uint64_t damageRuns = 0;     ///< Runs of changed tiles along a tile row, summed.
                                uint32_t turnJobs = 0;       ///< PPA jobs turning changes into the scan (`Turn`).
                                uint64_t turnPixels = 0;     ///< Their pixels.
                                uint64_t turnUs = 0;         ///< A present's turning, summed.
                                uint32_t turnUsMax = 0;
                };

                /**
                 * @brief Changes pixels in place (`patch()`): @p pixels is the
                 *        rectangle's first, B, G, R bytes, @p stride bytes a line.
                 */
                using Patcher = void (*)(void *arg, uint8_t *pixels, size_t stride);

                /** @brief A source picture's pixels (`startBlit()`). */
                enum class Source : uint8_t {
                        Bgr24,  ///< B, G, R: the surface's own.
                        Rgb565, ///< A little-endian 16-bit word, R in the top 5 bits: widened by the DMA.
                };

                /** @brief A copy inside the surface: @p from to (@p toX, @p toY). */
                struct Copy {
                                Rect     from;
                                uint16_t toX = 0;
                                uint16_t toY = 0;
                };

                /** @brief How a surface is turned onto the scan (`start()`): clockwise. */
                enum class Turn : uint8_t {
                        None,  ///< As drawn.
                        Cw90,  ///< A quarter turn clockwise: the scan is `height()` wide, `width()` tall.
                        Half,  ///< Upside down.
                        Ccw90, ///< A quarter turn counter-clockwise.
                };

                /** @brief Bytes a pixel. */
                static constexpr size_t BytesPerPixel = 3;

                /** @brief The multiple of pixels x and widths are drawn on. */
                static constexpr uint16_t Align = 4;

                /**
                 * @brief Told of every surface's presents (`setPresentHook()`, `devplan/vnc.md` §5b):
                 *        @p tiles the tiles drawn since its last present (`TileWidth` × `TileHeight`,
                 *        @p rows rows of @p rowWords words, bit c of a row's word c / 32), or null
                 *        for all of it (a single-buffered surface keeps none); @p pointerTiles, the
                 *        same, those drawn as the pointer's (`setPointerDrawing()`), or null;
                 *        @p copies the frame's copies inside it (`copy()`), in order, @p copyCount of
                 *        them: their destinations are in neither bitmap (`devplan/vnc.md` §24 C2). On
                 *        the presenting task, before the swap; must not block.
                 */
                using PresentHook = void (*)(void *arg, const Surface &surface, const uint32_t *tiles,
                                             const uint32_t *pointerTiles, const Copy *copies, size_t copyCount,
                                             uint16_t rowWords, uint16_t rows);

                /**
                 * @brief Sets the one present hook for all surfaces (null: none). A hook already
                 *        running when it is changed finishes first only if the caller waits for it.
                 * @par Thread Safety
                 * Any task.
                 */
                static void setPresentHook(PresentHook hook, void *arg);

                /** @brief A damage tile's size (double buffering). */
                static constexpr uint16_t TileWidth = 32;
                static constexpr uint16_t TileHeight = 16;

                Surface() = default;
                ~Surface() { stop(); }
                Surface(const Surface &) = delete;
                Surface &operator=(const Surface &) = delete;

                /**
                 * @brief Allocates the buffers (PSRAM, DMA-capable), black, and the
                 *        2D-DMA it draws with. @p lifetime `System` for surface 0's, kept
                 *        while the display runs (placed apart from blocks that come and go:
                 *        `devplan/psramwindow.md` §3f). @p turn (or @p turnable, even at
                 *        `Turn::None`, so that `setTurn()` may turn it later): scanned turned (double
                 *        buffered whatever @p buffering says: a buffer drawn, two scanned),
                 *        and @p shownHeight tall on the screen (0: its own height): a shorter
                 *        picture (a program's full screen) is scaled up as it is turned, by
                 *        16ths, the whole of it each present, centred, black above and below.
                 * @return `Ok`, `Invalid` (a zero size, a width not a multiple of
                 *         `Align`, or a quarter-turned height either), `InvalidState`
                 *         (started), `NoMem`, `Busy` (turned: the PPA another's), or the
                 *         driver's error.
                 * @blocking
                 */
                Error start(uint16_t width, uint16_t height, Buffering buffering,
                            Memory::Lifetime lifetime = Memory::Lifetime::Normal, Turn turn = Turn::None,
                            uint16_t shownHeight = 0, bool turnable = false);

                /**
                 * @brief Turns it onto the scan another way, in place (devplan/tablet.md §2,
                 *        phase 3): a quarter turn from before swaps its sides (the same bytes);
                 *        the picture is black until drawn again, and every tile goes to the scan
                 *        by the next two presents. Nothing may draw meanwhile (the caller's lock).
                 * @return `Ok`, `InvalidState` (not started turned or turnable, or scaled up:
                 *         a program's full screen), `Invalid` (a side not a multiple of `Align`),
                 *         or the swap's wait's error.
                 * @blocking
                 */
                Error setTurn(Turn turn);

                /** @brief Returns true if scanned through the PPA (turned, or turnable): `setTurn()` works. */
                bool isTurned() const { return _turned; }

                /** @brief Frees everything. Not while a scanout shows it. Idempotent. */
                void stop();

                /** @brief Returns true between `start()` and `stop()`. */
                bool isStarted() const { return _buffers[0] != nullptr; }

                uint16_t  width() const { return _width; }
                uint16_t  height() const { return _height; }
                Buffering buffering() const { return _buffering; }
                Turn      turn() const { return _turn; }
                /** @brief Returns the rows it fills on the screen, turned (`start()`); else its height. */
                uint16_t shownHeight() const { return _turned ? _shownHeight : _height; }

                /** @brief Returns the bytes from one line to the next. */
                size_t stride() const { return size_t(_width) * BytesPerPixel; }

                /** @brief Returns the whole surface as a rectangle. */
                Rect bounds() const { return Rect{0, 0, _width, _height}; }

                /**
                 * @brief Fills @p rect with @p rgb (0xRRGGBB). Sides off the 4-pixel
                 *        columns cost a read and a write of their groups (two
                 *        jobs for all of a call's).
                 * @return `Ok`, `InvalidState` (not started), `Invalid` (outside),
                 *         `Timeout`, or the driver's error.
                 * @blocking Only while a swap is pending, and for the DMA.
                 */
                Error fill(const Rect &rect, uint32_t rgb, unsigned int timeoutMs);

                /**
                 * @brief Fills every rectangle of @p rects with @p rgb, as few
                 *        2D-DMA jobs as fit (up to 32 rectangles a job): the
                 *        cheap way to draw many.
                 * @return As `fill()` (nothing drawn if any rectangle is `Invalid`).
                 * @blocking As `fill()`.
                 */
                Error fill(Span<const Rect> rects, uint32_t rgb, unsigned int timeoutMs);

                /**
                 * @brief Copies @p to's size of RGB888 pixels from @p src (internal
                 *        RAM, @p srcStride bytes a line, a multiple of 3) into @p to.
                 *        Writes @p src back from the cache first.
                 * @return As `fill()`.
                 * @blocking As `fill()`.
                 */
                Error blit(const Rect &to, const uint8_t *src, size_t srcStride, unsigned int timeoutMs);

                /**
                 * @brief Starts copying what of @p to lies in @p clip (rectangles
                 *        on 4-pixel columns) from @p src as in `blit()`, as one job,
                 *        and returns: @p src stays untouched until `wait()` or the
                 *        next drawing call returns.
                 * @return As `blit()`.
                 * @blocking Only while a swap is pending, or for an earlier job.
                 */
                Error startBlit(const Rect &to, const uint8_t *src, size_t srcStride, Span<const Rect> clip,
                                unsigned int timeoutMs) {
                        return startBlit(to, src, srcStride, clip, Source::Bgr24, timeoutMs);
                }

                /**
                 * @brief As `startBlit()`, from @p source pixels (@p srcStride bytes a
                 *        line, a multiple of the source's pixel). RGB565 is widened by
                 *        the 2D-DMA on the way (`devplan/games.md` §10): half the
                 *        source's bytes, no CPU a pixel.
                 * @return As `blit()`.
                 * @blocking Only while a swap is pending, or for an earlier job.
                 */
                Error startBlit(const Rect &to, const uint8_t *src, size_t srcStride, Span<const Rect> clip,
                                Source source, unsigned int timeoutMs) {
                        return startBlit(to, src, srcStride, clip, source, 1, 0, timeoutMs);
                }

                /**
                 * @brief As `startBlit()`, each of @p src's rows written @p repeat times
                 *        down: @p to's row i is @p src's row (@p first + i) / @p repeat
                 *        (@p first below @p repeat). The 2D-DMA reads a row again for
                 *        each: no CPU copies, a @p repeat'th of the source written back.
                 * @return As `blit()`.
                 * @blocking Only while a swap is pending, or for an earlier job.
                 */
                Error startBlit(const Rect &to, const uint8_t *src, size_t srcStride, Span<const Rect> clip,
                                Source source, uint16_t repeat, uint16_t first, unsigned int timeoutMs);

                /** @brief A picture repeated across and down (`startTile()`). */
                struct Tile {
                                const uint8_t *pixels = nullptr; ///< B, G, R (PSRAM or internal RAM).
                                size_t         stride = 0;       ///< Bytes a row: a multiple of 3.
                                uint16_t       width = 0;        ///< Pixels across: a multiple of `Align`.
                                uint16_t       height = 0;       ///< Rows.
                                uint16_t       repeat = 1;       ///< Times each row is written down.
                };

                /**
                 * @brief As `startBlit()`, @p to filled with @p tile repeated across and down:
                 *        @p to's top-left pixel is @p tile's column @p x (a multiple of `Align`,
                 *        below its width) of the row written @p down rows into its repeat
                 *        (row (@p down / repeat) modulo its height). The 2D-DMA reads @p tile
                 *        again for each repeat: no CPU a pixel, @p tile written back once.
                 * @return As `blit()`.
                 * @blocking Only while a swap is pending, or for an earlier job.
                 */
                Error startTile(const Rect &to, const Tile &tile, uint16_t x, uint32_t down, Span<const Rect> clip,
                                unsigned int timeoutMs);

                /**
                 * @brief Says @p rects will be drawn whole (every pixel written) before the next
                 *        `present()`: what of the last present's changes they cover is not copied
                 *        forward (double buffering), only what they cover in part. A window redrawn
                 *        in strips calls it first, so no strip copies forward a tile the next
                 *        overwrites.
                 * @return As `fill()`.
                 * @blocking Only while a swap is pending, and for the copies.
                 */
                Error willDraw(Span<const Rect> rects, unsigned int timeoutMs);

                /**
                 * @brief Readies @p rects (on 4-pixel columns) for another engine to write whole by
                 *        DMA (the PPA's CLUT: `devplan/demo.md` §8a): as `willDraw()`, then this
                 *        surface's own copies finished and the rectangles marked changed. The caller
                 *        writes only inside them, in the back buffer returned (`stride()` bytes a
                 *        line), and finishes before its next call on this surface (`present()` too).
                 * @return The back buffer's first pixel; `InvalidState`, `Invalid`, `Timeout`.
                 * @blocking Only while a swap is pending, and for the copies.
                 */
                Result<uint8_t *> beginWrite(Span<const Rect> rects, unsigned int timeoutMs);

                /**
                 * @brief Waits for a started copy.
                 * @return `Ok` or `Timeout`.
                 * @blocking
                 */
                Error wait(unsigned int timeoutMs);

                /**
                 * @brief Lets this surface batch its drawing (`beginBatch()`): its 2D-DMA chain
                 *        made for @p maxPieces pieces and @p maxRows fill rows a job, and
                 *        @p lineBytes of internal DMA RAM for fills' colour lines (at least a
                 *        row's bytes). For a surface drawn in many small pieces (the desktop's).
                 * @return `Ok`, `Invalid`, `NoMem` (the surface as it was), or the chain's error.
                 * @blocking A job under way.
                 */
                Error enableBatching(size_t maxPieces, size_t maxRows, size_t lineBytes);

                /**
                 * @brief From now on, fills and copies from pictures (`startBlit()`) are added to
                 *        one 2D-DMA job instead of each running its own (`devplan/windows.md`
                 *        §4n): the job runs when it is full, before anything that reads this
                 *        surface or a picture of the caller's, at `present()`, `wait()` and
                 *        `endBatch()`. A source given to `startBlit()` stays untouched until
                 *        `wait()`. Without `enableBatching()`, nothing changes.
                 */
                void beginBatch() {
                        if (_lines != nullptr) _batching = true;
                        return;
                }

                /**
                 * @brief Runs what the batch holds, waits for it, and ends batching.
                 * @return `Ok`, `Timeout`, or the chain's error.
                 * @blocking
                 */
                Error endBatch(unsigned int timeoutMs);

                /**
                 * @brief What is drawn from now on (@p on) is the pointer's (the window manager's own,
                 *        and what it covers put back; `devplan/vnc.md` §22): its tiles are given to the
                 *        present hook apart (`pointerTiles`), for watchers that leave the pointer out.
                 *        Double-buffered only (else nothing changes).
                 * @par Thread Safety
                 * The drawing task's.
                 */
                void setPointerDrawing(bool on) {
                        _pointerDrawing = on;
                        return;
                }

                /** @brief Returns the 2D-DMA jobs run since `start()` (both chains). */
                uint32_t jobs() const { return _chain.jobs() + _widen.jobs(); }

                /**
                 * @brief Reads @p rect (any x and width) into internal RAM, lets
                 *        @p patcher change it there, and writes it back: two 2D-DMA
                 *        jobs, for something small drawn over what is there (the
                 *        pointer). At most a surface line's bytes in all (its 4-pixel
                 *        groups, a row each).
                 * @return As `fill()`; `Invalid` too for a rectangle that is too big.
                 * @blocking As `fill()`.
                 */
                Error patch(const Rect &rect, Patcher patcher, void *arg, unsigned int timeoutMs);

                /**
                 * @brief Makes @p copies inside the surface, in order, a later one
                 *        reading what an earlier one wrote (up to 32 a job). All
                 *        on 4-pixel columns; a copy's source and destination may
                 *        overlap only moving up or left.
                 * @return As `fill()`.
                 * @blocking As `fill()`.
                 */
                Error copy(Span<const Copy> copies, unsigned int timeoutMs);

                /**
                 * @brief Shows what was drawn: with two buffers, swaps them at the
                 *        start of the next frame; with one, nothing (it is shown).
                 * @return The present's number, for `waitShown()`; `InvalidState`
                 *         (not started) or `Timeout` (a swap still pending, for now).
                 * @blocking Only while an earlier swap is pending.
                 */
                Result<uint32_t> present(unsigned int timeoutMs);

                /**
                 * @brief Waits until present @p number is on the screen.
                 * @return `Ok` or `Timeout`.
                 * @blocking
                 */
                Error waitShown(uint32_t number, unsigned int timeoutMs);

                /**
                 * @brief Waits until the scanout begins a frame after frame
                 *        @p seen (a value of `frames()`): a frame's pace.
                 * @return `Ok` or `Timeout` (no scan).
                 * @blocking
                 */
                Error waitFrame(uint32_t seen, unsigned int timeoutMs);

                /** @brief Returns the frames the scanout has begun with it. @nonblocking */
                uint32_t frames() const { return _frames.load(std::memory_order_acquire); }

                /** @brief Returns the presents shown so far. @nonblocking */
                uint32_t shownPresents() const { return _shown.load(std::memory_order_acquire); }

                /** @brief Returns true while a scanout shows it. @nonblocking */
                bool isScanning() const { return _scanning.load(std::memory_order_acquire); }

                /** @brief Returns true from a double-buffered present until its swap. @nonblocking */
                bool isSwapPending() const { return _asked.load(std::memory_order_acquire); }

                /** @brief Returns the counts. */
                Stats stats() const { return _stats; }

                /** @brief What `compareScan()` found. */
                struct ScanComparison {
                                uint32_t pixels = 0; ///< Compared.
                                uint32_t differ = 0; ///< Off by more than a step of RGB565's in a channel.
                                uint16_t firstX = 0; ///< The first that differs (the picture's coordinates).
                                uint16_t firstY = 0;
                                uint32_t drawn = 0;   ///< Its colour drawn, 0xRRGGBB.
                                uint16_t scanned = 0; ///< And on the scan, RGB565.
                };

                /**
                 * @brief Compares the picture shown with what is drawn, every pixel, through the turn
                 *        and the narrowing to RGB565 (a turned surface not scaled: devplan/tablet-shell.md
                 *        §4.6 item 3; a test aid). Meaningful while nothing is drawn.
                 * @return `Ok`, or `NotSupported` (not turned, or scaled).
                 */
                Error compareScan(ScanComparison &out) const;

                /** @brief Returns the buffer being shown (turned: the picture as drawn). */
                const uint8_t *shown() const {
                        return _turned ? _buffers[0] : _buffers[_front.load(std::memory_order_acquire)];
                }

                /**
                 * @brief Returns the buffer drawn into: double buffered, the one the next present asks
                 *        for (in a present's hook, the picture it presents); single, the shown one.
                 */
                const uint8_t *drawn() const {
                        if (_turned) return _buffers[0];
                        const uint32_t front = _front.load(std::memory_order_acquire);
                        return _buffers[_buffering == Buffering::Double ? front ^ 1 : front];
                }

                /**
                 * @brief Holds the swaps while @p held (counted: each hold released once): a present
                 *        stays pending, so `shown()` stays the same buffer for a reader that takes
                 *        longer than a frame (a screenshot). A swap already begun ends at the next
                 *        frame's start: wait for one (`waitFrame()`) after holding. Not scanned, a
                 *        present held is swapped when the last hold is released.
                 * @nonblocking Its drawer blocks in its next present meanwhile.
                 */
                void holdSwaps(bool held) {
                        if (held) {
                                _swapHolds.fetch_add(1, std::memory_order_seq_cst);
                        } else if (_swapHolds.fetch_sub(1, std::memory_order_seq_cst) == 1 &&
                                   !_scanning.load(std::memory_order_acquire)) {
                                swapNow();
                        }
                        return;
                }

        private:
                friend class Scanout;
                friend struct ScanoutIsr;

                // For the scanout (its interrupt, which runs with the flash's cache off: everything it
                // calls here is forced inline, as an inline function the compiler leaves out of line
                // lands in flash. Found 2026-11-23: askedFromIsr() out of line in flash, a cache
                // error at the first swap during an update's flash write; docs/platforms/esp32p4.md).
                // While the flash is written (the cache off), @p notify false: the waiters, whose
                // semaphores may be on stacks in PSRAM, are woken by notifyFromIsr() afterwards.
                [[gnu::always_inline]] const uint8_t *askedFromIsr() const {
                        const uint32_t i = _front.load(std::memory_order_relaxed) ^ 1;
                        return _turned ? _scan[i] : _buffers[i];
                }
                // The scan's side: turned, the scan buffers and their (turned) size.
                const uint8_t *scanBuffer(uint32_t i) const { return _turned ? _scan[i] : _buffers[i]; }
                const uint8_t *scanned() const { return scanBuffer(_front.load(std::memory_order_acquire)); }
                bool           isQuarterTurned() const { return _turn == Turn::Cw90 || _turn == Turn::Ccw90; }
                uint16_t       scanWidth() const { return isQuarterTurned() ? shownHeight() : _width; }
                uint16_t       scanHeight() const { return isQuarterTurned() ? _width : shownHeight(); }
                // Turned, the scan buffers are RGB565 (devplan/tab5.md step 18: a third less for the scan
                // to read and the PPA to write), and the link carries them so to the panel.
                size_t scanBytesPerPixel() const { return _turned ? 2 : BytesPerPixel; }
                size_t scanStride() const { return size_t(scanWidth()) * scanBytesPerPixel(); }
                // A present waits to be swapped in, and no hold keeps it waiting.
                [[gnu::always_inline]] bool swapDueFromIsr() const {
                        return _asked.load(std::memory_order_acquire) &&
                               _swapHolds.load(std::memory_order_acquire) == 0;
                }
                void           swappedFromIsr(bool notify);
                [[gnu::always_inline]] void frameFromIsr(bool notify) {
                        _frames.fetch_add(1, std::memory_order_release);
                        if (notify) notifyFromIsr();
                        return;
                }
                [[gnu::always_inline]] void notifyFromIsr() {
                        if (_waiters.hasWaiters()) _waiters.notifyFromIsr();
                        return;
                }
                void setScanning(bool scanning); // without a scan, a present swaps at once

                uint8_t           *back() const;
                BlitChain::Picture picture(const uint8_t *buffer) const;
                Error              prepare(const Deadline &deadline); // the swap done, the last changes copied
                Error prepareFor(const Deadline &deadline, Span<const Rect> writes, Span<const Rect> reads);
                void  swapNow();
                Result<uint32_t>   presentTurned(const Deadline &deadline);
                Error turnTiles(const uint32_t *tiles, uint8_t *to, const Deadline &deadline); // into a scan buffer
                Error turnAll(uint8_t *to, const Deadline &deadline);
                bool  fits(const Rect &rect) const;   // inside, on 4-pixel columns
                bool  inside(const Rect &rect) const; // inside
                Error fillEdges(Span<const Rect> rects, uint32_t rgb, const Deadline &deadline);
                void  markDamage(const Rect &rect);
                void               markTiles(uint32_t *bits, const Rect &rect) const;
                bool               anyTiles(const uint32_t *bits, const Rect &rect) const;
                void               recordCopy(const Copy &c); // a copy's destination: told, or damage
                Error copyForward(const uint32_t *tiles, const Deadline &deadline);
                template <typename Emit> void forEachTileRect(const uint32_t *tiles, Emit emit) const; // merged runs
                Error runChain(const Deadline &deadline); // the job written run, waited for; fill lines free
                struct FillLine;                          // below
                const FillLine *fillLine(uint32_t rgb, uint16_t width); // a batched fill's lines, or null (no room)
                Error           flushBatch(const Deadline &deadline);   // pending edges resolved, then runChain()
                Error resolveEdges(const Deadline &deadline); // pending edges read, patched, their writes added
                Error coverEdges(const Rect &rect, const Deadline &deadline); // pending edge rows under @p rect dropped
                bool  splitEdge(size_t i, uint16_t row); // pending edge @p i cut at @p row (false: no slot)
                Error addEdge(uint16_t x, uint16_t y, uint16_t rows, uint8_t from, uint8_t to, uint32_t rgb,
                              const Deadline &deadline); // a batched fill's edge group, pending
                template <typename Done> Error waitUntil(Done done, const Deadline &deadline);

                uint8_t              *_buffers[2] = {};
                uint8_t              *_scan[2] = {};  // turned: the scan's buffers
                static size_t         tileWordsFor(uint16_t width, uint16_t height);
                void                  setTiles();
                Ppa                  *_ppa = nullptr; // turned: the PPA that turns
                bool                  _turned = false; // scanned through the PPA (even at Turn::None)
                Turn                  _turn = Turn::None;
                uint16_t              _shownHeight = 0; // turned: the rows it fills, scaled up to them
                uint8_t              *_line = nullptr;  // a fill's line, internal RAM
                uint8_t              *_edges = nullptr; // fills' edge groups being patched, internal RAM
                uint16_t              _width = 0;
                uint16_t              _height = 0;
                Buffering             _buffering = Buffering::Single;
                std::atomic<uint8_t>  _front{0};
                std::atomic<bool>     _asked{false}; // a swap pending
                std::atomic<uint32_t> _swapHolds{0}; // holdSwaps(): swaps wait while non-zero
                std::atomic<bool>     _scanning{false};
                std::atomic<uint32_t> _frames{0};
                std::atomic<uint32_t> _shown{0};          // presents shown
                uint32_t              _presents = 0;      // presents asked for
                uint32_t             *_damage = nullptr;  // tiles drawn since the last present, a bit each
                uint32_t             *_forward = nullptr; // the last present's, still to copy into the other buffer
                uint32_t             *_select = nullptr;  // prepareFor()'s tiles to copy now
                uint32_t             *_pointerDamage = nullptr; // the pointer's tiles drawn since then
                uint32_t             *_copyDamage = nullptr;    // the frame's copies' destinations
                // The frame's copies, told at present (vnc.md §24 C2); past them, copies are damage.
                static constexpr size_t MaxFrameCopies = 8;
                Copy                    _frameCopies[MaxFrameCopies];
                uint8_t                 _frameCopyCount = 0;
                uint16_t              _tileWords = 0;     // words a row of tiles
                uint16_t              _tileRows = 0;
                bool                  _forwardPending = false;
                bool                  _pointerDrawing = false; // marks go to _pointerDamage
                WaitListOf<4>         _waiters; // woken by each swap and each frame
                BlitChain             _chain;
                BlitChain             _widen; // RGB565 sources (started on first use)
                BlitChain               _narrow; // an upright turned surface's changes into its RGB565 scan (first use)
                Stats                 _stats;
                // Batching (enableBatching()): fills' colour lines, kept until the job runs.
                struct FillLine {
                                uint32_t rgb;
                                uint16_t width;
                                uint16_t rows; // of the colour, one after the other
                                uint8_t *line;
                };
                static constexpr size_t MaxFillLines = 8;
                uint8_t                *_lines = nullptr; // internal DMA RAM
                size_t                  _linesBytes = 0;
                size_t                  _linesUsed = 0;
                FillLine                _fillLines[MaxFillLines] = {};
                uint8_t                 _fillLineCount = 0;
                uint8_t                 _fillLineNext = 0; // the slot replaced next when all are used
                bool                    _batching = false;
                // A batch's edge groups (fills' sides off the 4-pixel columns), read and patched
                // together when something meets them (resolveEdges()); a pixel's colour each.
                struct PendingEdge {
                                uint16_t x; // the group's first column
                                uint16_t y;
                                uint16_t rows;
                                uint8_t  mask; // the group's pixels set (bit i: pixel i)
                                uint32_t rgb[Align];
                };
                static constexpr size_t MaxPendingEdges = 64;
                PendingEdge             _edgesPending[MaxPendingEdges] = {};
                uint8_t                 _edgeCount = 0;
                uint16_t                _edgeRows = 0; // the rows they take in _line
};

BMDS_NAMESPACE_END
