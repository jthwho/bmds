/**
 * @file      widget.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <new>
#include <utility>
#include <bmds/bevel.h>
#include <bmds/config.h>
#include <bmds/error.h>
#include <bmds/font.h>
#include <bmds/fontname.h>
#include <bmds/guidrag.h>
#include <bmds/icon.h>
#include <bmds/inputevent.h>
#include <bmds/list.h>
#include <bmds/memory.h>
#include <bmds/mnemonic.h>
#include <bmds/painter.h>
#include <bmds/rect.h>
#include <bmds/stringview.h>
#include <bmds/windowmanager.h>
#include <bmds/uiscale.h>

BMDS_NAMESPACE_BEGIN

class GuiApplication;

class GuiWindow;

/**
 * @brief A size a program or an application gives the toolkit (a layout's spacing and margins, a
 *        widget's least or greatest width): logical pixels, scaled where it is used
 *        (devplan/uiscale.md §6: the user's decision), or device pixels made by `pixels()` (a
 *        width measured on the screen). A `UiScale::Px` constant gives its logical value.
 */
struct GuiLength {
                uint16_t value = 0;
                bool     device = false;

                constexpr GuiLength() = default;
                constexpr GuiLength(int logical) : value(uint16_t(logical)) {}
                constexpr GuiLength(UiScale::Px p) : value(p.logical) {}
                constexpr GuiLength(UiScale::PxColumn p) : value(p.logical) {}

                /** @brief A size in device pixels, used as it is. */
                static constexpr GuiLength pixels(uint16_t v) {
                        GuiLength l;
                        l.value = v;
                        l.device = true;
                        return l;
                }

                /** @brief Returns it in device pixels at the UI scale. */
                uint16_t toPixels() const {
                        return device || value == UINT16_MAX ? value : uint16_t(UiScale::px(value));
                }

                /** @brief As `toPixels()`, across: a multiple of 4 stays on the 4-pixel columns. */
                uint16_t toPixelsAcross() const {
                        if (device || value == UINT16_MAX) return value;
                        return uint16_t(value % 4 == 0 ? UiScale::pxColumn(value) : UiScale::px(value));
                }
};

/** @brief The toolkit's sizes (`devplan/gui.md` §4b, §4e). */
namespace GuiStyle {
        constexpr UiScale::PxColumn ButtonPad{8};         ///< A button's text from its left edge.
        /// A button's height at least (a panel's row); 30 for fingers, its hit area reaching
        /// `TouchTarget` (devplan/tablet-shell.md §4.6 item 1).
        constexpr UiScale::PxTouch  MinButtonHeight{22, 30};
        constexpr UiScale::Px       TouchTarget{40};      ///< A finger's target at least (touch mode's hit areas).
        constexpr UiScale::Px       ButtonInk{6};         ///< A button's height past its font's ink box.
        constexpr uint16_t Column = 4;           ///< Text starts on a multiple of this.
        constexpr UiScale::PxIcon   IconSize{16};         ///< A button's or a menu item's icon (at the UI scale).
        constexpr UiScale::PxIcon   LargeIconSize{32};    ///< A window's large icon, the desktop's.
        constexpr UiScale::PxColumn IconGap{4};           ///< Between an icon and its text.

        /**
         * @brief Returns role @p role's font as the settings last said (`font/ui`...,
         *        `devplan/fonts.md` §6i): the system's, opened again when they change, after
         *        which every application restyles (`Widget::restyle()`).
         * @par Thread Safety
         * Any task (a copy).
         */
        Font font(FontName::Role role = FontName::Role::Ui);

        /**
         * @brief Has @p app restyle its windows on its loop's thread after the fonts change
         *        (`GuiApplication::connect()` calls it; `unfollow()` from its destructor).
         * @return `Ok`, or `Full` (`MaxFollowers` already).
         */
        Error follow(GuiApplication &app);

        /** @brief Applications `follow()` keeps. */
        constexpr size_t MaxFollowers = 32;

        /** @brief Stops telling @p app. */
        void unfollow(GuiApplication &app);

        /**
         * @brief Breaks @p text into lines at most @p width pixels wide in @p font
         *        (`TextWrap::wrap()`: at spaces, at each LF, inside a word too long).
         * @return The lines written into @p lines.
         */
        size_t wrap(StringView text, const Font &font, uint32_t width, Span<StringView> lines);

        /** @brief Returns @p font's ink box in pixels (ascent and descent: 16 for unscii 16). */
        inline uint16_t textHeight(const Font &font) {
                const int h = font.metrics().ascent + font.metrics().descent;
                return static_cast<uint16_t>(h > 0 ? h : 0);
        }

        /** @brief Returns a button's height for @p font: its ink box and `ButtonInk`, `MinButtonHeight` at least. */
        inline uint16_t buttonHeight(const Font &font) {
                const uint16_t h = static_cast<uint16_t>(textHeight(font) + ButtonInk);
                return h > MinButtonHeight ? h : MinButtonHeight;
        }

        /** @brief Returns a line's (a focus ring's, a mark's) thickness at the UI scale: 1 at 100 %. */
        inline uint16_t unit() {
                return uint16_t(UiScale::textWhole());
        }

