/**
 * @file      guiwindow.h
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
#include <bmds/guiapplication.h>
#include <bmds/guidrag.h>
#include <bmds/region.h>
#include <bmds/widget.h>
#include <bmds/windowmanager.h>

BMDS_NAMESPACE_BEGIN

class MenuBar;
class ScrollArea;

/**
 * @brief A window on the window manager: the root of its widgets
 *        (`devplan/gui.md` §4b).
 *
 * Its geometry is its client area (from 0, 0). The central widget, if set,
 * fills it; else it is filled in the face's color. The mouse goes to the
 * deepest widget under it, and after a press to the pressed widget until the
 * release; keys to the focus widget. `update()`s are gathered and sent to
 * the window manager after each round of events.
 *
 * Keys (`devplan/gui.md` §4r), in order: Alt and a widget's mnemonic; the
 * focus widget; the window itself (`keyPressed()`); Tab and Shift+Tab, which
 * move the focus through the focusable widgets (around the ends, or to
 * `setTabOut()`'s function); Enter, which clicks the default button; a
 * mnemonic's key alone; then `keyUnused()`. One widget with a mnemonic acts;
 * several take the focus in turn.
 *
 * @par Thread Safety
 * The application's lock (handlers and drawing hold it).
 */
class GuiWindow : public Widget {
        public:
                /** @brief How the window is opened. */
                struct Config {
                                Rect                   rect; ///< Outer, frame included.
                                const char            *title = "";
                                uint8_t                decorations = WindowFrame::Standard;
                                WindowManager::Level   level = WindowManager::Level::Normal;
                                uint16_t               reserve = 0; ///< A panel's strip.
                                bool                   focusable = true;
                                const char            *kind = nullptr;
                                WindowManager::Pointer pointer = WindowManager::Pointer::Arrow;
                                bool reference = false; ///< It draws a reference picture (`drawReference()`).
                                bool focusOnPress = true; ///< False: a press doesn't give it the keys.
                };

                /** @brief Where it is when not maximized, and whether it is (`devplan/editor.md` §18). */
                using Placement = WindowManager::Placement;

                /** @brief Told the window was closed by the window manager (its close button). */
                using Closed = void (*)(void *arg, GuiWindow &window);

                /** @brief Told that Tab (@p forward) or Shift+Tab went past the last or first focusable widget. */
                using TabOut = void (*)(void *arg, GuiWindow &window, bool forward);

                GuiWindow(GuiApplication &app, const Config &config);
                ~GuiWindow() override;

                /** @brief Returns its application. */
                GuiApplication &application() const { return _app; }

                /**
                 * @brief Opens it on the screen (at the config's rectangle).
                 * @return `Ok` (already open too), or the window manager's error.
                 */
                Error show();

                /** @brief Opens it at @p rect (outer) instead. */
                Error show(const Rect &rect);

                /**
                 * @brief Returns its rectangle (outer, not maximized) when it last closed, to open
                 *        it there again (empty: never).
                 */
                Rect lastRect() const { return _lastPlacement.normal; }

                /**
                 * @brief Opens it at @p placement's rectangle (moved onto the work area if it is
                 *        off it, and no larger), then maximized if it was.
                 * @return `Ok`, or as `show()`.
                 */
                Error show(const Placement &placement);

                /** @brief Returns its placement: the window manager's while open, else as it last closed (empty: never). */
                Placement placement() const;


                /** @brief Closes it (it may be shown again). */
                void close();

                /**
                 * @brief Moves it (outer) to (@p x, @p y), and `screenRect()` with it: a
                 *        panel moved to another edge reserves that edge instead.
                 * @return `Ok`, `InvalidState` (not open, maximized), or the window manager's error.
                 */
                Error move(uint16_t x, uint16_t y);

                /** @brief Returns true while open. */
                bool isShown() const { return _id.load(std::memory_order_acquire) != 0; }

                /** @brief Returns its slot in its application (its events carry it). */
                uint8_t slot() const { return _slot; }

                /** @brief Returns its slot's generation (its events carry it). */
                uint8_t slotGeneration() const { return _generation; }

