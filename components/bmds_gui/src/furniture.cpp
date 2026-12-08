/**
 * @file      furniture.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * Tool bars, status bars, splitters and progress bars (devplan/filebrowser.md §4e); the master-detail
 * view (devplan/tablet-shell.md §4.6).
 */

#include <cstring>
#include <bmds/bevel.h>
#include <bmds/furniture.h>
#include <bmds/furniturelayout.h>
#include <bmds/guiapplication.h>
#include <bmds/guiwindow.h>
#include <bmds/system.h>
#include <bmds/uiscale.h>

BMDS_NAMESPACE_BEGIN

namespace {

        using Role = WindowPalette::Role;

        constexpr UiScale::Px BarMargin{2};

        // An etched line across a tool bar: a shadow and a highlight side by side.
        class ToolSeparator final : public Widget {
                public:
                        explicit ToolSeparator(Widget *parent) : Widget(parent) {}

                        GuiSize sizeHint() const override { return GuiSize{uint16_t(UiScale::pxColumn(8)), 0}; }

                        void paint(Painter &painter) override {
                                const WindowPalette &p = painter.palette();
                                const Rect          &r = rect();
                                (void)painter.fill(r, p.color(Role::Face));
                                const uint16_t u = GuiStyle::unit(); // each line's thickness
                                const uint16_t in = uint16_t(UiScale::px(2));
                                const uint16_t x = static_cast<uint16_t>(r.x + r.width / 2 - u);
                                const uint16_t y = static_cast<uint16_t>(r.y + in);
                                const uint16_t h = static_cast<uint16_t>(r.height > 2 * in ? r.height - 2 * in : 0);
                                (void)painter.fill(Rect{x, y, u, h}, p.color(Role::FaceShadow));
                                (void)painter.fill(Rect{uint16_t(x + u), y, u, h}, p.color(Role::FaceHighlight));
                                return;
                        }
        };

        // A status bar's field: a sunken label of a fixed width, or stretching.
        class StatusField final : public Label {
                public:
                        StatusField(Widget *parent, uint16_t width) : Label(parent), _width(width) {
                                setFrame(Bevel::Style::Status);
                        }

                        GuiSize sizeHint() const override {
                                // Its width logical (an application's, devplan/uiscale.md).
                                const uint16_t w = uint16_t((UiScale::px(_width) + 3) & ~3);
                                return _width != 0 ? GuiSize{w, uint16_t(buttonHeight() - UiScale::px(2))}
                                                   : GuiSize{0, 0};
                        }

                private:
                        uint16_t _width;
        };

} // namespace

// ---- ToolBar

ToolBar::ToolBar(Widget *parent) : BoxLayout(parent, Direction::Horizontal) {
        setMargins(UiScale::Px{uint16_t(BarMargin.logical + 2)}, BarMargin, BarMargin, BarMargin); // left a column
}

Button *ToolBar::addButton(const Icon *icon, StringView text, Button::Clicked fn, void *arg) {
        auto *b = Widget::create<Button>(this, icon != nullptr ? StringView() : text);
        if (b == nullptr) return nullptr;
        b->setIcon(icon);
        b->setLook(Button::Look::Flat);
        b->setFocusable(false);
        b->setClicked(fn, arg);
        if (_count < MaxButtons) _buttons[_count++] = b;
        relayout();
        return b;
}

Widget *ToolBar::addSeparator() {
        auto *s = Widget::create<ToolSeparator>(this);
        if (s != nullptr) relayout();
        return s;
}

void ToolBar::resized() {
        // Its width with every text shown: the texts hidden if that doesn't fit.
        for (size_t i = 0; i < _count; ++i) _buttons[i]->setTextShown(true);
        const bool fits = BoxLayout::sizeHint().width <= size().width;
        for (size_t i = 0; i < _count; ++i) _buttons[i]->setTextShown(fits);
        BoxLayout::resized();
        return;
}

GuiSize ToolBar::sizeHint() const {
        GuiSize h = BoxLayout::sizeHint();
        h.height = static_cast<uint16_t>(buttonHeight() + 2 * BarMargin);
        return h;
}

// ---- StatusBar

