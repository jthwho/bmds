/**
 * @file      display.h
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
#include <bmds/displaylink.h>
#include <bmds/dsipanel.h>
#include <bmds/error.h>
#include <bmds/lt8912b.h>
#include <bmds/result.h>
#include <bmds/scanout.h>
#include <bmds/stats.h>
#include <bmds/surface.h>
#include <bmds/videomodes.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief A display: the scanout, what its DSI link drives (`DisplayLink`: an
 *        HDMI bridge or a panel, devplan/tab5.md §3.4), and surface 0, the
 *        picture it shows (`devplan/display.md` §5c).
 *
 * A panel takes its own timing only: `start()` shows it whatever mode is
 * asked, and `show()` refuses a mode of another size (`NotSupported`) until
 * the full-screen presenter scales into it (devplan/tab5.md step 6).
 *
 * Numbered: the board's is display 0. One user at a time may claim
 * it (the desktop), so commands don't pull the picture from under it.
 *
 * @par Thread Safety
 * `start()`, `stop()` and the claim from one task at a time.
 */
class Display {
        public:
                /** @brief Displays a board can have. */
                static constexpr size_t MaxDisplays = 1;

                /**
                 * @brief Returns display @p number, its link attached on first use.
                 * @return The display, `NotSupported` (no display on this board, or
                 *         no such number), or the link's error.
                 */
                static Result<Display *> display(size_t number);

                Display(DisplayLink &link, uint8_t number);
                Display(const Display &) = delete;
                Display &operator=(const Display &) = delete;

                /** @brief Returns the number. */
                uint8_t number() const { return _number; }

                /**
                 * @brief Returns @p mode fitted to a pixel clock the DSI link can
                 *        make and carry (the front porch takes the difference).
                 * @return The fitted mode, or `NotSupported` (too fast for the link).
                 */
                static Result<VideoTiming> fitMode(const VideoTiming &mode);

                /**
                 * @brief Shows @p mode (fitted by `fitMode()`) from surface 0, made
                 *        for it with @p buffering and black, the DSI lanes at
                 *        @p laneMbps (0: `VideoModes::laneMbps()`, a margin over
                 *        the pixels' need; never under it). Stops whatever ran
                 *        before.
                 * @return `Ok`, `NotSupported`, `Invalid` (a size the scan can't
                 *         take), `NoMem`, or the link's or scanout's error.
                 * @blocking
                 */
                Error start(const VideoTiming &mode, Surface::Buffering buffering, uint32_t laneMbps);

                /**
                 * @brief Sends @p surface (started, @p mode's width, at most its height) in
                 *        @p mode (fitted by `fitMode()` for @p lanes, at least @p minKhz) over
                 *        @p lanes DSI lanes (0: the board's): the link rebuilt at its clock, the
                 *        monitor resyncing; surface 0 kept as it is (`devplan/games.md` §20).
                 * @return `Ok`, `NotSupported`, `Invalid`, or the scanout's error.
                 * @blocking
                 */
                Error show(Surface &surface, const VideoTiming &mode, uint8_t lanes, uint32_t minKhz,
                           unsigned int timeoutMs);

                /**
                 * @brief As `fitMode()`, for @p lanes DSI lanes (0: the board's), at least
                 *        @p minKhz (0: none).
                 */
                static Result<VideoTiming> fitMode(const VideoTiming &mode, uint8_t lanes, uint32_t minKhz);

                /** @brief Sends surface 0 again in its own mode (after `show()`). @blocking */
                Error showDesktop(unsigned int timeoutMs);

                /**
                 * @brief Reads the monitor's EDID (the base block and its first extension) over
                 *        the link's DDC bus (`NotSupported`: none, as a panel has).
                 * @return The EDID, or the bus's error, `Invalid` (a damaged block).
                 * @blocking
                 */
                Result<Edid> monitor();

                /** @brief Reads EDID block @p n (0 or 1) on @p bus into @p block. @blocking */
                static Error readEdidBlock(I2cBus &bus, uint8_t n, uint8_t (&block)[Edid::BlockBytes]);

                /** @brief Stops the picture and frees surface 0. Idempotent. */
                void stop();

