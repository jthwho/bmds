/**
 * @file      scrollarea.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * Scroll bars and scroll areas (devplan/filebrowser.md §4e).
 */

#include <bmds/bevel.h>
#include <bmds/guiwindow.h>
#include <bmds/list.h>
#include <bmds/scrollarea.h>

BMDS_NAMESPACE_BEGIN

namespace {

        using Role = WindowPalette::Role;

        constexpr uint32_t RepeatDelayMs = 400;
        constexpr uint32_t RepeatMs = 50;
        constexpr int      WheelLines = 3;

        // Touch mode's indicators (devplan/tablet-shell.md §4.6 item 2): logical pixels.
        constexpr UiScale::Px IndicatorBreadth{4}; // the thumb's
        constexpr UiScale::Px IndicatorInset{2};   // from the viewport's edge
        constexpr UiScale::Px IndicatorLeast{24};  // the shortest thumb
        constexpr UiScale::Px IndicatorReach{28};  // a finger's drag this near the edge may take the thumb
        constexpr UiScale::Px IndicatorSlop{12};   // or this far past its ends

} // namespace

// ---- ScrollBar

ScrollBar::ScrollBar(Widget *parent, Orientation orientation) : Widget(parent), _orientation(orientation) {
        setTouchTarget(true);
}

ScrollBar::~ScrollBar() {
        stopRepeat();
}

GuiSize ScrollBar::sizeHint() const {
        return _orientation == Orientation::Vertical ? GuiSize{Breadth, 0} : GuiSize{0, Breadth};
}

uint16_t ScrollBar::length() const {
        return _orientation == Orientation::Vertical ? rect().height : rect().width;
}

int ScrollBar::along(int x, int y) const {
        return _orientation == Orientation::Vertical ? y - rect().y : x - rect().x;
}

Rect ScrollBar::partRect(uint16_t start, uint16_t size) const {
        const Rect &r = rect();
        return _orientation == Orientation::Vertical ? Rect{r.x, uint16_t(r.y + start), r.width, size}
                                                     : Rect{uint16_t(r.x + start), r.y, size, r.height};
}

void ScrollBar::setRange(uint32_t total, uint32_t page) {
        const ScrollModel::Geometry before = parts();
        const bool                  was = _model.isScrollable();
        _model.setRange(total, page);
        const ScrollModel::Geometry after = parts();
        if (was != _model.isScrollable() || before.thumbStart != after.thumbStart ||
            before.thumbLength != after.thumbLength)
                update();
        return;
}

void ScrollBar::setValue(int64_t value) {
        const uint16_t start = parts().thumbStart;
        if (_model.setValue(value) && parts().thumbStart != start) update();
        return;
}

void ScrollBar::paint(Painter &painter) {
        const WindowPalette        &p = painter.palette();
        const ScrollModel::Geometry g = parts();
        const bool                  vertical = _orientation == Orientation::Vertical;
        const bool                  live = isEnabled() && _model.isScrollable();
        const uint32_t              face = p.color(Role::Face);
        // The track, the pressed page darker, then the thumb.
        const Rect track = partRect(g.trackStart, g.trackLength);
        (void)painter.fill(track, p.color(Role::FaceLight));
        if ((_pressed == Part::BackPage || _pressed == Part::ForwardPage) && g.thumbLength != 0 &&
            ScrollModel::partAt(g, length(), _at) == _pressed) {
                const Rect page =
                        _pressed == Part::BackPage
                                ? partRect(g.trackStart, uint16_t(g.thumbStart - g.trackStart))
                                : partRect(uint16_t(g.thumbStart + g.thumbLength),
                                           uint16_t(g.trackStart + g.trackLength - g.thumbStart - g.thumbLength));
                (void)painter.fill(page, p.color(Role::FaceDark));
        }
        if (g.thumbLength != 0) {
                const Rect thumb = partRect(g.thumbStart, g.thumbLength);
                drawBevel(painter, thumb, Bevel::Style::Raised);
                (void)painter.fill(Bevel::inside(thumb, Bevel::Style::Raised), face);
        }
        // The arrows: a raised button each, sunk while pressed with the pointer on it.
        for (int end = 0; end < 2; ++end) {
                const Part part = end == 0 ? Part::BackArrow : Part::ForwardArrow;
                const Rect r = partRect(end == 0 ? 0 : uint16_t(length() - g.arrow), g.arrow);
                if (r.isEmpty()) continue;
                const bool         in = _pressed == part && ScrollModel::partAt(g, length(), _at) == part;
                const Bevel::Style style = in ? Bevel::Style::Sunken : Bevel::Style::Raised;
                drawBevel(painter, r, style);
                (void)painter.fill(Bevel::inside(r, style), face);
                const int minRoom = UiScale::px(10); // no room for the arrow under this
                if (r.width < minRoom || r.height < minRoom) continue;
                const uint16_t        u = uint16_t(UiScale::textWhole()); // pressed, it shifts a unit
                const Rect            at = in ? Rect{uint16_t(r.x + u), uint16_t(r.y + u), r.width, r.height} : r;
                const GuiStyle::Arrow way = vertical ? (end == 0 ? GuiStyle::Arrow::Up : GuiStyle::Arrow::Down)
                                                     : (end == 0 ? GuiStyle::Arrow::Left : GuiStyle::Arrow::Right);
                GuiStyle::drawArrow(painter, at, way, p.color(live ? Role::FaceText : Role::DisabledText));
        }
        return;
}