StatusBar::StatusBar(Widget *parent) : BoxLayout(parent, Direction::Horizontal) {
        setMargins(0, BarMargin, 0, 0);
        setSpacing(4);
}

int StatusBar::addField(uint16_t width) {
        if (_count == MaxFields) return -1;
        auto *f = Widget::create<StatusField>(this, static_cast<uint16_t>((width + 3u) & ~3u));
        if (f == nullptr) return -1;
        if (width == 0) f->setStretch(1);
        _fields[_count] = f;
        relayout();
        return int(_count++);
}

void StatusBar::setText(size_t field, StringView text) {
        if (field < _count) _fields[field]->setText(text);
        return;
}

GuiSize StatusBar::sizeHint() const {
        GuiSize h = BoxLayout::sizeHint();
        h.height = Height;
        return h;
}

// ---- Splitter

Splitter::Splitter(Widget *parent, Orientation orientation) : Widget(parent), _orientation(orientation) {}

void Splitter::setOrientation(Orientation orientation) {
        if (orientation == _orientation) return;
        _orientation = orientation;
        place();
        update();
        return;
}

void Splitter::setWidgets(Widget *first, Widget *second) {
        _first = first;
        _second = second;
        place();
        return;
}

void Splitter::setLeast(uint16_t first, uint16_t second) {
        _leastFirst = first;
        _leastSecond = second;
        place();
        return;
}

void Splitter::setPosition(uint16_t firstSize) {
        _wanted = firstSize;
        place();
        return;
}

void Splitter::setAlone(Widget *only) {
        _only = only;
        place();
        return;
}

uint16_t Splitter::length() const {
        return _orientation == Orientation::Horizontal ? rect().width : rect().height;
}

Rect Splitter::handle() const {
        const Rect &r = rect();
        if (alone() != nullptr) return Rect();
        return _orientation == Orientation::Horizontal
                       ? Rect{uint16_t(r.x + _position), r.y, SplitterLayout::Handle, r.height}
                       : Rect{r.x, uint16_t(r.y + _position), r.width, SplitterLayout::Handle};
}

// The handle takes presses (a drag), the sides' own children the rest.
bool Splitter::ownsTouchAt(int x, int y) const {
        const Rect h = handle();
        return x >= int(h.x) && y >= int(h.y) && x < int(h.right()) && y < int(h.bottom());
}

void Splitter::resized() {
        place();
        return;
}

// The sides where the position puts them: the one asked for, as the room allows.
// The side shown alone when the other is hidden (all the room, no handle), or null.
Widget *Splitter::alone() const {
        if (_only != nullptr) return _only;
        if (_first != nullptr && !_first->isVisible()) return _second;
        if (_second != nullptr && !_second->isVisible()) return _first;
        return nullptr;
}

void Splitter::place() {
        const Rect &r = rect();
        if (Widget *only = alone(); only != nullptr) {
                only->setGeometry(r);
                update();
                return;
        }
        const bool     across = _orientation == Orientation::Horizontal;
        const uint16_t len = length();
        _position = SplitterLayout::firstSize(_wanted, len, _leastFirst, _leastSecond, across ? 4 : 1);
        const uint16_t rest = static_cast<uint16_t>(
                len > _position + SplitterLayout::Handle ? len - _position - SplitterLayout::Handle : 0);
        const uint16_t secondAt = static_cast<uint16_t>(_position + SplitterLayout::Handle);
        if (_first != nullptr)
                _first->setGeometry(across ? Rect{r.x, r.y, _position, r.height} : Rect{r.x, r.y, r.width, _position});
        if (_second != nullptr)
                _second->setGeometry(across ? Rect{uint16_t(r.x + secondAt), r.y, rest, r.height}
                                            : Rect{r.x, uint16_t(r.y + secondAt), r.width, rest});
        update();
        return;
}

