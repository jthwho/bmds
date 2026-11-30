/**
 * @file      scrollarea.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <bmds/config.h>
#include <bmds/list.h>
#include <bmds/scrollmodel.h>
#include <bmds/uiscale.h>
#include <bmds/widget.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief A scroll bar (`devplan/filebrowser.md` §4e): arrows at its ends,
 *        a track, and a thumb sized to the page (`ScrollModel`).
 *
 * A press on an arrow moves a line, on the track a page, and either repeats
 * while held (after 400 ms, every 50 ms; the track's until the thumb reaches
 * the pointer). The thumb is dragged. Changes made by the user are told to
 * `Changed`; `setValue()` isn't. Tab doesn't stop on it.
 *
 * @par Thread Safety
 * As `Widget`.
 */
class ScrollBar : public Widget {
        public:
                /** @brief Told the value the user moved it to (on the loop's thread). */
                using Changed = void (*)(void *arg, ScrollBar &bar, uint32_t value);

                /** @brief Which way it runs. */
                enum class Orientation : uint8_t {
                        Vertical,
                        Horizontal,
                };

                /** @brief Its thickness, and an arrow's length. */
                static constexpr UiScale::PxTouchColumn Breadth{16, 24}; ///< A bar's (24 for fingers).

                ScrollBar(Widget *parent, Orientation orientation);
                ~ScrollBar() override;

                /** @brief Returns which way it runs. */
                Orientation orientation() const { return _orientation; }

                /** @brief Returns what it shows. */
                const ScrollModel &model() const { return _model; }

                /** @brief Sets the range and the page that shows of it (redrawn if that changes the bar). */
                void setRange(uint32_t total, uint32_t page);

                /** @brief Sets a line's length (an arrow's step). */
                void setLineStep(uint32_t line) { _model.setLineStep(line); }

                /** @brief Returns the value. */
                uint32_t value() const { return _model.value(); }

                /** @brief Sets the value (kept in range; not told to `Changed`). */
                void setValue(int64_t value);

                /** @brief Has @p fn told of the user's changes. */
                void setChanged(Changed fn, void *arg) {
                        _changed = fn;
                        _changedArg = arg;
                        return;
                }

                GuiSize sizeHint() const override;
                void    paint(Painter &painter) override;
                void    mousePressed(const WindowManager::MouseEvent &event) override;
                void    mouseReleased(const WindowManager::MouseEvent &event) override;
                void    mouseMoved(const WindowManager::MouseEvent &event) override;

        private:
                using Part = ScrollModel::Part;

                uint16_t              length() const; // along it
                int                   along(int x, int y) const;
                ScrollModel::Geometry parts() const { return _model.geometry(length(), Breadth); }
                Rect                  partRect(uint16_t start, uint16_t size) const; // along it
                void                  act();                                         // the pressed part once, told
                void                  stopRepeat();
                static void           tick(void *arg);

                ScrollModel _model;
                Changed     _changed = nullptr;
                void       *_changedArg = nullptr;
                Orientation _orientation;
                Part        _pressed = Part::None;
                int         _at = 0;            // the pointer along it, while pressed
                int         _grab = 0;          // the thumb's press, from its start
                int         _timer = -1;        // the repeat's
                bool        _repeating = false; // past the first delay
};

/**
 * @brief A viewport on content larger than it, with scroll bars as needed
 *        (`devplan/filebrowser.md` §4e; as Qt's `QAbstractScrollArea`).
 *
 * A subclass may keep a strip at the top out of the viewport (`setTopMargin()`:
 * a header), the vertical bar beside it. The content is drawn by
 * `paintContent()` through a painter clipped to the
 * viewport, its point (cx, cy) at (`viewport().x + cx - scrollX()`,
 * `viewport().y + cy - scrollY()`) in its own coordinates: a subclass draws
 * only what shows. A subclass's children (other than the bars) are its
 * content: placed in the content's coordinates, drawn and hit only inside the
 * viewport, moved by a scroll without being moved themselves
 * (`childOffset()`, `devplan/widget-coordinates.md`). The horizontal offset
 * moves in 4-pixel steps (text starts on a 4-pixel column). The wheel scrolls
 * three lines a notch; the bars, their arrows and track as `ScrollBar`. A
 * scroll down or up moves the viewport's pixels at the window's next round
 * and redraws only what that uncovers (`GuiWindow::scheduleScroll()`); one
 * across redraws the viewport. In touch mode it has no bars: the viewport is
 * all of it, and thin indicators show over the content's edges while it
 * scrolls and `IndicatorMs` after; a finger's drag starting on one's thumb
 * moves the view as a bar's thumb does (devplan/tablet-shell.md §4.6 item 2).
 *
 * @par Thread Safety
 * As `Widget`.
 */
class ScrollArea : public Widget {
        public:
                explicit ScrollArea(Widget *parent);
                ~ScrollArea() override;

