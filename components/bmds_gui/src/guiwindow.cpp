/**
 * @file      guiwindow.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * A toolkit window on the window manager (devplan/gui.md §4b).
 */

#include <atomic>
#include <cmath>
#include <cstring>
#include <bmds/guiapplication.h>
#include <bmds/guiwindow.h>
#include <bmds/furniturelayout.h>
#include <bmds/scrollarea.h>
#include <bmds/uiscale.h>
#include <bmds/system.h>
#include <bmds/menubar.h>

BMDS_NAMESPACE_BEGIN

namespace {

        using Role = WindowPalette::Role;
        using Type = GuiApplication::Event::Type;

        // The window handling a press: the focus it gives isn't revealed (one at a time is enough;
        // another application's press at once only scrolls as any focus would).
        constinit std::atomic<const GuiWindow *> pressing{nullptr};

} // namespace

GuiWindow::GuiWindow(GuiApplication &app, const Config &config) : Widget(nullptr), _app(app), _config(config) {
        setWindow(this);
        if (config.title != nullptr) {
                std::strncpy(_title, config.title, WindowManager::MaxTitle);
                _title[WindowManager::MaxTitle] = '\0';
        }
        if (config.kind != nullptr) {
                std::strncpy(_kind, config.kind, WindowManager::MaxKind);
                _kind[WindowManager::MaxKind] = '\0';
        }
        _config.title = _title;
        _config.kind = config.kind != nullptr ? _kind : nullptr;
        auto [slot, err] = app.addWindow(*this);
        _slot = err.isOk() ? slot : GuiApplication::MaxWindows; // no events without one
        _generation = app.generation(_slot);
}

GuiWindow::~GuiWindow() {
        close();
        _app.removeWindow(*this);
        _grab = _hover = _focus = _central = nullptr;
        _default = nullptr;
}

Error GuiWindow::show() {
        return show(_config.rect);
}

Error GuiWindow::show(const Rect &rect) {
        if (isShown()) return Error();
        if (_slot >= GuiApplication::MaxWindows) return Error::Full;
        WindowManager::WindowConfig c;
        c.rect = rect;
        c.title = _title;
        c.redraw = redraw;
        c.closedAt = closedEntry;
        c.key = keyEntry;
        c.pad = padEntry;
        c.resized = resizedEntry;
        c.wheel = wheelEntry;
        c.scroll = scrollEntry;
        c.screenChanged = screenEntry;
        c.touch = touchEntry;
        c.mouse = mouseEntry;
        c.drop = dropEntry;
        c.arg = this;
        c.decorations = _config.decorations;
        c.level = _config.level;
        c.session = _app.session();
        c.reserve = _config.reserve;
        c.focusable = _config.focusable;
        c.kind = _config.kind;
        c.pointer = _config.pointer;
        _pointer = _config.pointer;
        c.client = _app.client();
        c.reference = _config.reference ? referenceEntry : nullptr;
        c.activated = activatedEntry;
        c.closeRequested = closeRequestedEntry;
        c.focusOnPress = _config.focusOnPress;
        WindowManager &wm = _app.windowManager();
        // Its events from now on; anything queued for an earlier opening dropped.
        _app.removeWindow(*this);
        auto [slot, serr] = _app.addWindow(*this);
        if (serr.isError()) return serr;
        _slot = slot;
        _generation = _app.generation(slot);
        auto [id, err] = wm.open(c);
        if (err.isError()) return err;
        _id.store(id, std::memory_order_release);
        if (_icon != nullptr) (void)wm.setIcon(id, _icon);
        if (_largeIcon != nullptr) (void)wm.setLargeIcon(id, _largeIcon);
        if (_minWidth != 0 || _minHeight != 0) (void)wm.setMinimumSize(id, _minWidth, _minHeight);
        if (_forcedPointer != WindowManager::Pointer::Arrow) {
                _pointer = _forcedPointer;
                (void)wm.setPointer(id, _forcedPointer);
        }
        auto [client, cerr] = wm.clientRect(id);
        _screen = cerr.isOk() ? client : Rect();
        _dirty.clear();
        setGeometry(Rect{0, 0, _screen.width, _screen.height});
        return Error();
}

Error GuiWindow::show(const Placement &placement) {
        // On the work area (a setting saved on a larger screen, or with a panel elsewhere).
        const Rect work = _app.windowManager().workArea();
        Rect       r = placement.normal;
        if (r.width == 0 || r.height == 0) r = _config.rect;
        if (work.width != 0 && work.height != 0) {
                if (r.width > work.width) r.width = work.width;
                if (r.height > work.height) r.height = work.height;
                if (r.x < work.x) r.x = work.x;
                if (r.y < work.y) r.y = work.y;
                if (r.x + r.width > work.x + work.width) r.x = uint16_t(work.x + work.width - r.width);
                if (r.y + r.height > work.y + work.height) r.y = uint16_t(work.y + work.height - r.height);
        }
        const Error err = show(r);
        if (err.isError() || !placement.maximized) return err;
        (void)_app.windowManager().maximize(id());
        return Error::Ok;
}

GuiWindow::Placement GuiWindow::placement() const {
        const uint8_t id = this->id();
        if (id != 0) {
                auto [placed, err] = _app.windowManager().placement(id);
                if (err.isOk()) return placed;
        }
        return _lastPlacement;
}

void GuiWindow::close() {
        const uint8_t id = _id.exchange(0, std::memory_order_acq_rel);
        if (id != 0) {
                auto [placed, err] = _app.windowManager().placement(id);
                if (err.isOk()) _lastPlacement = placed;
                (void)_app.windowManager().close(id);
        }
        _screen = Rect();
        stopFlick();
        _grab = _hover = nullptr;
        _active = false;
        _dirty.clear();
        return;
}

Error GuiWindow::move(uint16_t x, uint16_t y) {
        const uint8_t id = this->id();
        if (id == 0) return Error::InvalidState;
        WindowManager &wm = _app.windowManager();
        const Error    err = wm.move(id, x, y);
        if (err.isError()) return err;
        auto [client, cerr] = wm.clientRect(id);
        if (cerr.isOk()) _screen = client;
        return Error::Ok;
}