void Splitter::paint(Painter &painter) {
        // The handle, and where no side is (none set, or no room).
        (void)painter.fill(handle(), painter.palette().color(Role::Face));
        if (_first == nullptr || _second == nullptr) {
                const Rect &r = rect();
                Region      rest;
                rest.add(r);
                for (Widget *side : {_first, _second}) {
                        if (side == nullptr) continue;
                        Region cut;
                        for (const Rect &g : rest.rects()) {
                                Rect         out[4];
                                const size_t k = subtract(g, side->geometry(), out);
                                for (size_t i = 0; i < k; ++i) cut.add(out[i]);
                        }
                        rest = cut;
                }
                for (const Rect &g : rest.rects()) (void)painter.fill(g, painter.palette().color(Role::Face));
        }
        return;
}

void Splitter::mousePressed(const WindowManager::MouseEvent &event) {
        if (event.button != PointerEvent::Left) return;
        const Rect h = handle();
        const int  at = _orientation == Orientation::Horizontal ? event.x - h.x : event.y - h.y;
        _grab = at >= 0 && at < SplitterLayout::Handle ? at : -1;
        return;
}

void Splitter::mouseMoved(const WindowManager::MouseEvent &event) {
        if (_grab < 0) return;
        const Rect &r = rect();
        const int   to = (_orientation == Orientation::Horizontal ? event.x - r.x : event.y - r.y) - _grab;
        const auto  wanted = static_cast<uint16_t>(to < 0 ? 0 : to > UINT16_MAX ? UINT16_MAX : to);
        if (SplitterLayout::firstSize(wanted, length(), _leastFirst, _leastSecond,
                                      _orientation == Orientation::Horizontal ? 4 : 1) == _position)
                return;
        setPosition(wanted);
        return;
}

void Splitter::mouseReleased(const WindowManager::MouseEvent &event) {
        if (event.button == PointerEvent::Left) _grab = -1;
        return;
}

WindowManager::Pointer Splitter::pointerAt(int x, int y) const {
        const Rect h = handle();
        if (_grab >= 0 || (x >= h.x && y >= h.y && uint32_t(x) < h.right() && uint32_t(y) < h.bottom()))
                return _orientation == Orientation::Horizontal ? WindowManager::Pointer::Horizontal
                                                               : WindowManager::Pointer::Vertical;
        return Widget::pointerAt(x, y);
}

// ---- MasterDetail

// The list's layer: side by side, the first side, the list filling it; else over the page, the
// drawer at its left slid in by its width showing (its children offset and clipped to it), the
// rest unpainted (the page shows) and taken by a tap that closes it.
class MasterDetail::Layer final : public Widget {
        public:
                Layer(Widget *parent, MasterDetail &owner) : Widget(parent), _owner(owner) {}

                Point childOffset(const Widget &child) const override {
                        (void)child;
                        if (_owner._split) return Point{};
                        return Point{int(_owner._shown) - int(_owner.drawerWidth()), 0};
                }

                bool childClip(const Widget &child, Rect &clip) const override {
                        (void)child;
                        if (_owner._split) return false;
                        clip = Rect{0, 0, _owner._shown, rect().height};
                        return true;
                }

                void paint(Painter &painter) override {
                        if (_owner._split || _owner._shown == 0) return;
                        // The drawer's edge: a dark line and a shadow beside it, over the page.
                        const WindowPalette &p = painter.palette();
                        const uint16_t       u = GuiStyle::unit();
                        const uint16_t       h = rect().height;
                        (void)painter.fill(Rect{_owner._shown, 0, u, h}, p.color(Role::FaceDark));
                        (void)painter.fill(Rect{uint16_t(_owner._shown + u), 0, u, h}, p.color(Role::FaceShadow));
                        return;
                }

                void mousePressed(const WindowManager::MouseEvent &event) override {
                        (void)event;
                        if (!_owner._split) _owner.closeMaster(); // beside the drawer
                        return;
                }

                // Beside the open drawer, a press closes it: not one for the drawer's widgets nearby.
                bool ownsTouchAt(int x, int y) const override {
                        (void)y;
                        return !_owner._split && _owner._shown != 0 && x >= int(_owner._shown);
                }

        protected:
                void resized() override {
                        if (_owner._master == nullptr) return;
                        _owner._master->setGeometry(_owner._split ? rect()
                                                                  : Rect{0, 0, _owner.drawerWidth(), rect().height});
                        return;
                }

        private:
                MasterDetail &_owner;
};