void ScrollBar::mousePressed(const WindowManager::MouseEvent &event) {
        if (event.button != PointerEvent::Left || !_model.isScrollable()) return;
        const ScrollModel::Geometry g = parts();
        _at = along(event.x, event.y);
        _pressed = ScrollModel::partAt(g, length(), _at);
        if (_pressed == Part::Thumb) {
                _grab = _at - g.thumbStart;
                update();
                return;
        }
        if (_pressed == Part::None) return;
        act();
        update(); // drawn pressed
        // Held: again after a delay, then often.
        GuiWindow *w = window();
        if (w != nullptr) {
                auto [id, err] = w->application().startTimer(RepeatDelayMs, false, tick, this);
                _timer = err.isOk() ? id : -1;
                _repeating = false;
        }
        return;
}

void ScrollBar::mouseMoved(const WindowManager::MouseEvent &event) {
        if (_pressed == Part::None) return;
        const int at = along(event.x, event.y);
        if (_pressed == Part::Thumb) {
                const uint32_t v = _model.valueForThumb(parts(), at - _grab);
                if (v != _model.value()) {
                        (void)_model.setValue(v);
                        update();
                        if (_changed != nullptr) _changed(_changedArg, *this, v);
                }
                _at = at;
                return;
        }
        // Off the part pressed and back: drawn out and in.
        const ScrollModel::Geometry g = parts();
        const bool                  was = ScrollModel::partAt(g, length(), _at) == _pressed;
        _at = at;
        if (was != (ScrollModel::partAt(g, length(), _at) == _pressed)) update();
        return;
}

void ScrollBar::mouseReleased(const WindowManager::MouseEvent &event) {
        if (event.button != PointerEvent::Left || _pressed == Part::None) return;
        _pressed = Part::None;
        stopRepeat();
        update();
        return;
}

// The pressed part once, if the pointer is still on it (the track's stops when the thumb
// reaches the pointer).
void ScrollBar::act() {
        if (ScrollModel::partAt(parts(), length(), _at) != _pressed) return;
        if (_model.act(_pressed)) {
                update();
                if (_changed != nullptr) _changed(_changedArg, *this, _model.value());
        }
        return;
}

void ScrollBar::stopRepeat() {
        GuiWindow *w = _timer >= 0 ? window() : nullptr;
        if (w != nullptr) w->application().stopTimer(_timer);
        _timer = -1;
        _repeating = false;
        return;
}

void ScrollBar::tick(void *arg) {
        auto *self = static_cast<ScrollBar *>(arg);
        if (self->_pressed == Part::None || self->_pressed == Part::Thumb) return;
        self->act();
        if (!self->_repeating) {
                // The delay's one-shot is done (its number free): now the repeat.
                self->_timer = -1;
                GuiWindow *w = self->window();
                if (w == nullptr) return;
                auto [id, err] = w->application().startTimer(RepeatMs, true, tick, self);
                self->_timer = err.isOk() ? id : -1;
                self->_repeating = true;
        }
        return;
}

// ---- ScrollArea

ScrollArea::ScrollArea(Widget *parent) : Widget(parent) {
        _vertical = Widget::create<ScrollBar>(this, ScrollBar::Orientation::Vertical);
        _horizontal = Widget::create<ScrollBar>(this, ScrollBar::Orientation::Horizontal);
        for (ScrollBar *bar : {_vertical, _horizontal}) {
                if (bar == nullptr) continue;
                bar->setVisible(false);
                bar->setChanged(barChanged, this);
        }
        setLineSteps(uint16_t(UiScale::pxColumn(16)), uint16_t(UiScale::px(16)));
}