        /** @brief Writes the ring @p thickness pixels deep inside @p r into @p out (4 disjoint rectangles). */
        inline void ring(const Rect &r, uint16_t thickness, Rect (&out)[4]) {
                const uint16_t t = thickness < r.height / 2 && thickness < r.width / 2 ? thickness : 1;
                out[0] = Rect{r.x, r.y, r.width, t};
                out[1] = Rect{r.x, uint16_t(r.bottom() - t), r.width, t};
                out[2] = Rect{r.x, uint16_t(r.y + t), t, uint16_t(r.height - 2 * t)};
                out[3] = Rect{uint16_t(r.right() - t), uint16_t(r.y + t), t, uint16_t(r.height - 2 * t)};
                return;
        }

        /** @brief Returns the top of a row of @p font's text centred in @p r (@p down: a unit lower, pressed in). */
        inline uint16_t textTop(const Rect &r, const Font &font, bool down = false) {
                const uint16_t h = textHeight(font);
                const uint32_t y = r.y + (r.height > h ? (r.height - h) / 2 : 0);
                return static_cast<uint16_t>(y + (down ? unit() : 0));
        }

        /** @brief Which way `drawArrow()` points. */
        enum class Arrow : uint8_t {
                Up,
                Down,
                Left,
                Right,
        };

        /**
         * @brief Draws a small arrow (a triangle 7 pixels across, 4 deep) in
         *        @p rect's middle, as scroll bars and sorted headers show.
         */
        void drawArrow(Painter &painter, const Rect &rect, Arrow way, uint32_t color);

        /** @brief A clipped painter's pieces kept on the stack (`drawClipped()`). */
        constexpr size_t LocalPieces = 64;

        /**
         * @brief `drawClipped()` without the tools' clip scratch: its storage on the stack for up
         *        to `LocalPieces` pieces, in PSRAM past that (not drawn without it). Not inlined:
         *        its 512 bytes are on the stack only when it runs.
         */
        template <typename Draw>
        __attribute__((noinline)) void drawClippedAside(Painter &painter, const Rect &limit, Draw &draw) {
                const size_t need = painter.clippedStorage();
                Rect         local[LocalPieces];
                List<Rect>   more(MemSpace::Psram);
                Span<Rect>   storage(local, LocalPieces);
                if (need > LocalPieces) {
                        if (more.reserve(need).isError()) return;
                        for (size_t i = 0; i < need; ++i) (void)more.append(Rect());
                        storage = more.span();
                }
                Painter clipped(painter, limit, storage);
                draw(clipped);
                return;
        }

        /**
         * @brief Calls @p draw(painter) with a painter clipped to @p limit (window
         *        coordinates): its storage the tools' clip scratch (`Painter::takeClipScratch()`),
         *        off the stack, as painters nest in a widget's tree under a glyph's rendering;
         *        else `drawClippedAside()`'s. Nothing is drawn if none of @p limit shows.
         */
        template <typename Draw> void drawClipped(Painter &painter, const Rect &limit, Draw draw) {
                if (limit.isEmpty() || !painter.isVisible(limit)) return;
                const size_t     need = painter.clippedStorage();
                const Span<Rect> storage = painter.takeClipScratch(need);
                if (storage.size() != need || need == 0) {
                        drawClippedAside(painter, limit, draw);
                        return;
                }
                {
                        Painter clipped(painter, limit, storage);
                        draw(clipped);
                }
                painter.giveClipScratch(need);
                return;
        }
} // namespace GuiStyle

/** @brief A width and a height. */
struct GuiSize {
                uint16_t width = 0;
                uint16_t height = 0;
};

/**
 * @brief Something drawn in a window that may take the mouse and keys
 *        (`devplan/gui.md` §4b).
 *
 * A widget has a rectangle in its parent (`geometry()`: in the parent's
 * content, `childOffset()`), a parent, and children in the order they were
 * made (`devplan/widget-coordinates.md`). It paints and takes events in its
 * own coordinates (`rect()`: from 0, 0); the translation functions map points
 * between widgets, the window's client area and the screen, as Qt's do. A
 * widget's x in its parent is on a 4-pixel column (layouts place them so), so
 * its own columns are the surface's, as text needs. A widget made with
 * `create()` belongs to its parent, which destroys it (Qt's model); the rest
 * are the caller's. `update()` asks for its rectangle to be redrawn; `paint()`
 * draws it (on the window manager's task, the application's lock held), and
 * must keep inside `rect()`.
 *
 * @par Thread Safety
 * The application's lock (handlers and drawing hold it).
 */
class Widget {
        public:
                /** @brief Makes a widget in @p parent (null: none; a window). */
                explicit Widget(Widget *parent);
                virtual ~Widget();
                Widget(const Widget &) = delete;
                Widget &operator=(const Widget &) = delete;

                /**
                 * @brief Makes a @p T in PSRAM, owned by @p parent (destroyed with it,
                 *        or by `destroy()`).
                 * @return It, or null (no memory).
                 */
                template <typename T, typename... Args> static T *create(Widget *parent, Args &&...args) {
                        void *mem = Memory::alloc(MemSpace::Psram, sizeof(T));
                        if (mem == nullptr) return nullptr;
                        T *widget = ::new (mem) T(parent, std::forward<Args>(args)...);
                        widget->_owned = true;
                        return widget;
                }