// The bar's button: ≡ drawn where its (blank) icon leaves room, the page's title after it.
class MasterDetail::MenuButton final : public Button {
        public:
                explicit MenuButton(Widget *parent) : Button(parent) { blank(); }

                ~MenuButton() override { Memory::free(_pixels); }

                void styleChanged() override {
                        blank();
                        Button::styleChanged();
                        return;
                }

                void paint(Painter &painter) override {
                        Button::paint(painter);
                        if (_pixels == nullptr) return;
                        // Three bars across the icon's room, as Button places an icon.
                        const uint16_t side = _icon.width;
                        const uint16_t ix = static_cast<uint16_t>((GuiStyle::ButtonPad / 2 + 3u) & ~3u);
                        const uint16_t iy =
                                static_cast<uint16_t>(GuiStyle::textTop(rect(), font()) + (textHeight() - side) / 2);
                        const uint16_t t = side / 8 > 2 * GuiStyle::unit() ? side / 8 : 2 * GuiStyle::unit();
                        const uint32_t fg = painter.palette().color(isEnabled() ? Role::FaceText : Role::DisabledText);
                        const Rect     bars[3] = {
                                Rect{uint16_t(ix + side / 8), uint16_t(iy + side / 4 - t / 2), uint16_t(side * 3 / 4),
                                     t},
                                Rect{uint16_t(ix + side / 8), uint16_t(iy + side / 2 - t / 2), uint16_t(side * 3 / 4),
                                     t},
                                Rect{uint16_t(ix + side / 8), uint16_t(iy + side * 3 / 4 - t / 2),
                                     uint16_t(side * 3 / 4), t},
                        };
                        (void)painter.fill(Span<const Rect>(bars), fg);
                        return;
                }

        private:
                // A clear icon of the icon size: the room Button keeps for it.
                void blank() {
                        const uint16_t side = GuiStyle::IconSize;
                        if (_pixels != nullptr && _icon.width == side) return;
                        Memory::free(_pixels);
                        _pixels = static_cast<uint32_t *>(
                                Memory::alloc(MemSpace::Psram, size_t(side) * side * sizeof(uint32_t)));
                        if (_pixels == nullptr) {
                                setIcon(nullptr);
                                return;
                        }
                        std::memset(_pixels, 0, size_t(side) * side * sizeof(uint32_t));
                        _icon = Icon{side, side, _pixels};
                        setIcon(&_icon);
                        return;
                }

                Icon      _icon{};
                uint32_t *_pixels = nullptr;
};

MasterDetail::MasterDetail(Widget *parent) : Splitter(parent, Orientation::Horizontal) {
        // The page first, the list's layer after: drawn over it, and hit first.
        _detail = Widget::create<BoxLayout>(this, BoxLayout::Direction::Vertical);
        _layer = Widget::create<Layer>(this, *this);
        if (_layer != nullptr) _master = Widget::create<BoxLayout>(_layer, BoxLayout::Direction::Vertical);
        if (_detail != nullptr) _bar = Widget::create<BoxLayout>(_detail, BoxLayout::Direction::Horizontal);
        if (_bar != nullptr) _menu = Widget::create<MenuButton>(_bar);
        if (_menu != nullptr) {
                _bar->setMargins(4, 4, 4, 0);
                _menu->setLook(Button::Look::Flat);
                _menu->setStretch(1);
                _menu->setClicked(menuClicked, this);
        }
        arrange();
}

MasterDetail::~MasterDetail() {
        GuiWindow *w = window();
        if (_timer >= 0 && w != nullptr) w->application().stopTimer(_timer);
}

void MasterDetail::setSizes(uint16_t masterWidth, uint16_t masterLeast, uint16_t detailLeast) {
        _masterWidth = masterWidth;
        _detailLeast = detailLeast;
        Splitter::setLeast(masterLeast, detailLeast);
        Splitter::setPosition(masterWidth);
        arrange();
        return;
}

uint16_t MasterDetail::drawerWidth() const {
        // The list's width, leaving a strip of the page beside it to tap.
        const uint16_t width = rect().width;
        const uint16_t beside = UiScale::pxColumn(48);
        const uint16_t most = width > beside ? uint16_t(width - beside) : width;
        return static_cast<uint16_t>((_masterWidth < most ? _masterWidth : most) & ~3u);
}