                /**
                 * @brief Turns the output off (@p on false) or on again with the display running
                 *        (`devplan/vnc.md` §5a): off, the scan goes on sending black from internal
                 *        RAM (`Scanout::setDark()`: no PSRAM reads) and the link's output goes
                 *        off (the monitor sleeps); surface 0, its frames and swaps go on as when on.
                 *        Kept across `start()`, `show()` and rebuilds of the link.
                 * @return `Ok`, or the scanout's or link's error (the state is set either way and
                 *         applied at the next `start()`).
                 * @blocking
                 */
                Error setOutput(bool on, unsigned int timeoutMs);

                /**
                 * @brief As `setOutput()`, without waiting for the change (a settings watcher's).
                 * @return `Ok`, or the scanout's error.
                 * @nonblocking
                 */
                Error requestOutput(bool on);

                /**
                 * @brief Local input (a keyboard's, mouse's or touch screen's, not injected): its
                 *        time noted (idle's), the picture undimmed, and the output turned back on if it
                 *        is off: always after idle's `idleOff()`, else if `display/output-wake` allows
                 *        (as DPMS wakes a monitor).
                 * @return True if it turned the output on (the waking input is the waking's alone:
                 *         the window manager doesn't pass it on).
                 * @nonblocking Cheap while the output is on (a few loads and a store).
                 */
                bool wake();

                /** @brief Returns when local input last came (uptime ms; 0: none since boot). */
                uint32_t lastInputMs() const { return _lastInputMs.load(std::memory_order_acquire); }

                /** @brief Dims the picture, or brings it back (idle's; a monitor can't). @nonblocking */
                void setDimmed(bool dimmed);

                /** @brief Returns true while idle has it dimmed. */
                bool isDimmed() const { return _dimmed.load(std::memory_order_acquire); }

                /**
                 * @brief Idle: the output off until input (`wake()`), where the output is on by
                 *        `display/output` (`on`). @return True if it turned it off. @nonblocking
                 */
                bool idleOff();

                /** @brief Returns true while idle has the output off. */
                bool isIdleOff() const { return _idleOff.load(std::memory_order_acquire); }

                /** @brief Told on the input's task when `wake()` brings the picture back from idle. */
                using Woken = void (*)(void *arg);

                /** @brief Has @p fn told (idle's timer, armed again). */
                void setWoken(Woken fn, void *arg) {
                        _wokenArg = arg;
                        _woken.store(fn, std::memory_order_release);
                        return;
                }

                /**
                 * @brief Says whether any program watches the screen (`ScreenWatch`): with
                 *        `display/output` = `remote`, the output goes off with the first and on again
                 *        with the last leaving.
                 * @nonblocking
                 */
                void setViewers(bool any);

                /** @brief Returns true while a program watches the screen (`setViewers()`). */
                bool hasViewers() const { return _viewers.load(std::memory_order_acquire); }

                /** @brief Returns false while the output is off (`setOutput()`). @nonblocking */
                bool isOutputOn() const { return _outputOn; }

                /** @brief Returns true while showing. */
                bool isRunning() const { return _scanout.isRunning(); }

                /**
                 * @brief Returns surface 0's mode as the desktop sees it (as fitted; a quarter-turned
                 *        panel's with its sides swapped: 1280×720 for a 720×1280 panel turned).
                 *        `scanout().timing()` is the one sent.
                 */
                const VideoTiming &timing() const { return _view; }

                /** @brief Returns how surface 0 is turned onto the scan (a panel's `display/rotation`). */
                Surface::Turn turn() const { return _surface.turn(); }

                /**
                 * @brief Returns the turn `display/rotation` asks of a panel (the board's for `auto`,
                 *        and for `held` until the motion sensor says).
                 */
                static Surface::Turn rotation();

                /**
                 * @brief Returns the landscape turn: `display/rotation`'s if it is one, else the
                 *        board's (a program's full screen is shown landscape).
                 */
                static Surface::Turn landscapeTurn();

                /** @brief Told that `wantedTurn()` changed: whoever draws turns it (`setTurn()`). */
                using TurnHandler = void (*)(void *arg);

                /** @brief Sets the handler (the window manager's; null: none). */
                void setTurnHandler(TurnHandler handler, void *arg);