                /** @brief Destroys a widget made by `create()` (its parent's update follows). */
                void destroy();

                /** @brief Returns the window it is in (null: none yet). */
                GuiWindow *window() const;

                /** @brief Returns its parent (null: none). */
                Widget *parent() const { return _parent; }

                /** @brief Returns its first child (then `next()`), or null. */
                Widget *firstChild() const { return _first; }

                /** @brief Returns its next sibling, or null. */
                Widget *next() const { return _next; }

                /**
                 * @brief Returns its rectangle in its parent's content (the parent's own
                 *        coordinates less its `childOffset()` for it); for the root, in the window.
                 */
                const Rect &geometry() const { return _rect; }

                /**
                 * @brief Moves and sizes it in its parent's content; `resized()` follows a change
                 *        of size. Its children move with it (they are its own).
                 */
                void setGeometry(const Rect &rect);

                /** @brief Moves it in its parent's content (`setGeometry()` keeping its size). */
                void move(uint16_t x, uint16_t y) { setGeometry(Rect{x, y, _rect.width, _rect.height}); }

                /** @brief Sizes it, its corner kept. */
                void resize(uint16_t width, uint16_t height) { setGeometry(Rect{_rect.x, _rect.y, width, height}); }

                /** @brief Returns its rectangle in its own coordinates: from 0, 0, its size. */
                Rect rect() const { return Rect{0, 0, _rect.width, _rect.height}; }

                /** @brief Returns its size. */
                GuiSize size() const { return GuiSize{_rect.width, _rect.height}; }

                /**
                 * @brief Returns its corner in its parent's own coordinates: its geometry's, plus
                 *        the parent's offset for it (left of or above the parent while it scrolls
                 *        out of sight).
                 */
                Point pos() const;

                /**
                 * @brief Returns where @p child's coordinates (its geometry's) start in its own:
                 *        0, 0 by default; for a scroll area's content, its viewport's corner less
                 *        its scroll (so a scroll moves no child), and 0, 0 for its bars.
                 */
                virtual Point childOffset(const Widget &child) const {
                        (void)child;
                        return Point{};
                }

                /** @brief Returns @p p (its coordinates) in its parent's own (a root's: the window's). */
                Point mapToParent(Point p) const { return p + pos(); }

                /** @brief Returns @p p (its parent's own coordinates) in its own. */
                Point mapFromParent(Point p) const { return p - pos(); }

                /**
                 * @brief Returns @p p (its coordinates) in @p ancestor's own (one of its parents,
                 *        or itself; not one: the window's).
                 */
                Point mapTo(const Widget *ancestor, Point p) const;

                /** @brief Returns @p p (@p ancestor's own coordinates) in its own. */
                Point mapFrom(const Widget *ancestor, Point p) const;

                /** @brief Returns @p p (its coordinates) in its window's client area. */
                Point mapToWindow(Point p) const { return mapTo(nullptr, p); }

                /** @brief Returns @p p (its window's client area) in its own coordinates. */
                Point mapFromWindow(Point p) const { return mapFrom(nullptr, p); }

                /** @brief Returns @p p (its coordinates) on the screen (its window's place, as last known). */
                Point mapToGlobal(Point p) const;

                /** @brief Returns @p p (on the screen) in its own coordinates. */
                Point mapFromGlobal(Point p) const;

                /** @brief Returns its rectangle in its window's client area (signed: it may be partly out). */
                SignedRect windowRect() const {
                        const Point at = mapToWindow(Point{});
                        return SignedRect(at.x, at.y, _rect.width, _rect.height);
                }

                /**
                 * @brief Returns what of it shows in its window's client area: its rectangle cut by
                 *        each parent's `childClip()` and the window; empty if none (or hidden, or
                 *        in no window). What `update()` redraws.
                 */
                Rect visibleRect() const;

                /** @brief Returns what of @p area (its own coordinates) shows in its window, as `visibleRect()`. */
                Rect visibleRect(const Rect &area) const;

                /** @brief Asks for @p area (its own coordinates) to be redrawn, as much as shows. */
                void update(const Rect &area);

                /** @brief Returns true unless hidden. */
                bool isVisible() const { return _visible; }

                /** @brief Shows or hides it (a layout then leaves it out). */
                void setVisible(bool visible);

                /** @brief Returns true unless disabled. */
                bool isEnabled() const { return _enabled; }

                /** @brief Enables or disables it (a disabled one takes no input). */
                void setEnabled(bool enabled);

                /** @brief Asks for its rectangle to be redrawn. */
                void update();

                /**
                 * @brief Returns its font: its own (`setFont()`), or its class's role's
                 *        (`fontRole()`) as the settings say.
                 */
                Font font() const;

                /**
                 * @brief Gives it a font of its own: a name ("IBM Plex Sans 14 bold") or a
                 *        role ("ui", "mono 20"), which follows the settings; empty: its class's
                 *        again. A shown window's layouts run again.
                 * @return `Ok`, `Invalid` (not a font name), `NoMem`.
                 */
                Error setFont(StringView name);

                /** @brief Returns its own font's name as given to `setFont()` ("" for its class's). */
                FontName fontName() const;

                /** @brief Returns its own font's name as text ("ui", "IBM Plex Sans 14 bold"; "" for its class's). */
                StringView fontText() const;