void MasterDetail::openMaster() {
        if (_split || _open) return;
        slideTo(true);
        return;
}

void MasterDetail::closeMaster() {
        if (_split || !_open) return;
        const GuiWindow *w = window();
        if (w != nullptr && holds(w->focusWidget(), _layer) && _menu != nullptr) _menu->setFocus();
        slideTo(false);
        return;
}

void MasterDetail::setTitle(StringView text) {
        if (_menu == nullptr) return;
        // Its '&'s doubled: a title's, not a mnemonic's.
        char   escaped[Button::MaxText + 1];
        size_t n = 0;
        for (size_t i = 0; i < text.size() && n + 2 < sizeof(escaped); ++i) {
                escaped[n++] = text[i];
                if (text[i] == '&') escaped[n++] = '&';
        }
        _menu->setText(StringView(escaped, n));
        return;
}

void MasterDetail::menuClicked(void *arg, Button &button) {
        (void)button;
        auto *self = static_cast<MasterDetail *>(arg);
        if (self->_open)
                self->closeMaster();
        else
                self->openMaster();
        return;
}

bool MasterDetail::holds(const Widget *widget, const Widget *in) const {
        for (; widget != nullptr; widget = widget->parent())
                if (widget == in) return true;
        return false;
}

bool MasterDetail::keyBeforeChild(const KeyEvent &event) {
        if (_split || !_open || event.usage != HidKey::Escape || event.modifiers != 0) return false;
        const GuiWindow *w = window();
        const Widget    *focus = w != nullptr ? w->focusWidget() : nullptr;
        if (focus != nullptr && focus->acceptsText()) return false;
        closeMaster();
        return true;
}

void MasterDetail::resized() {
        arrange();
        return;
}

void MasterDetail::styleChanged() {
        arrange();
        return;
}

void MasterDetail::tell() {
        if (_changed != nullptr) _changed(_changedArg, *this);
        return;
}

void MasterDetail::arrange() {
        const bool split = SplitterLayout::fits(rect().width, _masterWidth, _detailLeast);
        const bool changed = !_arranged || split != _split;
        _arranged = true;
        _split = split;
        if (_split || changed) {
                // Side by side (or newly not): no drawer, nor its slide.
                GuiWindow *w = window();
                if (_timer >= 0 && w != nullptr) w->application().stopTimer(_timer);
                _timer = -1;
                _open = false;
                _shown = 0;
        }
        if (_bar != nullptr && _bar->isVisible() == _split) {
                _bar->setVisible(!_split);
                if (_detail != nullptr) _detail->relayout();
        }
        if (_layer != nullptr) _layer->setVisible(_split || _shown > 0);
        setWidgets(_layer, _detail);
        setAlone(_split ? nullptr : _detail); // placed: side by side, or the page all of it
        if (!_split && _layer != nullptr) _layer->setGeometry(rect());
        update();
        if (changed) tell();
        return;
}

void MasterDetail::slideTo(bool open) {
        _open = open;
        GuiWindow *w = window();
        if (w == nullptr) {
                setShown(open ? drawerWidth() : 0);
        } else if (_timer < 0) {
                auto [timer, err] = w->application().startTimer(16, true, slideTick, this);
                _timer = err.isOk() ? timer : -1;
                _slideUs = System::uptimeUs();
                if (_timer < 0) setShown(open ? drawerWidth() : 0); // no timer: at once
        }
        tell();
        return;
}

// A step of the slide: as far as the time since the last one goes (a slow frame doesn't slow it).
void MasterDetail::slideTick(void *arg) {
        auto          *self = static_cast<MasterDetail *>(arg);
        const uint64_t now = System::uptimeUs();
        const uint16_t full = self->drawerWidth();
        const uint64_t step = uint64_t(full) * (now - self->_slideUs) / (uint64_t(SlideMs) * 1000u);
        self->_slideUs = now;
        // Whole columns: the pixels moved by the 2D-DMA keep to them (as text does).
        const uint32_t by = step >= 4 ? uint32_t(step > full ? full : step) & ~3u : 4u;
        uint16_t       to = self->_shown;
        if (self->_open)
                to = static_cast<uint16_t>(uint32_t(to) + by < full ? to + by : full);
        else
                to = static_cast<uint16_t>(to > by ? to - by : 0);
        self->setShown(to);
        if (to == (self->_open ? full : 0)) {
                GuiWindow *w = self->window();
                if (w != nullptr) w->application().stopTimer(self->_timer);
                self->_timer = -1;
        }
        return;
}