void GuiWindow::setFocusWidget(Widget *widget) {
        if (widget == _focus) return;
        Widget *old = _focus;
        if (old != nullptr) old->update();
        _focus = widget;
        if (widget != nullptr) widget->update();
        // The old one commits (which may move the focus again, or destroy the new one: then
        // it is told nothing more).
        if (old != nullptr) old->focusOut();
        if (widget == nullptr || _focus != widget) return;
        widget->focusIn();
        if (pressing.load(std::memory_order_relaxed) == this) return; // clicked: it shows, under the pointer
        for (Widget *p = widget->parent(); p != nullptr && _focus == widget; p = p->parent()) p->childFocused(*widget);
        return;
}

void GuiWindow::setDefaultButton(Button *button) {
        if (button == _default) return;
        if (_default != nullptr) _default->update();
        _default = button;
        if (_default != nullptr) _default->update();
        return;
}

void GuiWindow::activate() {
        const uint8_t id = this->id();
        if (id != 0) (void)_app.windowManager().raise(id);
        return;
}

namespace {

        // @p fn(widget, its place in tree order) for @p root and every visible, enabled widget under it.
        template <typename Fn> void walk(Widget *root, Fn &fn, size_t &at) {
                if (!root->isVisible() || !root->isEnabled()) return;
                fn(root, at++);
                for (Widget *c = root->firstChild(); c != nullptr; c = c->next()) walk(c, fn, at);
                return;
        }

        constexpr size_t MaxFocusable = 64;

} // namespace

bool GuiWindow::focusNext(bool forward) {
        Widget *list[MaxFocusable];
        size_t  n = 0, at = 0;
        int     current = -1;
        auto    collect = [&](Widget *w, size_t) {
                if (w == this || !w->isFocusable() || n == MaxFocusable) return;
                if (w == _focus) current = int(n);
                list[n++] = w;
        };
        walk(this, collect, at);
        const int next = forward ? current + 1 : (current < 0 ? int(n) - 1 : current - 1);
        if (n == 0 || next < 0 || next >= int(n)) {
                if (_tabOut != nullptr) {
                        _tabOut(_tabOutArg, *this, forward);
                        return true;
                }
                if (n == 0) return false;
                setFocusWidget(list[forward ? 0 : n - 1]); // around
                return true;
        }
        setFocusWidget(list[next]);
        return true;
}

bool GuiWindow::focusFirst(bool last) {
        Widget *found = nullptr;
        size_t  at = 0;
        auto    pick = [&](Widget *w, size_t) {
                if (w != this && w->isFocusable() && (last || found == nullptr)) found = w;
        };
        walk(this, pick, at);
        if (found == nullptr) return false;
        setFocusWidget(found);
        return true;
}

// Widgets with mnemonic @p key: one acts; several take the focus in turn, from the focus on.
bool GuiWindow::activateMnemonic(uint32_t key) {
        Widget *first = nullptr, *after = nullptr;
        size_t  count = 0, at = 0, focusAt = 0;
        bool    focusSeen = false;
        auto    match = [&](Widget *w, size_t place) {
                if (w == _focus) {
                        focusAt = place;
                        focusSeen = true;
                }
                if (w->mnemonic() != key) return;
                ++count;
                if (first == nullptr) first = w;
                if (after == nullptr && focusSeen && place > focusAt) after = w;
        };
        walk(this, match, at);
        if (count == 0) return false;
        if (count == 1) {
                first->mnemonicActivated();
        } else {
                setFocusWidget(after != nullptr ? after : first);
        }
        return true;
}

void GuiWindow::setIcon(const Icon *icon) {
        _icon = icon;
        const uint8_t id = this->id();
        if (id != 0) (void)_app.windowManager().setIcon(id, icon);
        return;
}

void GuiWindow::setLargeIcon(const Icon *icon) {
        _largeIcon = icon;
        const uint8_t id = this->id();
        if (id != 0) (void)_app.windowManager().setLargeIcon(id, icon);
        return;
}

Error GuiWindow::setLevel(WindowManager::Level level, uint16_t reserve) {
        if (isShown()) return Error::InvalidState;
        _config.level = level;
        _config.reserve = reserve;
        _config.focusOnPress = level != WindowManager::Level::Panel; // a press on a panel keeps the focus where it is
        return Error::Ok;
}

Error GuiWindow::setReserve(uint16_t reserve) {
        if (_config.level != WindowManager::Level::Panel) return Error::InvalidState;
        const uint8_t id = this->id();
        if (id != 0) {
                const Error err = _app.windowManager().setReserve(id, reserve);
                if (err.isError()) return err;
        }
        _config.reserve = reserve;
        return Error::Ok;
}

Error GuiWindow::setDecorations(uint8_t decorations) {
        if (!WindowFrame::isValid(decorations)) return Error::Invalid;
        const uint8_t id = this->id();
        if (id != 0) {
                const Error err = _app.windowManager().setDecorations(id, decorations);
                if (err.isError()) return err;
        }
        _config.decorations = decorations;
        return Error::Ok;
}

void GuiWindow::setPointer(WindowManager::Pointer shape) {
        _forcedPointer = shape;
        const uint8_t id = this->id();
        if (id == 0) return;
        // Arrow: the widget under the pointer says again at its next move.
        _pointer = shape;
        (void)_app.windowManager().setPointer(id, shape);
        return;
}

void GuiWindow::setMinimumSize(uint16_t width, uint16_t height) {
        _minWidth = width;
        _minHeight = height;
        const uint8_t id = this->id();
        if (id != 0) (void)_app.windowManager().setMinimumSize(id, width, height);
        return;
}

void GuiWindow::setTitle(StringView title) {
        const size_t n = title.size() < WindowManager::MaxTitle ? title.size() : WindowManager::MaxTitle;
        std::memcpy(_title, title.data(), n);
        _title[n] = '\0';
        const uint8_t id = this->id();
        if (id != 0) (void)_app.windowManager().setTitle(id, StringView(_title, n));
        return;
}