                /** @brief Returns the role its class writes in when it has no font of its own: `ui`. */
                virtual FontName::Role fontRole() const { return FontName::Role::Ui; }

                /** @brief Returns its font's ink box (`GuiStyle::textHeight()`). */
                uint16_t textHeight() const { return GuiStyle::textHeight(font()); }

                /** @brief Returns a button's height in its font (`GuiStyle::buttonHeight()`). */
                uint16_t buttonHeight() const { return GuiStyle::buttonHeight(font()); }

                /**
                 * @brief The fonts changed (or this one's did): it and everything in it open
                 *        their own fonts again (a role follows the settings), are told
                 *        (`styleChanged()`), lay out again at their sizes, and are redrawn.
                 */
                void restyle();

                /** @brief Returns the size it wants (a layout's hint). */
                virtual GuiSize sizeHint() const { return GuiSize(); }

                /**
                 * @brief Returns the height it wants at @p width (wrapped text grows
                 *        as it narrows): its hint's by default. A `ScrollView` asks
                 *        its rows this.
                 */
                virtual uint16_t heightForWidth(uint16_t width) const {
                        (void)width;
                        return sizeHint().height;
                }

                /** @brief Returns its stretch factor in a layout (0: its hint). */
                uint8_t stretch() const { return _stretch; }

                /** @brief Sets its stretch factor in a layout. */
                void setStretch(uint8_t stretch) { _stretch = stretch; }

                /** @brief Returns the widest a layout makes it (device pixels). */
                uint16_t maximumWidth() const { return _maxWidth.toPixelsAcross(); }

                /** @brief Sets the widest a layout makes it (`GuiLength`: logical unless said). */
                void setMaximumWidth(GuiLength width) { _maxWidth = width; }

                /**
                 * @brief Returns the deepest visible child at (@p x, @p y) (its own
                 *        coordinates), or itself; a child is found only inside its
                 *        clip (`childClip()`), and of children over each other, the last
                 *        made (drawn over the others: a drawer over a page).
                 */
                Widget *widgetAt(int x, int y);

                /**
                 * @brief Returns true, and in @p clip (its own coordinates) where
                 *        @p child and what is in it are drawn and take the mouse, if
                 *        @p child is kept inside a rectangle (a `ScrollView`'s rows, in
                 *        its viewport); false (the default): drawn whole.
                 */
                virtual bool childClip(const Widget &child, Rect &clip) const {
                        (void)child;
                        (void)clip;
                        return false;
                }

                /** @brief Draws it (and the window draws its children after). */
                virtual void paint(Painter &painter) { (void)painter; }

                /** @brief Draws over its children, after them (a scroll indicator); nothing by default. */
                virtual void paintOverChildren(Painter &painter) { (void)painter; }

                /**
                 * @brief A finger's drag starts at (@p x, @p y) (its own coordinates) over it, which
                 *        scrolls (`canTouchScroll()`): returns true if it is its own to follow (a scroll
                 *        indicator's thumb, dragged), not a scroll of its content. Then `touchDragMoved()`
                 *        until `touchDragEnded()`. False by default.
                 */
                virtual bool touchDragStarted(int x, int y) {
                        (void)x;
                        (void)y;
                        return false;
                }

                /** @brief The drag `touchDragStarted()` took moved to (@p x, @p y) (its own coordinates). */
                virtual void touchDragMoved(int x, int y) {
                        (void)x;
                        (void)y;
                }

                /** @brief The drag `touchDragStarted()` took ended. */
                virtual void touchDragEnded() {}

                /** @brief Makes it take drags (`dragMoved()`, `dropped()`), or not (the default). */
                void setAcceptsDrops(bool on) { _acceptsDrops = on; }

                /** @brief Returns true if it takes drags. */
                bool acceptsDrops() const { return _acceptsDrops; }

                /**
                 * @brief Asked first about each drag over it and each drop on it, whatever the
                 *        widget's class (the GUI service's `dropTypes`, `devplan/guiprograms.md`
                 *        §11 3e). It answers a drag (`accept()`, `ignore()`) or takes a drop (it
                 *        finishes it), and returns true; false leaves the drag to the widget's own
                 *        `dragMoved()` and `dropped()`.
                 */
                using DropHook = bool (*)(void *arg, Widget &widget, GuiDropEvent &event);

                /** @brief Sets its drop hook (null: none); with one, it takes drags. */
                void setDropHook(DropHook hook, void *arg) {
                        _dropHook = hook;
                        _dropHookArg = arg;
                        return;
                }

                /** @brief Returns true if it takes drags, by its class or its hook. */
                bool takesDrags() const { return _acceptsDrops || _dropHook != nullptr; }

                /** @brief Asks its hook about @p event. @return True if the hook answered it. */
                bool askDropHook(GuiDropEvent &event) {
                        return _dropHook != nullptr && _dropHook(_dropHookArg, *this, event);
                }

                /** @brief What an input hook is asked about (`setInputHook()`). */
                struct InputHookEvent {
                                enum class Type : uint8_t {
                                        Context, ///< A right press: a context menu asked for.
                                        Wheel,   ///< The wheel turned over it (`notches`, away positive).
                                };
                                Type type = Type::Context;
                                int  x = 0; ///< `Context`: in the coordinates of the widget asked.
                                int  y = 0;
                                int  notches = 0;
                };