ScrollArea::~ScrollArea() {
        if (_indicatorApp != nullptr && _indicatorTimer >= 0) _indicatorApp->stopTimer(_indicatorTimer);
}

void ScrollArea::setLineSteps(uint16_t x, uint16_t y) {
        _lineX = static_cast<uint16_t>(x < 4 ? 4 : (x + 3u) & ~3u);
        _lineY = y > 0 ? y : 1;
        if (_horizontal != nullptr) _horizontal->setLineStep(_lineX);
        if (_vertical != nullptr) _vertical->setLineStep(_lineY);
        return;
}

void ScrollArea::setContentSize(uint32_t width, uint32_t height) {
        if (width == _contentWidth && height == _contentHeight) return;
        _contentWidth = width;
        _contentHeight = height;
        layoutBars();
        return;
}

Rect ScrollArea::viewport() const {
        Rect           r = rect();
        const uint16_t top = _topMargin < r.height ? _topMargin : r.height;
        r.y = static_cast<uint16_t>(r.y + top);
        r.height = static_cast<uint16_t>(r.height - top);
        if (_vertical != nullptr && _vertical->isVisible() && r.width >= ScrollBar::Breadth)
                r.width = static_cast<uint16_t>(r.width - ScrollBar::Breadth);
        if (_horizontal != nullptr && _horizontal->isVisible() && r.height >= ScrollBar::Breadth)
                r.height = static_cast<uint16_t>(r.height - ScrollBar::Breadth);
        return r;
}

void ScrollArea::resized() {
        layoutBars();
        return;
}

Point ScrollArea::childOffset(const Widget &child) const {
        if (isBar(&child)) return Point{};
        const Rect v = viewport();
        return Point{int32_t(v.x) - int32_t(_scrollX), int32_t(v.y) - int32_t(_scrollY)};
}

bool ScrollArea::childClip(const Widget &child, Rect &clip) const {
        if (isBar(&child)) return false;
        clip = viewport();
        return true;
}

void ScrollArea::setTopMargin(uint16_t height) {
        if (height == _topMargin) return;
        _topMargin = height;
        layoutBars();
        return;
}

// The bars shown as the content needs (one's room may need the other), placed, and the offset
// kept in range.
void ScrollArea::layoutBars() {
        const Rect     r = rect();
        const uint16_t b = ScrollBar::Breadth;
        const uint32_t high = r.height > _topMargin ? uint32_t(r.height - _topMargin) : 0; // the content's room
        bool           needV = _contentHeight > high;
        bool           needH = _contentWidth > uint32_t(r.width) - (needV ? b : 0);
        if (needH && !needV) needV = _contentHeight + b > high;
        if (_vertical == nullptr) needV = false;
        if (_horizontal == nullptr) needH = false;
        if (needV && (r.width < b || r.height < (needH ? b : 0))) needV = false;
        if (needH && r.height < b) needH = false;
        // Touch mode: no bars, indicators over the content instead (it has all the room).
        if (hasIndicators()) needV = needH = false;
        if (_vertical != nullptr) _vertical->setVisible(needV);
        if (_horizontal != nullptr) _horizontal->setVisible(needH);
        const Rect v = viewport();
        if (needV) {
                _vertical->setGeometry(Rect{uint16_t(r.right() - b), r.y, b, uint16_t(v.height + (v.y - r.y))});
                _vertical->setRange(_contentHeight, v.height);
        }
        if (needH) {
                _horizontal->setGeometry(Rect{r.x, uint16_t(r.bottom() - b), v.width, b});
                _horizontal->setRange(_contentWidth, v.width);
        }
        scrollTo(_scrollX, _scrollY);
        update();
        return;
}

void ScrollArea::scrollTo(int64_t x, int64_t y) {
        const Rect     v = viewport();
        const uint32_t mostX = _contentWidth > v.width ? (_contentWidth - v.width + 3u) & ~3u : 0;
        const uint32_t mostY = _contentHeight > v.height ? _contentHeight - v.height : 0;
        x = x < 0 ? 0 : x > mostX ? mostX : x;
        y = y < 0 ? 0 : y > mostY ? mostY : y;
        const auto nx = static_cast<uint32_t>(x) & ~3u;
        const auto ny = static_cast<uint32_t>(y);
        if (_vertical != nullptr) _vertical->setValue(ny);
        if (_horizontal != nullptr) _horizontal->setValue(nx);
        if (nx == _scrollX && ny == _scrollY) return;
        // Down only: the viewport's pixels moved at the next round, only what that uncovers
        // drawn (devplan/tablet-shell.md §4.6 item 3); across, or with no room for it, all of it.
        const int64_t dy = int64_t(_scrollY) - int64_t(ny);
        const bool    across = nx != _scrollX;
        _scrollX = nx;
        _scrollY = ny;
        GuiWindow *w = window();
        if (w != nullptr && (across || !isVisible() || !scrollsPixels() || !w->scheduleScroll(*this, int32_t(dy))))
                update(v);
        if (hasIndicators()) showIndicators();
        scrolled();
        return;
}