                /**
                 * @brief Asks for surface 0 turned @p turn (the setting, or auto-rotate): the
                 *        handler told. A monitor's isn't turned. @nonblocking
                 */
                void requestTurn(Surface::Turn turn);

                /** @brief Returns the turn last asked for (`requestTurn()`, or `start()`'s). */
                Surface::Turn wantedTurn() const { return _wantedTurn.load(std::memory_order_acquire); }

                /**
                 * @brief Turns surface 0 @p turn in place (devplan/tablet.md, phase 3): its sides
                 *        swapped for a quarter turn from before, black until drawn. The caller
                 *        draws it and holds its drawing meanwhile (the window manager, locked).
                 * @return `Ok`, or `Surface::setTurn()`'s error (a monitor's: `InvalidState`).
                 * @blocking
                 */
                Error setTurn(Surface::Turn turn);

                /**
                 * @brief Returns the display's density in pixels an inch, as the desktop's pixels lie
                 *        on its glass (a panel's size from its model, a monitor's from its EDID at
                 *        `start()`), or 0 if its size isn't known.
                 */
                uint16_t ppi() const;

                /** @brief Returns true for a display held in the hand (a panel), false for a monitor. */
                bool isHandheld() const { return _link.kind() == DisplayLink::Kind::Panel; }

                /**
                 * @brief Sets the UI scale (`UiScale`, devplan/uiscale.md) from `display/scale`:
                 *        `auto` from the density (`UiScale::automatic()`), else the percent asked.
                 */
                void applyScale();

                /** @brief Returns surface 0. */
                Surface &surface() { return _surface; }

                /** @brief Returns the scanout. */
                Scanout &scanout() { return _scanout; }

                /** @brief Returns what the DSI link drives. */
                DisplayLink &link() { return _link; }

                /** @brief Returns the HDMI bridge if the link is the LT8912B, else null. */
                Lt8912b *bridge();

                /** @brief Returns the panel if the link is one, else null. */
                DsiPanel *panel();

                /**
                 * @brief Claims the display for @p owner (a name that outlives the claim).
                 * @return `Ok`, or `Busy` (claimed by another).
                 */
                Error claim(const char *owner);

                /** @brief Ends the claim. */
                void release() {
                        _owner = nullptr;
                        return;
                }

                /** @brief Returns who claimed it, or null. */
                const char *owner() const { return _owner; }

        private:
                static void  onLinkRestart(void *arg);
                static Error onLinkUp(void *arg, bool rebuilt);
                static void onDark(void *arg, bool dark);
                static void readStats(void *arg, Span<int64_t> values);
                static void adjustStats(void *arg, size_t index, Stat::Limits &limits);

                DisplayLink      &_link;
                Scanout     _scanout;
                Surface     _surface;
                VideoTiming       _timing; // as sent
                VideoTiming       _view;   // as the desktop sees it (timing())
                std::atomic<Surface::Turn> _wantedTurn{Surface::Turn::None}; // requestTurn()'s
                std::atomic<TurnHandler>   _turnHandler{nullptr};
                void                      *_turnHandlerArg = nullptr;
                uint16_t          _widthMm = 0; // the picture's size on the glass, as the view stands
                uint16_t          _heightMm = 0;
                const char *_owner = nullptr;
                uint8_t     _number;
                bool        _attached = false;
                std::atomic<bool> _outputOn{true}; // setOutput(): read by wake() on input tasks
                void                  idleEnded();     // the output on by anything but wake(): idle starts again
                std::atomic<bool> _viewers{false}; // setViewers()
                std::atomic<uint32_t> _lastInputMs{0}; // wake()'s
                std::atomic<bool>     _dimmed{false};  // setDimmed()
                std::atomic<bool>     _idleOff{false}; // idleOff(), until wake()
                std::atomic<Woken>    _woken{nullptr};
                void                 *_wokenArg = nullptr;

                // Its counters, displayN (devplan/sysmon.md §6); the interrupt's cycles, widened.
                Stats::Group _stats;
                uint32_t     _isrCyclesSeen = 0;
                uint64_t     _isrCyclesTotal = 0;
};

BMDS_NAMESPACE_END