                /**
                 * @brief Asked about a right press or the wheel over the widget (or over one of its
                 *        children that doesn't take it), before the widget's own handling and
                 *        whatever its class (`devplan/guiprograms.md` §12 4d).
                 * @return True if taken: the widget isn't told.
                 */
                using InputHook = bool (*)(void *arg, Widget &widget, const InputHookEvent &event);

                /** @brief Sets its input hook (null: none). */
                void setInputHook(InputHook hook, void *arg) {
                        _inputHook = hook;
                        _inputHookArg = arg;
                        return;
                }

                /** @brief Asks its hook about @p event. @return True if taken. */
                bool askInputHook(const InputHookEvent &event) {
                        return _inputHook != nullptr && _inputHook(_inputHookArg, *this, event);
                }

                /**
                 * @brief A drag came over it (`devplan/clipboard.md` §5d): answer with
                 *        `accept()` or `ignore()`. By default as `dragMoved()`.
                 */
                virtual void dragEntered(GuiDropEvent &event) { dragMoved(event); }

                /** @brief A drag moved over it (or a key changed): answer again. Ignored by default. */
                virtual void dragMoved(GuiDropEvent &event) { event.ignore(); }

                /** @brief The drag left it (or ended). */
                virtual void dragLeft() {}

                /**
                 * @brief A drag was let go over it: read the data (`GuiDropEvent::read()`),
                 *        then `finish()`. @return True if it took the drop (it will finish
                 *        it), false to refuse (finished as `None`).
                 */
                virtual bool dropped(GuiDropEvent &event) {
                        (void)event;
                        return false;
                }

                /** @brief A button went down over it (the event in its own coordinates, as are all its events). */
                virtual void mousePressed(const WindowManager::MouseEvent &event) { (void)event; }

                /** @brief The button pressed over it came up (anywhere). */
                virtual void mouseReleased(const WindowManager::MouseEvent &event) { (void)event; }

                /** @brief The pointer moved over it (or anywhere while it was pressed). */
                virtual void mouseMoved(const WindowManager::MouseEvent &event) { (void)event; }

                /** @brief The pointer left it (or a popup took the press it held). */
                virtual void mouseLeft() {}

                /**
                 * @brief Returns true if a finger's drag over it should scroll it (devplan/tablet.md
                 *        §2): it scrolls, and has somewhere to go. The default: no.
                 */
                virtual bool canTouchScroll() const { return false; }

                /**
                 * @brief Scrolls by a finger's (or two's) motion, the content following it:
                 *        @p dx right, @p dy down. @return True if it moved (false: at its end).
                 */
                virtual bool touchScroll(int dx, int dy) {
                        (void)dx;
                        (void)dy;
                        return false;
                }

                /**
                 * @brief The wheel turned @p notches (up: positive) with the pointer
                 *        over it; offered to its parents if it returns false.
                 * @return True if used.
                 */
                virtual bool wheelTurned(int notches) {
                        (void)notches;
                        return false;
                }

                /**
                 * @brief Returns the pointer's shape over (@p x, @p y) (its own
                 *        coordinates) of it: its parent's by default (the window's
                 *        own, from its config).
                 */
                virtual WindowManager::Pointer pointerAt(int x, int y) const {
                        if (_parent == nullptr) return WindowManager::Pointer::Arrow;
                        const Point p = mapToParent(Point{x, y});
                        return _parent->pointerAt(p.x, p.y);
                }

                /** @brief A key typed while it has the window's focus. @return True if used. */
                virtual bool keyPressed(const KeyEvent &event) {
                        (void)event;
                        return false;
                }

                /**
                 * @brief A key typed while a widget inside it has the focus, offered
                 *        before that one gets it, innermost first (a tab widget's
                 *        Ctrl+Tab, which a list would take as its own).
                 * @return True if used.
                 */
                virtual bool keyBeforeChild(const KeyEvent &event) {
                        (void)event;
                        return false;
                }

                /**
                 * @brief Returns true if it takes presses (a button, a field, a list): in touch
                 *        mode a finger's press near it, on nothing else that takes them, is its
                 *        own when it is drawn smaller than a finger's target (`GuiStyle::
                 *        TouchTarget`; `devplan/tablet-shell.md` §4.6 item 1). False by default.
                 */
                bool isTouchTarget() const { return _touchTarget; }

                /**
                 * @brief Returns true if a finger's press at (@p x, @p y) (its own coordinates) is
                 *        its own, not one a target nearby may take: `isTouchTarget()` by default; a
                 *        widget drawing parts that take presses beside its children (a tab bar's
                 *        tabs, a splitter's handle) answers by the part.
                 */
                virtual bool ownsTouchAt(int x, int y) const {
                        (void)x;
                        (void)y;
                        return _touchTarget;
                }

                /** @brief Returns true if Tab stops on it, and a press gives it the focus. */
                bool isFocusable() const { return _focusable; }

                /** @brief Makes Tab stop on it, or not (`devplan/gui.md` §4r; buttons and line edits do). */
                void setFocusable(bool focusable) { _focusable = focusable; }