void GuiWindow::setCentral(Widget *widget) {
        _central = widget;
        if (widget != nullptr) widget->setGeometry(Rect{0, 0, geometry().width, geometry().height});
        return;
}

void GuiWindow::resized() {
        if (_central != nullptr) _central->setGeometry(Rect{0, 0, geometry().width, geometry().height});
        return;
}

void GuiWindow::invalidate(const Rect &rect) {
        if (isShown()) _dirty.add(rect);
        return;
}

uint8_t GuiWindow::takeDirty(Region &out) {
        out = _dirty;
        _dirty.clear();
        return id();
}

bool GuiWindow::takeTextField(Rect &field) {
        Rect now;
        if (isShown() && _focus != nullptr && _focus != this && _focus->isEnabled() && _focus->acceptsText())
                now = _focus->visibleRect();
        if (now.x == _textField.x && now.y == _textField.y && now.width == _textField.width &&
            now.height == _textField.height)
                return false;
        _textField = now;
        field = now;
        return true;
}

Error GuiWindow::setTouchWidget(Widget &widget, bool on) {
        Widget **free = nullptr;
        for (Widget *&w : _touchWidgets) {
                if (w == &widget) {
                        if (!on) w = nullptr;
                        return Error::Ok;
                }
                if (w == nullptr && free == nullptr) free = &w;
        }
        if (!on) return Error::Ok;
        if (free == nullptr) return Error::Full;
        *free = &widget;
        return Error::Ok;
}

bool GuiWindow::takeTouchAreas(Rect (&areas)[WindowManager::MaxTouchAreas], size_t &count) {
        Rect   now[WindowManager::MaxTouchAreas];
        size_t n = 0;
        for (Widget *t : _touchWidgets) {
                if (t == nullptr || !t->isEnabled()) continue;
                const Rect shown = t->visibleRect();
                if (!shown.isEmpty()) now[n++] = shown;
        }
        bool same = n == _touchAreaCount;
        for (size_t i = 0; i < n && same; ++i)
                same = now[i].x == _touchAreas[i].x && now[i].y == _touchAreas[i].y &&
                       now[i].width == _touchAreas[i].width && now[i].height == _touchAreas[i].height;
        if (same) return false;
        for (size_t i = 0; i < n; ++i) areas[i] = _touchAreas[i] = now[i];
        _touchAreaCount = uint8_t(n);
        count = n;
        return true;
}

void GuiWindow::touchEntry(void *arg, const WindowManager::TouchEvent &event) {
        GuiApplication::Event e;
        e.type = Type::Touch;
        e.touch = event;
        static_cast<GuiWindow *>(arg)->queue(e);
        return;
}

// A contact (devplan/tablet.md §6): the gesture's to the touch widget its first finger went down on.
void GuiWindow::touch(const WindowManager::TouchEvent &event) {
        using Contact = PointerEvent::Contact;
        if (event.action == Contact::Down && _touchGrab == nullptr) {
                const Rect at{uint16_t(event.x), uint16_t(event.y), 1, 1};
                for (Widget *t : _touchWidgets)
                        if (t != nullptr && t->isEnabled() && event.x >= 0 && event.y >= 0 &&
                            t->visibleRect().contains(at)) {
                                _touchGrab = t;
                                break;
                        }
        }
        Widget *grab = _touchGrab;
        if ((event.action == Contact::Up || event.action == Contact::Cancel) && event.contacts == 0)
                _touchGrab = nullptr;
        if (grab == nullptr) return;
        // In its own coordinates (devplan/widget-coordinates.md).
        WindowManager::TouchEvent local = event;
        const Point               p = grab->mapFromWindow(Point{event.x, event.y});
        local.x = clampCoordinate(p.x);
        local.y = clampCoordinate(p.y);
        grab->touchEvent(local);
        return;
}

void GuiWindow::forget(Widget *widget) {
        _app.forgetToolTip(widget);
        _app.forgetDragSource(widget);
        // Its children are being destroyed too: anything inside it.
        if (_default != nullptr) {
                for (Widget *p = _default; p != nullptr; p = p->parent()) {
                        if (p == widget) {
                                _default = nullptr;
                                break;
                        }
                }
        }
        if (_flick != nullptr)
                for (Widget *p = _flick; p != nullptr; p = p->parent())
                        if (p == widget) {
                                stopFlick();
                                break;
                        }
        // Touch widgets inside it (devplan/tablet.md §6).
        for (Widget *&t : _touchWidgets)
                for (Widget *p = t; p != nullptr; p = p->parent())
                        if (p == widget) {
                                t = nullptr;
                                break;
                        }
        // Scrolls of a scroll area inside it: dropped (what it covered is redrawn with it).
        for (size_t i = 0; i < _scrollCount;) {
                bool inside = false;
                for (Widget *p = _scrolls[i].widget; p != nullptr && !inside; p = p->parent()) inside = p == widget;
                if (inside) {
                        _scrolls[i] = _scrolls[--_scrollCount];
                } else {
                        ++i;
                }
        }
        for (Widget **w : {&_grab, &_hover, &_focus, &_central, &_dropWidget, &_touchGrab, &_thumbDrag, &_aim}) {
                for (Widget *p = *w; p != nullptr; p = p->parent()) {
                        if (p == widget) {
                                *w = nullptr;
                                break;
                        }
                }
        }
        return;
}

void GuiWindow::paint(Painter &painter) {
        if (_central == nullptr) (void)painter.fill(rect(), painter.palette().color(Role::Face));
        return;
}