void ScrollArea::ensureVisible(uint32_t x, uint32_t y, uint32_t width, uint32_t height) {
        const Rect v = viewport();
        int64_t    nx = _scrollX, ny = _scrollY;
        if (int64_t(x) + width > nx + v.width) nx = int64_t(x) + width - v.width;
        if (x < nx) nx = x;
        if (int64_t(y) + height > ny + v.height) ny = int64_t(y) + height - v.height;
        if (y < ny) ny = y;
        if (nx > _scrollX) nx = (nx + 3) & ~int64_t(3); // to a column, still showing it
        scrollTo(nx, ny);
        return;
}

void ScrollArea::follow() {
        scrollTo(_horizontal != nullptr && _horizontal->isVisible() ? _horizontal->value() : _scrollX,
                 _vertical != nullptr && _vertical->isVisible() ? _vertical->value() : _scrollY);
        return;
}

void ScrollArea::barChanged(void *arg, ScrollBar &, uint32_t) {
        static_cast<ScrollArea *>(arg)->follow();
        return;
}

// devplan/tablet.md §2: a finger drags the content (it has more than shows).
bool ScrollArea::canTouchScroll() const {
        const Rect v = viewport();
        return _contentHeight > v.height || _contentWidth > v.width;
}

bool ScrollArea::touchScroll(int dx, int dy) {
        const uint32_t x = _scrollX, y = _scrollY;
        scrollTo(int64_t(_scrollX) - dx, int64_t(_scrollY) - dy);
        return _scrollX != x || _scrollY != y;
}

bool ScrollArea::wheelTurned(int notches) {
        // Up is positive: the content moves down, so the offset goes back.
        if (_vertical != nullptr && _vertical->isVisible()) {
                scrollTo(_scrollX, int64_t(_scrollY) - int64_t(notches) * WheelLines * _lineY);
                return true;
        }
        if (_horizontal != nullptr && _horizontal->isVisible()) {
                scrollTo(int64_t(_scrollX) - int64_t(notches) * WheelLines * _lineX, _scrollY);
                return true;
        }
        return false;
}

void ScrollArea::paint(Painter &painter) {
        const Rect v = viewport();
        // The corner between two bars.
        if (_vertical != nullptr && _vertical->isVisible() && _horizontal != nullptr && _horizontal->isVisible())
                (void)painter.fill(
                        Rect{uint16_t(v.right()), uint16_t(v.bottom()), ScrollBar::Breadth, ScrollBar::Breadth},
                        painter.palette().color(Role::Face));
        // The content through a painter of its own, clipped to the viewport.
        drawClipped(painter, v, [this, &v](Painter &clipped) { paintContent(clipped, v); });
        return;
}

// ---- Touch mode's indicators

// The vertical indicator's strip at the viewport's right edge: redrawn at each scroll (as damage it
// isn't moved with the rest, which would leave thumbs behind) and when it hides.
Rect ScrollArea::indicatorColumn() const {
        const Rect     v = viewport();
        const uint16_t w = uint16_t(UiScale::px(IndicatorBreadth.logical) + UiScale::px(IndicatorInset.logical));
        if (_contentHeight <= v.height || v.width <= w) return Rect{};
        return Rect{uint16_t(v.right() - w), v.y, w, v.height};
}

Rect ScrollArea::indicatorThumb() const {
        const Rect column = indicatorColumn();
        if (column.isEmpty()) return Rect{};
        const uint32_t page = column.height, total = _contentHeight;
        const uint32_t least = uint32_t(UiScale::px(IndicatorLeast.logical));
        uint32_t       length = uint32_t(uint64_t(page) * page / total);
        if (length < least) length = least < page ? least : page;
        const uint32_t room = page - length, most = total - page;
        const uint32_t at = most > 0 ? uint32_t(uint64_t(room) * (_scrollY < most ? _scrollY : most) / most) : 0;
        return Rect{column.x, uint16_t(column.y + at), uint16_t(UiScale::px(IndicatorBreadth.logical)),
                    uint16_t(length)};
}