                /** @brief How long an indicator stays after a scroll, in touch mode. */
                static constexpr uint32_t IndicatorMs = 800;

                /** @brief Sets the content's size (the bars and the offset follow). */
                void setContentSize(uint32_t width, uint32_t height);

                /** @brief Returns the content's width. */
                uint32_t contentWidth() const { return _contentWidth; }

                /** @brief Returns the content's height. */
                uint32_t contentHeight() const { return _contentHeight; }

                /** @brief Sets a line's length across (rounded up to 4) and down (an arrow's or a wheel notch's third). */
                void setLineSteps(uint16_t x, uint16_t y);

                /** @brief Returns the rows kept above the content (a header's). */
                uint16_t topMargin() const { return _topMargin; }

                /** @brief Returns how far the content is scrolled left. */
                uint32_t scrollX() const { return _scrollX; }

                /** @brief Returns how far the content is scrolled up. */
                uint32_t scrollY() const { return _scrollY; }

                /** @brief Scrolls to (@p x, @p y), kept in range (x in 4-pixel steps). */
                void scrollTo(int64_t x, int64_t y);

                /** @brief Scrolls as little as shows content rectangle (@p x, @p y, @p width, @p height). */
                void ensureVisible(uint32_t x, uint32_t y, uint32_t width, uint32_t height);

                /** @brief Returns the viewport (its own coordinates): it less the bars. */
                Rect viewport() const;

                /** @brief Returns the x (its own coordinates) of content x @p contentX. */
                int viewX(uint32_t contentX) const { return int(viewport().x) + int(contentX) - int(_scrollX); }

                /** @brief Returns the y (its own coordinates) of content y @p contentY. */
                int viewY(uint32_t contentY) const { return int(viewport().y) + int(contentY) - int(_scrollY); }

                /** @brief Its content's children start at the viewport's corner less the scroll; its bars at 0, 0. */
                Point childOffset(const Widget &child) const override;

                /** @brief Its content's children are kept in the viewport. */
                bool childClip(const Widget &child, Rect &clip) const override;

                bool wheelTurned(int notches) override;
                bool canTouchScroll() const override;
                bool touchScroll(int dx, int dy) override;
                void paint(Painter &painter) override;
                void paintOverChildren(Painter &painter) override;
                bool touchDragStarted(int x, int y) override;
                void touchDragMoved(int x, int y) override;
                void touchDragEnded() override;

                /** @brief Returns true if its bars are indicators over the content (touch mode). */
                static bool hasIndicators() { return UiScale::touch(); }

        protected:
                /**
                 * @brief Returns true if a scroll may move the viewport's pixels and draw only what
                 *        that uncovers (the default): false where what is drawn under the content
                 *        doesn't scroll with it (a wallpaper behind icons), which a move would tear.
                 */
                virtual bool scrollsPixels() const { return true; }

                /** @brief Draws the content (the viewport's damage) through @p painter, clipped to @p viewport. */
                virtual void paintContent(Painter &painter, const Rect &viewport);

                /** @brief The offset changed (the viewport's redraw is asked already). */
                virtual void scrolled() {}

                /** @brief Keeps @p height pixels at the top out of the viewport (a header's), beside the bar. */
                void setTopMargin(uint16_t height);

                /** @brief `GuiStyle::drawClipped()`: @p draw with a painter clipped to @p limit. */
                template <typename Draw> static void drawClipped(Painter &painter, const Rect &limit, Draw draw) {
                        GuiStyle::drawClipped(painter, limit, draw);
                        return;
                }

                /** @brief Returns true if @p widget is one of its scroll bars (the rest are a subclass's). */
                bool isBar(const Widget *widget) const { return widget == _vertical || widget == _horizontal; }

                void resized() override;

        private:
                void        layoutBars();
                void        follow(); // the offset from the bars
                static void barChanged(void *arg, ScrollBar &bar, uint32_t value);
                Rect        indicatorColumn() const; // the vertical indicator's strip, redrawn not moved
                Rect        indicatorThumb() const;  // the vertical indicator's thumb (empty: none)
                Rect        indicatorRow() const;    // the horizontal one's strip
                Rect        indicatorThumbAcross() const;
                void        showIndicators();
                static void hideIndicators(void *arg);

                ScrollBar *_vertical = nullptr;
                ScrollBar *_horizontal = nullptr;
                uint32_t   _contentWidth = 0;
                uint32_t   _contentHeight = 0;
                uint32_t   _scrollX = 0;
                uint32_t   _scrollY = 0;
                uint16_t   _lineX = 16;
                uint16_t   _lineY = 16;
                uint16_t   _topMargin = 0;
                // Touch mode's indicators (devplan/tablet-shell.md §4.6 item 2).
                GuiApplication *_indicatorApp = nullptr; // its timer's
                int             _indicatorTimer = -1;
                bool            _indicators = false; // shown
                int             _thumbGrab = -1;     // a finger's drag of the thumb: where on it
};

BMDS_NAMESPACE_END