// @p painter in @p widget's own coordinates; each child painted in its own, the painter moved to
// its place and back (devplan/widget-coordinates.md).
void GuiWindow::paintTree(Widget &widget, Painter &painter) {
        if (!widget.isVisible() || !painter.isVisible(widget.rect())) return;
        widget.paint(painter);
        for (Widget *c = widget.firstChild(); c != nullptr; c = c->next()) {
                if (!c->isVisible()) continue;
                const Point at = c->pos();
                Rect        clip;
                if (!widget.childClip(*c, clip)) {
                        painter.translate(at.x, at.y);
                        paintTree(*c, painter);
                        painter.translate(-at.x, -at.y);
                        continue;
                }
                // Kept inside its clip (a scrolled view's rows): through a painter of its own.
                const Rect shown = SignedRect(at.x, at.y, c->geometry().width, c->geometry().height)
                                           .intersected(SignedRect(clip))
                                           .clipped();
                if (shown.isEmpty()) continue;
                GuiStyle::drawClipped(painter, shown, [this, c, at](Painter &clipped) {
                        clipped.translate(at.x, at.y);
                        paintTree(*c, clipped);
                });
        }
        widget.paintOverChildren(painter); // over its children (a scroll indicator)
        return;
}

// A mapped coordinate in an event's 16 bits (past them only for a widget far out of sight).
int16_t GuiWindow::clampCoordinate(int32_t v) {
        return int16_t(v < INT16_MIN ? INT16_MIN : v > INT16_MAX ? INT16_MAX : v);
}

// On the window manager's task: drawn now if the application isn't busy,
// else at the next round (the window manager's lock is held: no waiting).
void GuiWindow::redraw(void *arg, Painter &painter) {
        auto  *self = static_cast<GuiWindow *>(arg);
        Mutex &lock = self->_app.lock();
        if (lock.tryLock().isError()) {
                painter.defer(); // its damage again next round, not the whole window
                return;
        }
        if (self->_scrollCount != 0 && painter.isUpdate()) {
                self->paintScrolled(painter);
        } else {
                self->paintTree(*self, painter);
                // A round decided before a scroll was asked: what it drew is already where the
                // scroll puts it, and isn't to be moved with the rest.
                if (self->_scrollCount != 0)
                        for (size_t i = 0; i < painter.damageCount(); ++i) self->_scrollFresh.add(painter.damageAt(i));
        }
        lock.unlock();
        return;
}

bool GuiWindow::scheduleScroll(ScrollArea &area, int32_t dy) {
        return scheduleMove(area, area.viewport(), 0, dy);
}

bool GuiWindow::scheduleMove(Widget &widget, const Rect &area, int32_t dx, int32_t dy) {
        if ((dx != 0) == (dy != 0)) return dx == 0; // nothing to move, or both ways (not done)
        for (size_t i = 0; i < _scrollCount; ++i) {
                PendingMove &m = _scrolls[i];
                if (m.widget != &widget) continue;
                if ((dx != 0 && m.dy != 0) || (dy != 0 && m.dx != 0)) return false;
                m.dx += dx;
                m.dy += dy;
                m.area = m.area.united(area);
                return true;
        }
        if (_scrollCount == MaxScrolls) return false;
        // The next round of this window an update (all of it that shows the clip): asked now, with
        // the application's lock held, so no redraw of it comes between (the request takes no lock).
        const uint8_t id = this->id();
        if (id == 0 || _app.windowManager().update(id).isError()) return false;
        _scrolls[_scrollCount++] = PendingMove{&widget, area, dx, dy};
        return true;
}

// An update round (the clip all of the window that shows): each scroll's pixels moved, then the
// tree drawn only where they uncovered and where it was asked (the damage), not over the moved
// pixels (devplan/tablet-shell.md §4.6 item 3). A scroll that doesn't show, or moves further than
// its viewport, uncovers all of it. The moving's frame (and what to draw, kept in the window) is
// gone before the drawing starts: a glyph rendered the first time it is drawn (a page scrolled to
// new text, Settings' Appearance) is the wm task's deepest call, and with both on its stack it
// overflowed (2026-11-30).
void GuiWindow::paintScrolled(Painter &painter) {
        moveScrolled(painter);
        for (size_t i = 0; i < _scrollTodo.rects().size(); ++i) {
                const Rect r = _scrollTodo.rects()[i];
                GuiStyle::drawClipped(painter, r, [this](Painter &clipped) { paintTree(*this, clipped); });
        }
        _scrollTodo.clear();
        return;
}

__attribute__((noinline)) void GuiWindow::moveScrolled(Painter &painter) {
        Region &todo = _scrollTodo;
        todo.clear();
        for (size_t i = 0; i < _scrollCount; ++i) {
                const PendingMove &m = _scrolls[i];
                const Rect         shown = m.widget->visibleRect(m.area); // in the window: the root's coordinates
                if (shown.isEmpty()) continue;
                const int32_t dx = m.dx, dy = m.dy;
                if (dy <= -int32_t(shown.height) || dy >= int32_t(shown.height) || dx <= -int32_t(shown.width) ||
                    dx >= int32_t(shown.width)) {
                        todo.add(shown);
                } else {
                        todo.add(painter.move(shown, int(dx), int(dy)));
                }
                // Drawn since it was asked: wrong where the move took it, and where it was.
                for (const Rect &f : _scrollFresh.rects()) {
                        todo.add(f);
                        const Rect moved = SignedRect(f.x + dx, f.y + dy, f.width, f.height)
                                                   .intersected(SignedRect(shown))
                                                   .clipped();
                        if (!moved.isEmpty()) todo.add(moved);
                }
        }
        _scrollCount = 0;
        _scrollFresh.clear();
        for (size_t i = 0; i < painter.damageCount(); ++i) todo.add(painter.damageAt(i));
        return;
}

void GuiWindow::queue(GuiApplication::Event event) {
        event.slot = _slot;
        event.generation = _generation;
        _app.queue(event);
        return;
}

void GuiWindow::closedEntry(void *arg, const WindowManager::Placement &placement) {
        GuiApplication::Event e;
        e.type = Type::Closed;
        e.x = placement.normal.x;
        e.y = placement.normal.y;
        e.width = placement.normal.width;
        e.height = placement.normal.height;
        e.maximized = placement.maximized;
        static_cast<GuiWindow *>(arg)->queue(e);
        return;
}

void GuiWindow::keyEntry(void *arg, const KeyEvent &event) {
        GuiApplication::Event e;
        e.type = Type::Key;
        e.key = event;
        static_cast<GuiWindow *>(arg)->queue(e);
        return;
}