Rect ScrollArea::indicatorRow() const {
        const Rect     v = viewport();
        const uint16_t h = uint16_t(UiScale::px(IndicatorBreadth.logical) + UiScale::px(IndicatorInset.logical));
        if (_contentWidth <= v.width || v.height <= h) return Rect{};
        return Rect{v.x, uint16_t(v.bottom() - h), v.width, h};
}

Rect ScrollArea::indicatorThumbAcross() const {
        const Rect row = indicatorRow();
        if (row.isEmpty()) return Rect{};
        const uint32_t page = row.width, total = _contentWidth;
        const uint32_t least = uint32_t(UiScale::px(IndicatorLeast.logical));
        uint32_t       length = uint32_t(uint64_t(page) * page / total);
        if (length < least) length = least < page ? least : page;
        const uint32_t room = page - length, most = total - page;
        const uint32_t at = most > 0 ? uint32_t(uint64_t(room) * (_scrollX < most ? _scrollX : most) / most) : 0;
        return Rect{uint16_t(row.x + at), row.y, uint16_t(length), uint16_t(UiScale::px(IndicatorBreadth.logical))};
}

// Shown (their strips redrawn), hidden IndicatorMs after the last scroll.
void ScrollArea::showIndicators() {
        GuiWindow *w = window();
        if (w == nullptr) return;
        _indicators = true;
        update(indicatorColumn());
        update(indicatorRow());
        GuiApplication &app = w->application();
        if (_indicatorApp != nullptr && _indicatorTimer >= 0) _indicatorApp->stopTimer(_indicatorTimer);
        auto [id, err] = app.startTimer(IndicatorMs, false, hideIndicators, this);
        _indicatorApp = &app;
        _indicatorTimer = err.isOk() ? id : -1;
        return;
}

void ScrollArea::hideIndicators(void *arg) {
        auto *self = static_cast<ScrollArea *>(arg);
        self->_indicatorTimer = -1;
        if (self->_thumbGrab >= 0) { // held: shown until it is let go
                self->showIndicators();
                return;
        }
        self->_indicators = false;
        self->update(self->indicatorColumn());
        self->update(self->indicatorRow());
        return;
}

void ScrollArea::paintOverChildren(Painter &painter) {
        if (!_indicators || !hasIndicators()) return;
        const uint32_t color = painter.palette().color(Role::FaceDark);
        const Rect     thumbs[] = {indicatorThumb(), indicatorThumbAcross()};
        for (const Rect &t : thumbs)
                if (!t.isEmpty()) (void)painter.fill(t, color);
        return;
}

// A finger's drag starting on the shown thumb (or near it, at the edge) moves the view as a bar's
// thumb does: where on the thumb it took it stays under the finger.
bool ScrollArea::touchDragStarted(int x, int y) {
        if (!hasIndicators() || !_indicators) return false;
        const Rect t = indicatorThumb();
        if (t.isEmpty()) return false;
        const Rect v = viewport();
        const int  reach = UiScale::px(IndicatorReach.logical), slop = UiScale::px(IndicatorSlop.logical);
        if (x < int(v.right()) - reach || x >= int(v.right()) || y < int(t.y) - slop || y >= int(t.bottom()) + slop)
                return false;
        const int at = y - int(t.y);
        _thumbGrab = at < 0 ? 0 : at >= int(t.height) ? int(t.height) - 1 : at;
        showIndicators();
        return true;
}

void ScrollArea::touchDragMoved(int x, int y) {
        (void)x;
        if (_thumbGrab < 0) return;
        const Rect t = indicatorThumb(), column = indicatorColumn();
        if (t.isEmpty()) return;
        const int      room = int(column.height) - int(t.height);
        const int      top = y - _thumbGrab - int(column.y);
        const uint32_t most = _contentHeight - column.height;
        if (room <= 0) return;
        const int64_t value = int64_t(top < 0 ? 0 : top > room ? room : top) * most / room;
        scrollTo(scrollX(), value);
        return;
}

void ScrollArea::touchDragEnded() {
        _thumbGrab = -1;
        showIndicators(); // its time again from the lift
        return;
}

void ScrollArea::paintContent(Painter &painter, const Rect &viewport) {
        (void)painter.fill(viewport, painter.palette().color(Role::Face));
        return;
}

BMDS_NAMESPACE_END