                /** @brief Makes it a touch target (`isTouchTarget()`), or not. */
                void setTouchTarget(bool target) { _touchTarget = target; }

                /**
                 * @brief Returns true if it takes typed text while it has the focus: the window
                 *        manager's input method (an on-screen keyboard) is offered for it
                 *        (devplan/tablet.md §5). False by default.
                 */
                virtual bool acceptsText() const { return false; }

                /**
                 * @brief A touch screen's contact (its own coordinates), for a widget its window
                 *        takes touch for (`GuiWindow::setTouchWidget()`): every contact of a
                 *        gesture whose first finger went down on it, until all have lifted
                 *        (devplan/tablet.md §6). Such a gesture makes no mouse events.
                 */
                virtual void touchEvent(const WindowManager::TouchEvent &event) { (void)event; }

                /** @brief Returns true if it is its window's focus widget. */
                bool hasFocus() const;

                /** @brief Makes it its window's focus widget. */
                void setFocus();

                /** @brief It became its window's focus widget. */
                virtual void focusIn() {}

                /**
                 * @brief It stopped being its window's focus widget (another has it,
                 *        or none): a field commits what was typed.
                 */
                virtual void focusOut() {}

                /**
                 * @brief @p widget, inside it, became the focus widget: told to each
                 *        of its parents, innermost first (a `ScrollView` shows it). Not told
                 *        for a click's focus: what was clicked shows already, and moving it
                 *        would put another under the pointer before the press is handled.
                 */
                virtual void childFocused(Widget &widget) { (void)widget; }

                /**
                 * @brief Returns its tooltip (`devplan/gui.md` §4s): shown when the
                 *        pointer rests on it; empty (the default) for none. Tell
                 *        `GuiApplication::toolTipChanged()` when it changes.
                 */
                virtual StringView toolTip() const { return StringView(); }

                /** @brief Returns its mnemonic's key (`Mnemonic::keyOf()`'s form), or 0: none. */
                virtual uint32_t mnemonic() const { return 0; }

                /**
                 * @brief Its mnemonic was typed and no other widget of its window has it:
                 *        it acts (a button clicks). It takes the focus by default.
                 */
                virtual void mnemonicActivated() { setFocus(); }

        protected:
                /** @brief Its size changed (lay children out here). */
                virtual void resized() {}

                /** @brief Its font or the system's changed: measurements it keeps are out of date. */
                virtual void styleChanged() {}

                /** @brief Its window was set (`GuiWindow`'s, for the root). */
                void setWindow(GuiWindow *window) { _window = window; }

                /**
                 * @brief Fills what of @p area (its own coordinates) its visible children
                 *        don't cover with @p rgb: a container's gaps, without drawing under them.
                 */
                void fillOutsideChildren(Painter &painter, const Rect &area, uint32_t rgb) const;

        private:
                // A font of its own (few widgets have one: kept apart, in PSRAM).
                struct OwnFont {
                                FontName name;
                                Font     font;
                                char     text[FontName::MaxText + 1] = {}; // the name, formatted
                };

                void add(Widget *child);
                void remove(Widget *child);
                void restyleTree();
                // @p area (its coordinates) in the window, cut by its parents' clips and the window;
                // empty if a parent is hidden (or it is, unless @p evenHidden).
                Rect shownInWindow(const Rect &area, bool evenHidden) const;

                OwnFont   *_ownFont = nullptr;
                Widget    *_parent = nullptr;
                Widget    *_first = nullptr;
                Widget    *_last = nullptr;
                Widget    *_next = nullptr;
                GuiWindow *_window = nullptr; // the root's; the others ask their parent
                Rect       _rect;
                GuiLength  _maxWidth = GuiLength::pixels(UINT16_MAX);
                uint8_t    _stretch = 0;
                bool       _visible = true;
                bool       _enabled = true;
                bool       _owned = false;
                bool       _focusable = false;
                bool       _touchTarget = false;
                bool       _acceptsDrops = false;
                DropHook   _dropHook = nullptr;
                void      *_dropHookArg = nullptr;
                InputHook  _inputHook = nullptr;
                void      *_inputHookArg = nullptr;
};

/**
 * @brief Text in one line, in the face's colors. With a buddy, a `&` in it
 *        marks a key that gives the buddy the focus (`Mnemonic`), as Qt's.
 *
 * @par Thread Safety
 * As `Widget`.
 */
class Label : public Widget {
        public:
                /** @brief Where the text goes. */
                enum class Align : uint8_t {
                        Left,
                        Center,
                        Right
                };

                static constexpr size_t MaxText = 63;

                Label(Widget *parent, StringView text = StringView());

                /** @brief Sets the text (cut at `MaxText` bytes on a character) and redraws it. */
                void setText(StringView text);

                /** @brief Returns the text. */
                StringView text() const { return StringView(_text); }

                /** @brief Sets where the text goes. */
                void setAlign(Align align);

                /** @brief Returns where the text goes. */
                Align align() const { return _align; }

                /** @brief Draws a bevel around it (a status field: `Bevel::Style::Status`); none by default. */
                void setFrame(Bevel::Style style);

                /** @brief Draws no bevel around it again. */
                void clearFrame();

                /** @brief Returns true if a bevel is drawn around it, and which (@p style). */
                bool frame(Bevel::Style &style) const {
                        style = _frame;
                        return _framed;
                }