void GuiWindow::padEntry(void *arg, const PadEvent &event) {
        GuiApplication::Event e;
        e.type = Type::Pad;
        e.pad = event;
        static_cast<GuiWindow *>(arg)->queue(e);
        return;
}

void GuiWindow::activatedEntry(void *arg, bool active) {
        GuiApplication::Event e;
        e.type = Type::Activated;
        e.width = active ? 1 : 0;
        static_cast<GuiWindow *>(arg)->queue(e);
        return;
}

void GuiWindow::closeRequestedEntry(void *arg) {
        GuiApplication::Event e;
        e.type = Type::CloseRequested;
        static_cast<GuiWindow *>(arg)->queue(e);
        return;
}

void GuiWindow::resizedEntry(void *arg, uint16_t width, uint16_t height) {
        GuiApplication::Event e;
        e.type = Type::Resized;
        e.width = width;
        e.height = height;
        static_cast<GuiWindow *>(arg)->queue(e);
        return;
}

void GuiWindow::wheelEntry(void *arg, int notches) {
        GuiApplication::Event e;
        e.type = Type::Wheel;
        e.wheel = static_cast<int16_t>(notches);
        static_cast<GuiWindow *>(arg)->queue(e);
        return;
}

void GuiWindow::screenEntry(void *arg, const Rect &, const Rect &) {
        GuiApplication::Event e;
        e.type = Type::ScreenChanged;
        static_cast<GuiWindow *>(arg)->queue(e);
        return;
}

void GuiWindow::scrollEntry(void *arg, int dx, int dy) {
        GuiApplication::Event e;
        e.type = Type::Scroll;
        e.x = static_cast<uint16_t>(static_cast<int16_t>(dx));
        e.y = static_cast<uint16_t>(static_cast<int16_t>(dy));
        static_cast<GuiWindow *>(arg)->queue(e);
        return;
}

void GuiWindow::mouseEntry(void *arg, const WindowManager::MouseEvent &event) {
        GuiApplication::Event e;
        e.type = Type::Mouse;
        e.mouse = event;
        static_cast<GuiWindow *>(arg)->queue(e);
        return;
}

void GuiWindow::dropEntry(void *arg, const WindowManager::DropEvent &event) {
        GuiApplication::Event e;
        e.type = Type::Drop;
        e.drop = event;
        static_cast<GuiWindow *>(arg)->queue(e);
        return;
}

// ---- Drag and drop (devplan/clipboard.md §5d)

Result<uint32_t> GuiWindow::startDrag(const GuiDrag &drag, Widget *source) {
        const uint8_t id = this->id();
        if (id == 0) return makeError<uint32_t>(Error::InvalidState);
        GuiClipboard *c = _app.clipboard();
        if (c == nullptr) return makeError<uint32_t>(Error::NotExist);
        const Error err = c->copy(Clipboard::Selection::Drag, drag.types, drag.provider, drag.providerArg);
        if (err.isError()) return makeError<uint32_t>(err);
        WindowManager::DragConfig dc;
        dc.offer = c->serial(Clipboard::Selection::Drag);
        dc.actions = drag.actions;
        dc.preferred = drag.preferred;
        dc.image = drag.image;
        dc.width = drag.width;
        dc.height = drag.height;
        dc.hotX = drag.hotX;
        dc.hotY = drag.hotY;
        dc.ended = GuiApplication::dragEndedEntry;
        dc.arg = &_app;
        auto [number, serr] = _app.windowManager().startDrag(id, dc);
        if (serr.isError()) {
                (void)c->clear(Clipboard::Selection::Drag);
                return makeError<uint32_t>(serr);
        }
        _dragId = number;
        _dragEnded = drag.ended;
        _dragEndedArg = drag.endedArg;
        _app.beginDrag(number, source, *this);
        return makeResult(number);
}

// This window's drag @p drag over: the offer withdrawn, the source told.
void GuiWindow::dragEnded(uint32_t drag, DropAction done) {
        if (drag == 0 || drag != _dragId) return;
        _dragId = 0;
        GuiClipboard *c = _app.clipboard();
        if (c != nullptr) (void)c->clear(Clipboard::Selection::Drag);
        const GuiDrag::Ended fn = _dragEnded;
        void                *arg = _dragEndedArg;
        _dragEnded = nullptr;
        _app.beginDrag(0, nullptr, *this);
        if (fn != nullptr) fn(arg, done);
        return;
}

// A drag over the window: to the deepest widget under it that takes drags (entered, moved, left as
// it changes); its answer to the window manager.
void GuiWindow::dropEvent(const WindowManager::DropEvent &event) {
        using DType = WindowManager::DropEvent::Type;
        GuiDropEvent e(*this, event);
        Widget      *target = nullptr;
        if (event.type != DType::Leave)
                for (Widget *p = widgetAt(event.x, event.y); p != nullptr && target == nullptr; p = p->parent())
                        if (p->takesDrags() && p->isVisible() && p->isEnabled()) target = p;
        if (target != nullptr) e.setTarget(*target); // its positions the target's own
        if (target != _dropWidget && _dropWidget != nullptr) _dropWidget->dragLeft();
        if (event.type == DType::Leave) {
                _dropWidget = nullptr;
                return;
        }
        if (event.type == DType::Drop) {
                if (target != nullptr && target == _dropWidget) target->dragLeft(); // its marks gone first
                _dropWidget = nullptr;
                const bool taken = target != nullptr && (target->askDropHook(e) || target->dropped(e));
                if (!taken) (void)_app.windowManager().finishDrop(event.drag, DropAction::None);
                return;
        }
        if (target != nullptr && !target->askDropHook(e)) {
                if (target == _dropWidget) {
                        target->dragMoved(e);
                } else {
                        target->dragEntered(e);
                }
        }
        _dropWidget = target;
        (void)_app.windowManager().answerDrop(event.drag, id(), target != nullptr ? e.answer() : DropAction::None);
        return;
}

void GuiWindow::referenceEntry(void *arg, uint8_t *pixels, size_t stride, uint16_t width, uint16_t height,
                               const WindowPalette &palette) {
        static_cast<GuiWindow *>(arg)->drawReference(pixels, stride, width, height, palette);
        return;
}