void MasterDetail::setShown(uint16_t shown) {
        if (shown == _shown || _layer == nullptr) return;
        const uint16_t was = _shown;
        _shown = shown;
        const bool visible = _shown > 0;
        if (_layer->isVisible() != visible) {
                _layer->setVisible(visible);
                if (visible) _layer->setGeometry(rect());
        }
        // The drawer's pixels moved by the step (the 2D-DMA at the next round: only the strip it
        // uncovers drawn, the list's or the page's), and its edge drawn where it was and is now.
        // Coming or going (nothing to move), or no move to be had: drawn as far as it reaches.
        const uint16_t edge = static_cast<uint16_t>(2 * GuiStyle::unit());
        const uint16_t h = rect().height;
        const uint16_t reach = was > shown ? was : shown;
        GuiWindow     *w = window();
        if (was > 0 && shown > 0 && w != nullptr &&
            w->scheduleMove(*this, Rect{0, 0, reach, h}, int32_t(shown) - int32_t(was), 0)) {
                update(Rect{was, 0, edge, h});
                update(Rect{shown, 0, edge, h});
                return;
        }
        update(Rect{0, 0, uint16_t(reach + edge), h});
        return;
}

// ---- ProgressBar

ProgressBar::ProgressBar(Widget *parent) : Widget(parent) {}

uint16_t ProgressBar::inner() const {
        const uint16_t w = rect().width;
        // The bevel and 3 pixels each side (devplan/uiscale.md: both at the scale).
        const uint16_t side = uint16_t(Bevel::width(Bevel::Style::Status) + UiScale::px(3));
        return static_cast<uint16_t>(w > 2 * side ? w - 2 * side : 0);
}

void ProgressBar::setMaximum(uint64_t maximum) {
        const uint16_t before = ProgressLayout::blocks(_value, _maximum, inner());
        _maximum = maximum;
        if (ProgressLayout::blocks(_value, _maximum, inner()) != before) update();
        return;
}

void ProgressBar::setValue(uint64_t value) {
        const uint16_t before = ProgressLayout::blocks(_value, _maximum, inner());
        _value = value;
        if (ProgressLayout::blocks(_value, _maximum, inner()) != before) update();
        return;
}

GuiSize ProgressBar::sizeHint() const {
        return GuiSize{uint16_t(UiScale::pxColumn(160)), uint16_t(UiScale::px(20))};
}

void ProgressBar::paint(Painter &painter) {
        const WindowPalette &p = painter.palette();
        const Rect          &r = rect();
        drawBevel(painter, r, Bevel::Style::Status);
        const Rect in = Bevel::inside(r, Bevel::Style::Status);
        (void)painter.fill(in, p.color(Role::Face));
        const uint16_t n = ProgressLayout::blocks(_value, _maximum, inner());
        const uint16_t inset = uint16_t(UiScale::px(2));
        if (n == 0 || in.height < 2 * inset) return;
        Rect           blocks[32];
        size_t         k = 0;
        const uint16_t step = ProgressLayout::Block + ProgressLayout::Gap;
        for (uint16_t i = 0; i < n; ++i) {
                // On columns (the bar is), 2 pixels in from the top and bottom.
                blocks[k++] = Rect{uint16_t(in.x + UiScale::px(3) + i * step), uint16_t(in.y + inset),
                                   ProgressLayout::Block, uint16_t(in.height - 2 * inset)};
                if (k == 32 || i + 1 == n) {
                        (void)painter.fill(Span<const Rect>(blocks, k), p.color(Role::Highlight));
                        k = 0;
                }
        }
        return;
}

BMDS_NAMESPACE_END