                /** @brief Sets the widget its mnemonic focuses (null: none, and `&` is shown as it is). */
                void setBuddy(Widget *buddy);

                /** @brief Makes it at least @p width wide in a layout (labels before a column of fields). */
                void setMinimumWidth(GuiLength width) { _minWidth = width; }

                /** @brief Draws its text on the highlight's color, or not (a setting a search found). */
                void setHighlighted(bool highlighted);

                /** @brief Told of a left click: @p clicks 1, or 2 for a double click. */
                using Clicked = void (*)(void *arg, Label &label, uint8_t clicks);

                /**
                 * @brief Has @p fn told of clicks on it (a channel's topic: a double click opens its
                 *        settings). None by default: a label is text.
                 */
                void setClicked(Clicked fn, void *arg) {
                        _clicked = fn;
                        _clickedArg = arg;
                        setTouchTarget(fn != nullptr); // it takes presses
                        return;
                }

                GuiSize  sizeHint() const override;
                void     paint(Painter &painter) override;
                uint32_t mnemonic() const override;
                void     mnemonicActivated() override;
                void     mousePressed(const WindowManager::MouseEvent &event) override;

        private:
                Mnemonic::Stripped shown(char (&out)[MaxText + 1]) const; // the text as drawn

                char         _text[MaxText + 1] = {};
                Widget      *_buddy = nullptr;
                Clicked      _clicked = nullptr;
                void        *_clickedArg = nullptr;
                GuiLength    _minWidth;
                Align        _align = Align::Left;
                Bevel::Style _frame = Bevel::Style::Raised;
                bool         _framed = false;
                bool         _highlighted = false;
};

/**
 * @brief A button: text (an icon later), clicked by the left button released
 *        over it; optionally checkable, and told of a right click.
 *
 * A raised button stands out of the face (`Bevel::Style::Raised`) and sinks
 * while pressed with the pointer on it, or while checked (its face lighter,
 * as the classic taskbars showed the active window). A flat
 * one (a toolbar's) shows a thin edge only under the pointer.
 *
 * A `&` in its text marks its key (`Mnemonic`, `devplan/gui.md` §4r): "&OK"
 * shows "OK", the O underlined, and Alt+O clicks it; `&&` is a `&`. It takes
 * the focus (Tab stops on it), shows it with a rectangle while its window is
 * active, and Space or Enter clicks it then; the Menu key and Shift+F10 are a
 * right press. Its window's default button (`GuiWindow::setDefaultButton()`)
 * has a dark outline.
 *
 * @par Thread Safety
 * As `Widget`.
 */
class Button : public Widget {
        public:
                /** @brief Told of a click (on the loop's thread). */
                using Clicked = void (*)(void *arg, Button &button);

                /**
                 * @brief Told of a press (any button, or 0: Space or Enter, without a
                 *        `Clicked`) where it is (screen coordinates).
                 */
                using Pressed = void (*)(void *arg, Button &button, uint8_t which, uint16_t screenX, uint16_t screenY);

                static constexpr size_t MaxText = 63;

                Button(Widget *parent, StringView text = StringView());

                /** @brief Sets the text (`&` marking its key; cut at `MaxText` bytes on a character) and redraws it. */
                void setText(StringView text);

                /** @brief Returns the text shown (its `&` marks taken out). */
                StringView text() const { return StringView(_text); }

                /**
                 * @brief Clicks it as the left button would (told to `Clicked`; without
                 *        one, a `Pressed` with button 0).
                 */
                void click();

                /**
                 * @brief Shows @p icon before the text (null: none), kept by the
                 *        caller; 16 × 16 (a bigger one isn't drawn).
                 */
                void setIcon(const Icon *icon);

                /** @brief How it stands. */
                enum class Look : uint8_t {
                        Raised,
                        Flat,
                };

                /** @brief Sets how it stands (raised by default). */
                /**
                 * @brief Shows its text beside its icon, or the icon alone (its text then its
                 *        tooltip): a toolbar's buttons where they don't fit. Shown by default.
                 */
                void setTextShown(bool shown);

                /** @brief Returns true unless its text is hidden (`setTextShown()`). */
                bool isTextShown() const { return !_textHidden; }

                void setLook(Look look);

                /** @brief Centres its text (a dialog's button; without an icon), else from its left. */
                void setCentered(bool centered);

                /** @brief Returns true if its text is centred. */
                bool isCentered() const { return _centered; }

                /** @brief Draws it checked (pressed in) or not. */
                void setChecked(bool checked);

                /** @brief Returns true if drawn checked. */
                bool isChecked() const { return _checked; }

                /** @brief Has @p fn told of clicks. */
                void setClicked(Clicked fn, void *arg) {
                        _clicked = fn;
                        _clickedArg = arg;
                        return;
                }

                /** @brief Has @p fn told of presses at once (a menu opens on the press). */
                void setPressed(Pressed fn, void *arg) {
                        _pressed = fn;
                        _pressedArg = arg;
                        return;
                }

                /** @brief Returns a value of the owner's. */
                uintptr_t data() const { return _data; }

                /** @brief Sets a value of the owner's (a window's number). */
                void setData(uintptr_t data) { _data = data; }