void GuiWindow::handle(const GuiApplication::Event &event) {
        switch (event.type) {
                case Type::Mouse: mouse(event.mouse); break;
                case Type::Key: key(event.key); break;
                case Type::Pad: padEvent(event.pad); break;
                case Type::Wheel: wheel(event.wheel); break;
                case Type::Scroll: scroll(static_cast<int16_t>(event.x), static_cast<int16_t>(event.y)); break;
                case Type::Drop: dropEvent(event.drop); break;
                case Type::DragEnded: dragEnded(event.drop.drag, static_cast<DropAction>(event.width)); break;
                case Type::Activated: {
                        const bool active = event.width != 0 && isShown();
                        if (active == _active) break;
                        _active = active;
                        if (_focus != nullptr) _focus->update();
                        activeChanged();
                        break;
                }
                case Type::Resized: {
                        // Where it is now, too (a maximize moves it).
                        const uint8_t id = this->id();
                        if (id != 0) {
                                auto [client, err] = _app.windowManager().clientRect(id);
                                if (err.isOk()) _screen = client;
                        }
                        setGeometry(Rect{0, 0, event.width, event.height});
                        break;
                }
                case Type::Closed:
                        if (_id.exchange(0, std::memory_order_acq_rel) != 0) {
                                if (event.width != 0) {
                                        _lastPlacement.normal = Rect{event.x, event.y, event.width, event.height};
                                        _lastPlacement.maximized = event.maximized;
                                }
                                _screen = Rect();
                                _grab = _hover = nullptr;
                                if (_dropWidget != nullptr) _dropWidget->dragLeft();
                                _dropWidget = nullptr;
                                _active = false;
                                _dirty.clear();
                                _textField = Rect(); // the window manager forgot it: told again when shown
                                _touchAreaCount = 0; // likewise its touch areas
                                _touchGrab = nullptr;
                                closedByManager();
                        }
                        break;
                case Type::CloseRequested:
                        if (isShown()) closeRequested();
                        break;
                case Type::ScreenChanged:
                        if (isShown()) screenChanged();
                        break;
                case Type::Touch:
                        if (isShown()) touch(event.touch);
                        break;
                default: break;
        }
        return;
}

// A key, in the order the class's description gives.
void GuiWindow::key(const KeyEvent &event) {
        if (keyFirst(event)) return;
        if (event.action == KeyEvent::Action::Release) return;
        _app.hideToolTip();
        const uint32_t key = Mnemonic::keyOf(event);
        if (key != 0 && event.hasAlt() && activateMnemonic(key)) return;
        bool used = false;
        if (_focus != nullptr && _focus != this)
                for (Widget *w = _focus->parent(); w != nullptr && w != this && !used; w = w->parent())
                        used = w->isEnabled() && w->keyBeforeChild(event);
        if (!used) used = _focus != nullptr && _focus->isEnabled() && _focus->keyPressed(event);
        if (!used && _focus != this) used = keyPressed(event);
        if (!used && event.usage == HidKey::Tab && !event.hasCtrl() && !event.hasAlt())
                used = focusNext(!event.hasShift());
        if (!used && (event.usage == HidKey::Enter || event.usage == HidKey::KeypadEnter) && _default != nullptr &&
            _default->isVisible() && _default->isEnabled()) {
                _default->click();
                used = true;
        }
        if (!used && key != 0 && !event.hasAlt()) used = activateMnemonic(key);
        if (!used && event.usage == HidKey::F1 + 9 && event.modifiers == 0 && _menuBar != nullptr &&
            _menuBar->isVisible())
                used = _menuBar->openFirst();
        if (!used) (void)keyUnused(event);
        return;
}

void GuiWindow::closeRequested() {
        close();
        closedByManager();
        return;
}

void GuiWindow::closedByManager() {
        if (_closed != nullptr) _closed(_closedArg, *this);
        return;
}