                /** @brief Returns its window manager's number (0: not open). */
                uint8_t id() const { return _id.load(std::memory_order_acquire); }

                /** @brief Returns its client area on the screen (empty: not open). */
                Rect screenRect() const { return _screen; }

                /** @brief Sets its title (cut at `WindowManager::MaxTitle` bytes), shown or not. */
                void setTitle(StringView title);

                /** @brief Returns its title. */
                StringView title() const { return StringView(_title); }

                /** @brief Sets the widget that fills it (one of its children). */
                void setCentral(Widget *widget);

                /**
                 * @brief Sets its icon (null: none), kept by the caller: the title
                 *        bar's, the panel's (16 × 16).
                 */
                void setIcon(const Icon *icon);

                /** @brief Sets its large icon (null: none; 32 × 32), kept by the caller: Alt+Tab's. */
                void setLargeIcon(const Icon *icon);

                /**
                 * @brief Sets its frame (`WindowFrame`'s flags), shown or not: shown, its outer
                 *        rectangle stays and its client area changes.
                 * @return `Ok`, `Invalid` (not decorations, or too small a window for them).
                 */
                Error setDecorations(uint8_t decorations);

                /**
                 * @brief Sets its level and, a panel's, the strip it reserves (`Config::level`,
                 *        `reserve`) before it is shown. A panel's isn't focused by a press
                 *        (`focusOnPress`), as the system's panel.
                 * @return `Ok`, or `InvalidState` (shown).
                 */
                Error setLevel(WindowManager::Level level, uint16_t reserve);

                /**
                 * @brief Sets the strip a panel's window reserves, shown or not (a panel grown with
                 *        the UI scale).
                 * @return `Ok`, `InvalidState` (not a panel's), or the window manager's error.
                 */
                Error setReserve(uint16_t reserve);

                /** @brief Returns its level. */
                WindowManager::Level level() const { return _config.level; }

                /** @brief Returns the strip it reserves (a panel's). */
                uint16_t reserve() const { return _config.reserve; }

                /** @brief Returns its frame (`WindowFrame`'s flags). */
                uint8_t decorations() const { return _config.decorations; }

                /**
                 * @brief Sets the pointer's shape over all of its client area, its widgets'
                 *        own set aside (a busy window's); `Arrow`: theirs again.
                 */
                void setPointer(WindowManager::Pointer shape);

                /** @brief Returns the shape set with `setPointer()`. */
                WindowManager::Pointer pointer() const { return _forcedPointer; }

                /**
                 * @brief Keeps its client area at least @p width × @p height when the user
                 *        resizes it (0: no minimum but the frame's), shown or not.
                 */
                void setMinimumSize(uint16_t width, uint16_t height);

                /**
                 * @brief Sets the widget keys go to (null: none); both are redrawn, the old one
                 *        told `focusOut()`, then the new one `focusIn()` and its parents
                 *        `childFocused()` (not while a press is handled: it is clicked).
                 */
                void setFocusWidget(Widget *widget);

                /** @brief Returns the widget keys go to, or null. */
                Widget *focusWidget() const { return _focus; }

                /**
                 * @brief Moves the focus to the next (@p forward) or previous visible,
                 *        enabled, focusable widget, around the ends, or tells
                 *        `setTabOut()`'s function at either end.
                 * @return False if nothing took it.
                 */
                bool focusNext(bool forward);

                /** @brief Gives the focus to the first (or @p last) focusable widget. @return False if none. */
                bool focusFirst(bool last = false);

                /** @brief Has @p fn told of Tab past the ends instead of going around (null: around). */
                void setTabOut(TabOut fn, void *arg) {
                        _tabOut = fn;
                        _tabOutArg = arg;
                        return;
                }

                /** @brief Returns true while the window has the window manager's keys. */
                bool isActive() const { return _active; }

                /** @brief Gives it the keys (and raises it). */
                void activate();

                /** @brief Sets the button Enter clicks when the focus widget doesn't use it (null: none). */
                void setDefaultButton(Button *button);

                /** @brief Returns the default button, or null. */
                Button *defaultButton() const { return _default; }