                GuiSize sizeHint() const override;
                void    paint(Painter &painter) override;
                void    mousePressed(const WindowManager::MouseEvent &event) override;
                void    mouseReleased(const WindowManager::MouseEvent &event) override;
                void    mouseMoved(const WindowManager::MouseEvent &event) override;
                void     mouseLeft() override;
                bool     keyPressed(const KeyEvent &event) override;
                StringView toolTip() const override;
                uint32_t mnemonic() const override { return _key; }
                void     mnemonicActivated() override;

        private:
                bool inside(int x, int y) const;
                void press(uint8_t which); // told to `Pressed` at its bottom-left corner

                char        _text[MaxText + 1] = {};
                size_t      _underline = Mnemonic::None;
                uint32_t    _key = 0;
                const Icon *_icon = nullptr;
                Clicked     _clicked = nullptr;
                void       *_clickedArg = nullptr;
                Pressed     _pressed = nullptr;
                void       *_pressedArg = nullptr;
                uintptr_t   _data = 0;
                Look        _look = Look::Raised;
                bool        _checked = false;
                bool        _textHidden = false; // setTextShown(false)
                bool        _centered = false;
                bool        _down = false; // the left button pressed over it
                bool        _over = false; // the pointer on it
};

/**
 * @brief A check box: a sunken white box, ticked or not, and text after it
 *        (`devplan/filebrowser.md` §4j).
 *
 * A `&` in its text marks its key, as a button's. A click, Space or its key
 * (Alt and the letter) toggles it, told to `Toggled`. It takes the focus,
 * shown by a ring around its text while its window is active.
 *
 * @par Thread Safety
 * As `Widget`.
 */
class CheckBox : public Widget {
        public:
                /** @brief Told it was toggled by the user (on the loop's thread). */
                using Toggled = void (*)(void *arg, CheckBox &box);

                static constexpr size_t   MaxText = 63;
                static constexpr UiScale::PxText BoxSide{13}; ///< The box, its bevel included.

                CheckBox(Widget *parent, StringView text = StringView());

                /** @brief Sets the text (`&` marking its key; cut at `MaxText` bytes on a character). */
                void setText(StringView text);

                /** @brief Returns the text shown (its `&` marks taken out). */
                StringView text() const { return StringView(_text); }

                /** @brief Ticks it or not (not told to `Toggled`). */
                void setChecked(bool checked);

                /** @brief Returns true if ticked. */
                bool isChecked() const { return _checked; }

                /** @brief Draws its text on the highlight's color, or not (a setting a search found). */
                void setHighlighted(bool highlighted);

                /** @brief Has @p fn told when the user toggles it. */
                void setToggled(Toggled fn, void *arg) {
                        _toggled = fn;
                        _toggledArg = arg;
                        return;
                }

                GuiSize  sizeHint() const override;
                void     paint(Painter &painter) override;
                void     mousePressed(const WindowManager::MouseEvent &event) override;
                void     mouseReleased(const WindowManager::MouseEvent &event) override;
                bool     keyPressed(const KeyEvent &event) override;
                uint32_t mnemonic() const override { return _key; }
                void     mnemonicActivated() override;

        private:
                void toggle();

                char     _text[MaxText + 1] = {};
                size_t   _underline = Mnemonic::None;
                uint32_t _key = 0;
                Toggled  _toggled = nullptr;
                void    *_toggledArg = nullptr;
                bool     _checked = false;
                bool     _down = false; // the left button pressed on it
                bool     _highlighted = false;
};

/**
 * @brief Lays its children out in a row or a column (`LineLayout`): each its
 *        hint (in a column, its `heightForWidth()` at the column's width),
 *        stretching ones sharing the rest; the gaps in the face's color.
 *
 * @par Thread Safety
 * As `Widget`.
 */
class BoxLayout : public Widget {
        public:
                enum class Direction : uint8_t {
                        Horizontal,
                        Vertical
                };

                static constexpr size_t MaxItems = 32;

                BoxLayout(Widget *parent, Direction direction);

                /** @brief Lays its children out in @p direction from now on. */
                void setDirection(Direction direction);

                /** @brief Returns the direction it lays its children out in. */
                Direction direction() const { return _direction; }

                /** @brief Sets the gap between children (a multiple of 4 across). */
                void setSpacing(GuiLength spacing);

                /**
                 * @brief Sets the room kept inside its edges (left and right
                 *        multiples of 4 in a row), where a frame is drawn.
                 */
                void setMargins(GuiLength left, GuiLength top, GuiLength right, GuiLength bottom);

                /** @brief Draws a bevel around it, in its margins (a panel: `Bevel::Style::Window`). */
                void setFrame(Bevel::Style style);

                /** @brief Lays the children out again (after adding or hiding some). */
                void relayout();

                GuiSize sizeHint() const override;
                void    paint(Painter &painter) override;

        protected:
                void resized() override;

        private:
                Direction    _direction;
                GuiLength    _spacing;
                GuiLength    _margins[4] = {};       // left, top, right, bottom
                uint16_t     margin(size_t i) const; // in device pixels (left and right on the columns)
                uint16_t     spacingPixels() const;  // the same, across or down
                Bevel::Style _frame = Bevel::Style::Raised;
                bool         _framed = false;
};

BMDS_NAMESPACE_END