void GuiWindow::mouse(const WindowManager::MouseEvent &event) {
        using MType = WindowManager::MouseEvent::Type;
        // The window may have moved since it was opened: its place, for screen coordinates.
        if (event.type == MType::Press) {
                auto [client, err] = _app.windowManager().clientRect(id());
                if (err.isOk()) _screen = client;
        }
        // devplan/tablet.md §2: a finger's drag over what scrolls drags its content, and it
        // coasts after; a touch stops the coasting.
        if (event.type == MType::Press && event.touch) stopFlick();
        if (event.type == MType::Press && event.touchDrag) {
                for (Widget *c = widgetAt(event.x, event.y); c != nullptr; c = c->parent())
                        if (c->isVisible() && c->isEnabled() && c->canTouchScroll()) {
                                _app.hideToolTip();
                                // On its scroll indicator's thumb: the thumb is dragged, not the content.
                                const Point p = c->mapFromWindow(Point{event.x, event.y});
                                if (c->touchDragStarted(p.x, p.y)) {
                                        _thumbDrag = c;
                                        return;
                                }
                                _flick = c;
                                _flickVx = _flickVy = 0;
                                _flickUs = System::uptimeUs();
                                _flickX = event.x; // where the finger is: the content follows it from here
                                _flickY = event.y;
                                _flickSampleCount = 0;
                                flickSample(event.x, event.y, _flickUs);
                                return; // the press isn't the widget's
                        }
        }
        if (_thumbDrag != nullptr) {
                if (event.type == MType::Motion) {
                        const Point p = _thumbDrag->mapFromWindow(Point{event.x, event.y});
                        _thumbDrag->touchDragMoved(p.x, p.y);
                        return;
                }
                if (event.type == MType::Release || event.type == MType::Leave) {
                        _thumbDrag->touchDragEnded();
                        _thumbDrag = nullptr;
                        return;
                }
        }
        if (_flick != nullptr && _flickTimer < 0) {
                if (event.type == MType::Motion) {
                        // By the finger's place, not the motion's sum: the content stays under the
                        // finger however many moves were merged while the application was busy.
                        const int dx = event.x - _flickX, dy = event.y - _flickY;
                        _flickX = event.x;
                        _flickY = event.y;
                        (void)_flick->touchScroll(dx, dy);
                        _flickUs = System::uptimeUs();
                        flickSample(event.x, event.y, _flickUs);
                        return;
                }
                if (event.type == MType::Release) {
                        // Still moving (and lifted promptly): it coasts.
                        const uint64_t now = System::uptimeUs();
                        const bool     recent = now - _flickUs < 100'000;
                        if (recent && flickSpeed(now) && _flickVx * _flickVx + _flickVy * _flickVy > 0.09f) {
                                _flickRestX = _flickRestY = 0;
                                _flickUs = System::uptimeUs(); // the coast's steps, from now
                                auto [id, err] = _app.startTimer(16, true, flickEntry, this);
                                if (err.isOk()) _flickTimer = id;
                        }
                        if (_flickTimer < 0) _flick = nullptr;
                        return;
                }
                if (event.type == MType::Leave) {
                        _flick = nullptr;
                        return;
                }
        }
        switch (event.type) {
                case MType::Press: {
                        _app.hideToolTip();
                        Widget *w = widgetAt(event.x, event.y);
                        _aim = nullptr;
                        if (event.touch && UiScale::touch()) w = aimTouch(w, event.x, event.y);
                        if (_grab == nullptr) _grab = w;
                        pressing.store(this, std::memory_order_relaxed); // the focus it gives isn't revealed
                        if (w != this && w->isFocusable() && w->isEnabled()) setFocusWidget(w);
                        if (_hover != w && _hover != nullptr) _hover->mouseLeft();
                        _hover = w;
                        // A right press: a context menu, if the widget or one around it takes it.
                        bool taken = false;
                        if (event.button == PointerEvent::Right && w->isEnabled()) {
                                Widget::InputHookEvent ask;
                                for (Widget *c = w; c != nullptr && !taken; c = c->parent()) {
                                        const Point p = c->mapFromWindow(Point{event.x, event.y});
                                        ask.x = p.x;
                                        ask.y = p.y;
                                        taken = c->askInputHook(ask);
                                }
                        }
                        if (!taken && w->isEnabled()) w->mousePressed(localTo(*w, aimed(event)));
                        // Compared only: the press may have closed the window.
                        const GuiWindow *self = this;
                        (void)pressing.compare_exchange_strong(self, nullptr, std::memory_order_relaxed);
                        break;
                }
                case MType::Release: {
                        Widget                         *w = _grab != nullptr ? _grab : widgetAt(event.x, event.y);
                        const WindowManager::MouseEvent e = w == _aim ? aimed(event) : event;
                        if (event.buttons == 0) {
                                _grab = nullptr;
                                _aim = nullptr;
                        }
                        if (w->isEnabled()) w->mouseReleased(localTo(*w, e));
                        break;
                }
                case MType::Motion: {
                        if (!_pointerInside) {
                                _pointerInside = true;
                                pointerEntered();
                        }
                        if (_grab != nullptr) {
                                const WindowManager::MouseEvent local =
                                        localTo(*_grab, _grab == _aim ? aimed(event) : event);
                                pointerOver(_grab, local.x, local.y);
                                _grab->mouseMoved(local);
                                break;
                        }
                        Widget *w = widgetAt(event.x, event.y);
                        if (_hover != w) {
                                if (_hover != nullptr) _hover->mouseLeft();
                                // Dragged by the window manager since: where it is, for the tooltip.
                                auto [client, err] = _app.windowManager().clientRect(id());
                                if (err.isOk()) _screen = client;
                        }
                        _hover = w;
                        const WindowManager::MouseEvent local = localTo(*w, event);
                        pointerOver(w, local.x, local.y);
                        if (w->isEnabled()) w->mouseMoved(local);
                        // After the widget saw it: a tooltip by the part under the pointer (a tray's
                        // icon) is known from the first move onto it.
                        _app.hoverToolTip(w, _screen.x + event.x, _screen.y + event.y);
                        break;
                }
                case MType::Leave:
                        _app.hoverToolTip(nullptr, 0, 0);
                        if (_pointerInside) {
                                _pointerInside = false;
                                pointerLeft();
                        }
                        // Left, or a popup took the press held: no release will come.
                        if (_hover != nullptr) _hover->mouseLeft();
                        if (_grab != nullptr && _grab != _hover) _grab->mouseLeft();
                        _hover = nullptr;
                        _grab = nullptr;
                        _aim = nullptr;
                        break;
        }
        return;
}

// Touch mode's hit areas (devplan/tablet-shell.md §4.6 item 1): a finger's press on @p hit (the
// widget under it). Its own if it, or one around it, takes presses there; else the nearest target
// within its reach, if any (a finger lands near a small button, not on it). The target is held
// (`_aim`): the finger's places within its reach are on it, so a finger rolling past its edge
// still clicks it.
Widget *GuiWindow::aimTouch(Widget *hit, int x, int y) {
        Widget *target = nullptr;
        for (Widget *c = hit; c != nullptr && target == nullptr; c = c->parent()) {
                const Point p = c->mapFromWindow(Point{x, y});
                if (c->ownsTouchAt(p.x, p.y)) target = hit;
        }
        if (target == nullptr) {
                int64_t best = -1;
                nearestTarget(*this, x, y, target, best);
                if (target == nullptr) return hit;
        }
        if (target->isTouchTarget()) {
                _aim = target;
                _aimShown = target->visibleRect();
        }
        return target;
}

// The target nearest (@p x, @p y) within its reach among @p parent's descendants: shown, enabled,
// and not covered there by something else (a drawer over a page).
void GuiWindow::nearestTarget(Widget &parent, int x, int y, Widget *&best, int64_t &bestDistance) {
        const uint16_t size = GuiStyle::TouchTarget;
        for (Widget *c = parent.firstChild(); c != nullptr; c = c->next()) {
                if (!c->isVisible() || !c->isEnabled()) continue;
                if (c->isTouchTarget()) {
                        const Rect    shown = c->visibleRect();
                        const int64_t d = TouchReach::distance(shown, c->size().width, c->size().height, x, y, size);
                        if (d >= 0 && (bestDistance < 0 || d < bestDistance)) {
                                const Point at = TouchReach::nearest(shown, x, y);
                                bool        over = false;
                                for (Widget *w = widgetAt(at.x, at.y); w != nullptr && !over; w = w->parent())
                                        over = w == c;
                                if (over) {
                                        best = c;
                                        bestDistance = d;
                                }
                        }
                }
                nearestTarget(*c, x, y, best, bestDistance);
        }
        return;
}