                /** @brief Sets the menu bar F10 opens (null: none), kept by the caller (a child). */
                void setMenuBar(MenuBar *bar) { _menuBar = bar; }

                /** @brief Returns the menu bar, or null. */
                MenuBar *menuBar() const { return _menuBar; }

                /** @brief Has @p fn told when the window manager closes it. */
                void setClosed(Closed fn, void *arg) {
                        _closed = fn;
                        _closedArg = arg;
                        return;
                }

                /**
                 * @brief Starts a drag from @p source (`devplan/clipboard.md` §5d): its types
                 *        offered on the `Drag` selection, then the window manager's drag. Call
                 *        while a press in this window is held (a widget's motion past its
                 *        drag distance); @p source gets `mouseLeft()` then.
                 * @return The drag's number, or `InvalidState` (the press is over), `Busy`,
                 *         `NotExist` (no clipboard), or the window manager's error.
                 */
                Result<uint32_t> startDrag(const GuiDrag &drag, Widget *source);

                /** @brief Asks for @p rect (window coordinates) to be redrawn. */
                void invalidate(const Rect &rect);

                /** @brief The most scroll areas whose pixels a round moves (`scheduleScroll()`). */
                static constexpr size_t MaxScrolls = 4;

                /**
                 * @brief Moves @p area's viewport's pixels @p dy rows (down if positive) at the next
                 *        round, added to what it asked already, and redraws only what that uncovers
                 *        (devplan/tablet-shell.md §4.6 item 3). The round is the window manager's
                 *        update: the whole window's clip, its damage what was asked.
                 * @return False if it can't (full: the caller redraws its viewport instead).
                 */
                bool scheduleScroll(ScrollArea &area, int32_t dy);

                /**
                 * @brief Moves the pixels of @p widget's @p area (its own coordinates) @p dx
                 *        columns (right if positive, a multiple of 4) or @p dy rows at the next
                 *        round, as `scheduleScroll()`: added to what it asked already (its area
                 *        grown to hold both), and only what that uncovers redrawn (a drawer's
                 *        slide, `MasterDetail`).
                 * @return False if it can't (full, or the other axis asked already: the caller
                 *         redraws instead).
                 */
                bool scheduleMove(Widget &widget, const Rect &area, int32_t dx, int32_t dy);

                /**
                 * @brief Moves the gathered redraws into @p out (the application's,
                 *        after events, to give them to the window manager once its
                 *        lock is released).
                 * @return The window's number, or 0 (not shown).
                 */
                uint8_t takeDirty(Region &out);

                /**
                 * @brief Puts the focus widget's rectangle (window coordinates) in @p field while
                 *        it takes text (`Widget::acceptsText()`), else an empty one, if that
                 *        changed since last taken (the application's, for the window manager's
                 *        input method: `WindowManager::setTextField()`).
                 * @return True if it changed.
                 */
                bool takeTextField(Rect &field);

                /**
                 * @brief Makes @p widget (inside it, or the window itself) take a touch screen's
                 *        contacts rather than the pointer's events from fingers (on), or not (devplan/
                 *        tablet.md §6): its rectangle is a touch area while it shows.
                 * @return `Ok`, or `Full` (`WindowManager::MaxTouchAreas` already).
                 */
                Error setTouchWidget(Widget &widget, bool on);

                /**
                 * @brief Puts the touch widgets' rectangles that show in @p areas (@p count of them)
                 *        if they changed since last taken (the application's, for
                 *        `WindowManager::setTouchAreas()`). @return True if they changed.
                 */
                bool takeTouchAreas(Rect (&areas)[WindowManager::MaxTouchAreas], size_t &count);

                /** @brief Forgets the widget being destroyed (`Widget::destroy()`). */
                void forget(Widget *widget);

                /** @brief An event for it (`GuiApplication`). */
                void handle(const GuiApplication::Event &event);

                void                   paint(Painter &painter) override;
                WindowManager::Pointer pointerAt(int x, int y) const override;

        protected:
                /** @brief The window manager closed it (its close button, a popup's dismissal). */
                virtual void closedByManager();