// @p event on `_aim`: within its reach, at the nearest of it that showed.
WindowManager::MouseEvent GuiWindow::aimed(const WindowManager::MouseEvent &event) const {
        if (_aim == nullptr) return event;
        const GuiSize s = _aim->size();
        if (TouchReach::distance(_aimShown, s.width, s.height, event.x, event.y, GuiStyle::TouchTarget) < 0)
                return event;
        WindowManager::MouseEvent e = event;
        const Point               at = TouchReach::nearest(_aimShown, event.x, event.y);
        e.x = clampCoordinate(at.x);
        e.y = clampCoordinate(at.y);
        return e;
}

// @p event (the window's client area) in @p widget's own coordinates.
WindowManager::MouseEvent GuiWindow::localTo(const Widget &widget, const WindowManager::MouseEvent &event) {
        WindowManager::MouseEvent local = event;
        const Point               p = widget.mapFromWindow(Point{event.x, event.y});
        local.x = clampCoordinate(p.x);
        local.y = clampCoordinate(p.y);
        return local;
}

void GuiWindow::flickSample(int x, int y, uint64_t us) {
        _flickSamples[_flickSampleNext] = FlickSample{x, y, us};
        _flickSampleNext = uint8_t((_flickSampleNext + 1) % FlickSamples);
        if (_flickSampleCount < FlickSamples) ++_flickSampleCount;
        return;
}

// The finger's speed as it lifted: its travel over its last 100 ms (from the oldest place kept
// within them), not an average of every move (a finger slows as it lifts, and moves merged while
// the application was busy come far apart). False if there is too little to tell.
bool GuiWindow::flickSpeed(uint64_t now) {
        if (_flickSampleCount < 2) return false;
        const FlickSample &last = _flickSamples[(_flickSampleNext + FlickSamples - 1) % FlickSamples];
        const FlickSample *from = nullptr;
        for (size_t i = 0; i < _flickSampleCount; ++i) {
                const FlickSample &s = _flickSamples[(_flickSampleNext + FlickSamples - 1 - i) % FlickSamples];
                if (now - s.us > 100'000) break;
                from = &s;
        }
        if (from == nullptr || from == &last || last.us - from->us < 8'000) return false;
        const float ms = float(last.us - from->us) / 1000.0f;
        _flickVx = float(last.x - from->x) / ms;
        _flickVy = float(last.y - from->y) / ms;
        return true;
}

void GuiWindow::flickEntry(void *arg) {
        static_cast<GuiWindow *>(arg)->flickTick();
        return;
}

// Coasting: a step every 16 ms at the speed it was let go with, slowing as phones' lists do (a
// time constant of 400 ms: half in ~280 ms, it goes 0.4 s of its first speed in all) until it
// stops or reaches the end. Each step covers the time since the last as it really was
// (devplan/tablet-shell.md §4.6): a tick late behind a slow redraw moves further, not slower.
void GuiWindow::flickTick() {
        if (_flick == nullptr) {
                stopFlick();
                return;
        }
        const uint64_t now = System::uptimeUs();
        float          ms = float(now - _flickUs) / 1000.0f;
        _flickUs = now;
        if (ms > 100.0f) ms = 100.0f; // a stall isn't a leap
        _flickRestX += _flickVx * ms;
        _flickRestY += _flickVy * ms;
        const int dx = int(_flickRestX), dy = int(_flickRestY);
        _flickRestX -= float(dx);
        _flickRestY -= float(dy);
        const bool moved = (dx == 0 && dy == 0) || _flick->touchScroll(dx, dy);
        const float slow = std::exp(-ms / 400.0f);
        _flickVx *= slow;
        _flickVy *= slow;
        if (!moved || _flickVx * _flickVx + _flickVy * _flickVy < 0.0004f) stopFlick();
        return;
}

void GuiWindow::stopFlick() {
        if (_flickTimer >= 0) _app.stopTimer(_flickTimer);
        _flickTimer = -1;
        _flick = nullptr;
        return;
}

// Two fingers: pixels to what scrolls under them, else wheel notches (40 logical pixels a notch).
void GuiWindow::scroll(int dx, int dy) {
        stopFlick();
        for (Widget *w = _hover; w != nullptr; w = w->parent())
                if (w->isVisible() && w->isEnabled() && w->canTouchScroll()) {
                        (void)w->touchScroll(dx, dy);
                        return;
                }
        const int notch = UiScale::px(40);
        _scrollRest += dy;
        const int notches = _scrollRest / notch;
        _scrollRest -= notches * notch;
        if (notches != 0) wheel(notches);
        return;
}

// The wheel: to the widget under the pointer, then its parents, until one uses it.
void GuiWindow::wheel(int notches) {
        Widget::InputHookEvent ask;
        ask.type = Widget::InputHookEvent::Type::Wheel;
        ask.notches = notches;
        for (Widget *w = _hover; w != nullptr; w = w->parent())
                if (w->isVisible() && w->isEnabled() && (w->askInputHook(ask) || w->wheelTurned(notches))) return;
        return;
}

WindowManager::Pointer GuiWindow::pointerAt(int x, int y) const {
        (void)x;
        (void)y;
        return _config.pointer;
}

void GuiWindow::pointerOver(Widget *widget, int x, int y) {
        const WindowManager::Pointer shape =
                _forcedPointer != WindowManager::Pointer::Arrow ? _forcedPointer : widget->pointerAt(x, y);
        if (shape == _pointer || !isShown()) return;
        _pointer = shape;
        (void)_app.windowManager().setPointer(id(), shape);
        return;
}

BMDS_NAMESPACE_END