                /**
                 * @brief The user asked to close it (its close box, its window menu's Close,
                 *        Alt+F4): by default it closes (`closedByManager()` follows). Override to
                 *        ask first (unsaved work) and call `close()` when it should go.
                 */
                virtual void closeRequested();

                /**
                 * @brief The screen turned (devplan/tablet.md §2, phase 3): the window manager
                 *        has fitted this window to it already (`resized()` told). The default:
                 *        nothing.
                 */
                virtual void screenChanged() {}

                /**
                 * @brief Draws what its client area should show into @p pixels (B, G,
                 *        R; `win check`, a test aid), when the config says it can.
                 *        On the caller's task, the window manager locked.
                 */
                virtual void drawReference(uint8_t *pixels, size_t stride, uint16_t width, uint16_t height,
                                           const WindowPalette &palette) {
                        (void)pixels;
                        (void)stride;
                        (void)width;
                        (void)height;
                        (void)palette;
                        return;
                }

                /** @brief It gained or lost the keys (`isActive()`); the focus widget is redrawn already. */
                virtual void activeChanged() {}

                /** @brief The pointer came over it (anywhere in it, its widgets too). */
                virtual void pointerEntered() {}

                /** @brief The pointer left it. */
                virtual void pointerLeft() {}

                /**
                 * @brief Sees every key event first, releases too, before any widget (a window
                 *        capturing a key to bind: `devplan/controls.md` §7d). @return True if used:
                 *        nothing else sees it.
                 */
                virtual bool keyFirst(const KeyEvent &event) {
                        (void)event;
                        return false;
                }

                /** @brief A gamepad's event while it has the keys (`devplan/controls.md` §7b). */
                virtual void padEvent(const PadEvent &event) { (void)event; }

                /** @brief A key no widget used. @return True if used. */
                virtual bool keyUnused(const KeyEvent &event) {
                        (void)event;
                        return false;
                }

                void resized() override;

        private:
                static void redraw(void *arg, Painter &painter);
                static void closedEntry(void *arg, const WindowManager::Placement &placement);
                static void keyEntry(void *arg, const KeyEvent &event);
                static void padEntry(void *arg, const PadEvent &event);
                static void activatedEntry(void *arg, bool active);
                static void closeRequestedEntry(void *arg);
                bool        activateMnemonic(uint32_t key);
                void        key(const KeyEvent &event);
                static void resizedEntry(void *arg, uint16_t width, uint16_t height);
                static void wheelEntry(void *arg, int notches);
                static void scrollEntry(void *arg, int dx, int dy);
                static void screenEntry(void *arg, const Rect &screen, const Rect &workArea);
                static void flickEntry(void *arg);
                void        scroll(int dx, int dy);
                void        flickTick();
                void        stopFlick();
                static void mouseEntry(void *arg, const WindowManager::MouseEvent &event);
                static void dropEntry(void *arg, const WindowManager::DropEvent &event);
                static void dragEndedEntry(void *arg, uint32_t drag, DropAction done);
                void        dropEvent(const WindowManager::DropEvent &event);
                void        dragEnded(uint32_t drag, DropAction done);
                static void referenceEntry(void *arg, uint8_t *pixels, size_t stride, uint16_t width, uint16_t height,
                                           const WindowPalette &palette);
                void        queue(GuiApplication::Event event);
                void        paintTree(Widget &widget, Painter &painter);
                void        paintScrolled(Painter &painter); // the scrolls made, then what they uncovered
                void        moveScrolled(Painter &painter);  // its moves, what to draw into _scrollTodo
                static WindowManager::MouseEvent localTo(const Widget &widget, const WindowManager::MouseEvent &event);
                static int16_t                   clampCoordinate(int32_t v);
                void        mouse(const WindowManager::MouseEvent &event);
                void        wheel(int notches);
                void        pointerOver(Widget *widget, int x, int y); // its shape, if it changed
                Widget *aimTouch(Widget *hit, int x, int y); // touch mode's hit areas: the target
                void    nearestTarget(Widget &parent, int x, int y, Widget *&best, int64_t &bestDistance);
                WindowManager::MouseEvent aimed(const WindowManager::MouseEvent &event) const;

                GuiApplication      &_app;
                Config               _config;
                char                 _title[WindowManager::MaxTitle + 1] = {};
                char                 _kind[WindowManager::MaxKind + 1] = {};
                std::atomic<uint8_t> _id{0};
                uint8_t              _slot = 0;
                uint8_t              _generation = 0;
                Rect                 _screen;
                Placement              _lastPlacement; // as it last closed
                Widget              *_central = nullptr;
                const Icon          *_icon = nullptr;
                const Icon          *_largeIcon = nullptr;
                Widget              *_focus = nullptr;
                Widget              *_grab = nullptr;  // pressed: has the mouse until the release
                Widget              *_hover = nullptr; // under the pointer
                Widget                *_flick = nullptr; // a finger drags it (or it coasts after)
                int                    _flickTimer = -1;
                float                  _flickVx = 0, _flickVy = 0; // pixels a ms, the finger's
                float                  _flickRestX = 0, _flickRestY = 0;
                uint64_t               _flickUs = 0;          // the last motion's
                int                    _flickX = 0, _flickY = 0; // the finger's last place (client coordinates)
                Widget                *_thumbDrag = nullptr;     // a scroll indicator's thumb a finger drags
                Widget                *_aim = nullptr;           // a finger's press's target: held on it within reach
                Rect                   _aimShown;                // what of it showed (client coordinates)
                struct FlickSample {
                                int      x = 0, y = 0; // the finger's place (client coordinates)
                                uint64_t us = 0;
                };
                static constexpr size_t FlickSamples = 8;
                FlickSample             _flickSamples[FlickSamples]; // its last places, for its speed at the lift
                uint8_t                 _flickSampleCount = 0;
                uint8_t                 _flickSampleNext = 0;
                void                    flickSample(int x, int y, uint64_t us);
                bool                    flickSpeed(uint64_t now); // _flickVx, _flickVy from the samples
                int                    _scrollRest = 0;       // two fingers' pixels not yet a wheel notch
                Widget                *_dropWidget = nullptr; // a drag over it: the widget that answered
                uint32_t               _dragId = 0;           // this window's drag under way
                GuiDrag::Ended         _dragEnded = nullptr;  // and whom to tell its end
                void                  *_dragEndedArg = nullptr;
                Region               _dirty;
                Rect                   _textField; // as last taken (takeTextField())
                Widget                *_touchWidgets[WindowManager::MaxTouchAreas] = {};
                Rect                   _touchAreas[WindowManager::MaxTouchAreas]; // as last taken
                uint8_t                _touchAreaCount = 0;
                Widget                *_touchGrab = nullptr; // a gesture's widget (§6)
                struct PendingMove {
                                Widget *widget = nullptr;
                                Rect    area; // the widget's own coordinates
                                int32_t dx = 0;
                                int32_t dy = 0;
                };
                PendingMove            _scrolls[MaxScrolls]; // pixels to move at the next round
                uint8_t                _scrollCount = 0;
                Region                 _scrollFresh; // drawn after a scroll was asked, before its round: not moved
                // paintScrolled()'s, off the wm task's stack (its deepest paints render glyphs there): what
                // the moves uncovered and the damage.
                Region                 _scrollTodo;
                static void            touchEntry(void *arg, const WindowManager::TouchEvent &event);
                void                   touch(const WindowManager::TouchEvent &event);
                Closed               _closed = nullptr;
                void                *_closedArg = nullptr;
                TabOut               _tabOut = nullptr;
                void                *_tabOutArg = nullptr;
                Button              *_default = nullptr;
                MenuBar               *_menuBar = nullptr;
                WindowManager::Pointer _pointer = WindowManager::Pointer::Arrow; // the shape set
                bool                   _pointerInside = false; // pointerEntered() told, pointerLeft() not yet
                WindowManager::Pointer _forcedPointer = WindowManager::Pointer::Arrow; // setPointer()'s
                uint16_t               _minWidth = 0;                                  // setMinimumSize()'s
                uint16_t               _minHeight = 0;
                bool                 _active = false;
};

BMDS_NAMESPACE_END
