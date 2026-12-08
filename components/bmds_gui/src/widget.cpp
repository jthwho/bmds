/**
 * @file      widget.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * Widgets: the base, labels, buttons and box layouts (devplan/gui.md §4b).
 */

#include <cstring>
#include <bmds/bevel.h>
#include <bmds/bitmapfont.h>
#include <bmds/guiwindow.h>
#include <bmds/linelayout.h>
#include <bmds/system.h>
#include <bmds/systemfonts.h>
#include <bmds/widget.h>
#include <bmds/uiscale.h>

BMDS_NAMESPACE_BEGIN

namespace {

        using Role = WindowPalette::Role;

        // @p text into @p out (@p size bytes with the NUL), cut on a character's boundary.
        void copyText(char *out, size_t size, StringView text) {
                size_t n = text.size() < size - 1 ? text.size() : size - 1;
                if (n < text.size())
                        while (n > 0 && (static_cast<uint8_t>(text[n]) & 0xc0u) == 0x80u) --n;
                std::memcpy(out, text.data(), n);
                out[n] = '\0';
                return;
        }

        uint16_t column(uint32_t x) {
                return static_cast<uint16_t>(x & ~uint32_t(GuiStyle::Column - 1));
        }

        uint16_t columnUp(uint32_t x) {
                return static_cast<uint16_t>((x + GuiStyle::Column - 1) & ~uint32_t(GuiStyle::Column - 1));
        }

} // namespace

void GuiStyle::drawArrow(Painter &painter, const Rect &rect, Arrow way, uint32_t color) {
        // Its pixels u × u (the UI scale's text factor, devplan/uiscale.md).
        const int  u = UiScale::textWhole();
        const int  cx = rect.x + rect.width / 2, cy = rect.y + rect.height / 2;
        const bool vertical = way == Arrow::Up || way == Arrow::Down;
        Rect       rows[4];
        for (int i = 0; i < 4; ++i) {
                const int half = way == Arrow::Up || way == Arrow::Left ? i : 3 - i; // the row's half width
                rows[i] = vertical ? Rect{uint16_t(cx - half * u - u / 2), uint16_t(cy + (i - 2) * u),
                                          uint16_t((2 * half + 1) * u), uint16_t(u)}
                                   : Rect{uint16_t(cx + (i - 2) * u), uint16_t(cy - half * u - u / 2), uint16_t(u),
                                          uint16_t((2 * half + 1) * u)};
        }
        (void)painter.fill(Span<const Rect>(rows), color);
        return;
}

// ---- Widget

Widget::Widget(Widget *parent) : _parent(parent) {
        if (parent != nullptr) parent->add(this);
}

Widget::~Widget() {
        GuiWindow *w = window();
        if (w != nullptr && static_cast<Widget *>(w) != this) w->forget(this);
        while (_first != nullptr) {
                Widget *child = _first;
                remove(child);
                child->_parent = nullptr;
                if (child->_owned) {
                        child->~Widget();
                        Memory::free(child);
                }
        }
        if (_parent != nullptr) _parent->remove(this);
        if (_ownFont != nullptr) {
                _ownFont->~OwnFont();
                Memory::free(_ownFont);
        }
}

Font Widget::font() const {
        return _ownFont != nullptr && _ownFont->font.isValid() ? _ownFont->font : GuiStyle::font(fontRole());
}

FontName Widget::fontName() const {
        return _ownFont != nullptr ? _ownFont->name : FontName();
}

StringView Widget::fontText() const {
        return _ownFont != nullptr ? StringView(_ownFont->text) : StringView();
}

Error Widget::setFont(StringView name) {
        if (name.isEmpty()) {
                if (_ownFont == nullptr) return Error::Ok;
                _ownFont->~OwnFont();
                Memory::free(_ownFont);
                _ownFont = nullptr;
        } else {
                auto [parsed, err] = FontName::parse(name);
                if (err.isError()) return Error::Invalid;
                auto [font, ferr] = SystemFonts::library().open(parsed);
                if (ferr.isError()) return ferr;
                if (_ownFont == nullptr) {
                        void *memory = Memory::alloc(MemSpace::Psram, sizeof(OwnFont));
                        if (memory == nullptr) return Error::NoMem;
                        _ownFont = ::new (memory) OwnFont();
                }
                _ownFont->name = parsed;
                _ownFont->font = font;
                (void)parsed.format(_ownFont->text, sizeof(_ownFont->text));
        }
        // The window's layouts again: this one's hint changed.
        GuiWindow *w = window();
        if (w != nullptr) static_cast<Widget *>(w)->restyle();
        return Error::Ok;
}

void Widget::restyle() {
        restyleTree();
        return;
}

void Widget::restyleTree() {
        if (_ownFont != nullptr) {
                auto [font, err] = SystemFonts::library().open(_ownFont->name);
                if (err.isOk()) _ownFont->font = font;
        }
        styleChanged();
        resized(); // its children laid out again at its size, before they lay out theirs
        for (Widget *child = _first; child != nullptr; child = child->_next) child->restyleTree();
        update();
        return;
}

void Widget::destroy() {
        Widget *parent = _parent;
        if (parent != nullptr) parent->update();
        if (_owned) {
                this->~Widget();
                Memory::free(this);
        }
        return;
}

void Widget::add(Widget *child) {
        if (_last != nullptr) {
                _last->_next = child;
        } else {
                _first = child;
        }
        _last = child;
        child->_next = nullptr;
        return;
}

void Widget::remove(Widget *child) {
        Widget *prev = nullptr;
        for (Widget *w = _first; w != nullptr; prev = w, w = w->_next) {
                if (w != child) continue;
                if (prev != nullptr) {
                        prev->_next = w->_next;
                } else {
                        _first = w->_next;
                }
                if (_last == w) _last = prev;
                w->_next = nullptr;
                return;
        }
        return;
}

GuiWindow *Widget::window() const {
        const Widget *w = this;
        while (w->_parent != nullptr) w = w->_parent;
        return w->_window;
}

// devplan/widget-coordinates.md: its children are in its own coordinates, so a move takes them
// along without touching them.
void Widget::setGeometry(const Rect &rect) {
        if (rect == _rect) return;
        update(); // where it was
        const bool sized = rect.width != _rect.width || rect.height != _rect.height;
        _rect = rect;
        update();
        if (sized) resized(); // laid out again, children and all
        return;
}

Point Widget::pos() const {
        const Point at{_rect.x, _rect.y};
        return _parent != nullptr ? at + _parent->childOffset(*this) : at;
}

Point Widget::mapTo(const Widget *ancestor, Point p) const {
        for (const Widget *w = this; w != nullptr && w != ancestor; w = w->_parent) p = w->mapToParent(p);
        return p;
}

Point Widget::mapFrom(const Widget *ancestor, Point p) const {
        // Down from the ancestor: its own coordinates less each widget's place on the way.
        for (const Widget *w = this; w != nullptr && w != ancestor; w = w->_parent) p = p - w->pos();
        return p;
}

Point Widget::mapToGlobal(Point p) const {
        const GuiWindow *w = window();
        const Rect       s = w != nullptr ? w->screenRect() : Rect{};
        return mapToWindow(p) + Point{s.x, s.y};
}

Point Widget::mapFromGlobal(Point p) const {
        const GuiWindow *w = window();
        const Rect       s = w != nullptr ? w->screenRect() : Rect{};
        return mapFromWindow(p - Point{s.x, s.y});
}

Rect Widget::shownInWindow(const Rect &area, bool evenHidden) const {
        if (area.isEmpty() || (!evenHidden && !_visible)) return Rect{};
        SignedRect r(area);
        for (const Widget *w = this; w->_parent != nullptr; w = w->_parent) {
                const Widget *p = w->_parent;
                if (!p->_visible) return Rect{};
                r = r.translated(w->pos());
                Rect clip;
                if (p->childClip(*w, clip)) r = r.intersected(SignedRect(clip));
                if (r.isEmpty()) return Rect{};
        }
        // The root's geometry is in the window: cut to it.
        const Widget *root = this;
        while (root->_parent != nullptr) root = root->_parent;
        r = r.translated(Point{root->_rect.x, root->_rect.y});
        return r.intersected(SignedRect(root->_rect)).clipped();
}

Rect Widget::visibleRect() const {
        return visibleRect(rect());
}

Rect Widget::visibleRect(const Rect &area) const {
        return window() != nullptr ? shownInWindow(area, false) : Rect{};
}

void Widget::setVisible(bool visible) {
        if (visible == _visible) return;
        _visible = visible;
        update();
        return;
}

void Widget::setEnabled(bool enabled) {
        if (enabled == _enabled) return;
        _enabled = enabled;
        update();
        return;
}

bool Widget::hasFocus() const {
        const GuiWindow *w = window();
        return w != nullptr && w->focusWidget() == this;
}

void Widget::setFocus() {
        GuiWindow *w = window();
        if (w != nullptr) w->setFocusWidget(this);
        return;
}

void Widget::update() {
        update(rect());
        return;
}

// What it covers, hidden or not (a hidden widget asks for what was under it).
void Widget::update(const Rect &area) {
        GuiWindow *w = window();
        if (w == nullptr) return;
        const Rect shown = shownInWindow(area, true);
        if (!shown.isEmpty()) w->invalidate(shown);
        return;
}

namespace {

        bool hits(const Rect &r, int x, int y) {
                return x >= r.x && y >= r.y && uint32_t(x) < r.right() && uint32_t(y) < r.bottom();
        }

} // namespace

Widget *Widget::widgetAt(int x, int y) {
        // The last child there: drawn after the others, it is over them (a drawer over a page).
        Widget *hit = nullptr;
        Point   at;
        for (Widget *c = _first; c != nullptr; c = c->_next) {
                if (!c->_visible) continue;
                const Point p = c->mapFromParent(Point{x, y});
                if (!hits(c->rect(), p.x, p.y)) continue;
                Rect clip;
                if (childClip(*c, clip) && !hits(clip, x, y)) continue;
                hit = c;
                at = p;
        }
        return hit != nullptr ? hit->widgetAt(at.x, at.y) : this;
}

void Widget::fillOutsideChildren(Painter &painter, const Rect &area, uint32_t rgb) const {
        Region gaps;
        gaps.add(area);
        for (Widget *c = _first; c != nullptr; c = c->_next) {
                if (!c->_visible) continue;
                // What it covers here: its place, inside its clip.
                const Point at = c->pos();
                SignedRect  covered = SignedRect(at.x, at.y, c->_rect.width, c->_rect.height);
                Rect        clip;
                if (childClip(*c, clip)) covered = covered.intersected(SignedRect(clip));
                const Rect cover = covered.intersected(SignedRect(area)).clipped();
                if (cover.isEmpty()) continue;
                Region rest;
                for (const Rect &g : gaps.rects()) {
                        Rect   out[4];
                        size_t k = subtract(g, cover, out);
                        for (size_t i = 0; i < k; ++i) rest.add(out[i]);
                }
                gaps = rest;
        }
        Rect   pieces[Region::MaxRects];
        size_t n = 0;
        for (const Rect &g : gaps.rects()) pieces[n++] = g;
        if (n > 0) (void)painter.fill(Span<const Rect>(pieces, n), rgb);
        return;
}

// ---- Label

Label::Label(Widget *parent, StringView text) : Widget(parent) {
        copyText(_text, sizeof(_text), text);
}

void Label::setText(StringView text) {
        char next[MaxText + 1];
        copyText(next, sizeof(next), text);
        if (std::strcmp(next, _text) == 0) return;
        std::memcpy(_text, next, sizeof(_text));
        update();
        return;
}

void Label::setAlign(Align align) {
        _align = align;
        update();
        return;
}

void Label::setFrame(Bevel::Style style) {
        _frame = style;
        _framed = true;
        update();
        return;
}

void Label::clearFrame() {
        if (!_framed) return;
        _framed = false;
        update();
        return;
}

void Label::setHighlighted(bool highlighted) {
        if (highlighted == _highlighted) return;
        _highlighted = highlighted;
        update();
        return;
}

void Label::setBuddy(Widget *buddy) {
        _buddy = buddy;
        update();
        return;
}

// The text as drawn: with a buddy, its marks taken out.
Mnemonic::Stripped Label::shown(char (&out)[MaxText + 1]) const {
        if (_buddy != nullptr) return Mnemonic::strip(StringView(_text), Span<char>(out, sizeof(out)));
        const size_t n = std::strlen(_text);
        std::memcpy(out, _text, n + 1);
        Mnemonic::Stripped s;
        s.length = n;
        return s;
}

uint32_t Label::mnemonic() const {
        char shownText[MaxText + 1];
        return _buddy != nullptr ? shown(shownText).key : 0;
}

void Label::mnemonicActivated() {
        if (_buddy != nullptr) _buddy->setFocus();
        return;
}

void Label::mousePressed(const WindowManager::MouseEvent &event) {
        if (event.button != PointerEvent::Left || _clicked == nullptr) return;
        // A double click: the same label again in time. One pointer, so one place keeps the last
        // press (not each label: most never listen).
        static const Label *last = nullptr;
        static uint64_t     lastUs = 0;
        const uint64_t      now = System::uptimeUs();
        const bool          twice = last == this && now - lastUs <= uint64_t(WindowManager::DoubleClickMs) * 1000;
        last = twice ? nullptr : this; // a third press starts again
        lastUs = now;
        _clicked(_clickedArg, *this, twice ? 2 : 1); // last: it may destroy this
        return;
}

GuiSize Label::sizeHint() const {
        const uint32_t frame = _framed ? 2u * Bevel::width(_frame) : 0u;
        char           text[MaxText + 1];
        const size_t   n = shown(text).length;
        const uint16_t width = columnUp(font().textWidth(StringView(text, n)) + 2 * GuiStyle::ButtonPad + frame);
        const uint16_t least = _minWidth.toPixelsAcross();
        return GuiSize{width > least ? width : least, buttonHeight()};
}

void Label::paint(Painter &painter) {
        const Rect              &outer = rect();
        const Rect     r = _framed ? Bevel::inside(outer, _frame) : outer;
        const uint32_t           face = painter.palette().color(Role::Face);
        const uint32_t           bg = _highlighted ? painter.palette().color(Role::Highlight) : face;
        const uint32_t           fg = painter.palette().color(_highlighted  ? Role::HighlightText
                                                              : isEnabled() ? Role::FaceText
                                                                            : Role::DisabledText);
        char                     shownText[MaxText + 1];
        const Mnemonic::Stripped m = shown(shownText);
        const StringView         text(shownText, m.length);
        const uint32_t           width = font().textWidth(text);
        uint32_t       x = r.x + GuiStyle::ButtonPad;
        if (_align == Align::Center && width < r.width) x = r.x + (r.width - width) / 2;
        if (_align == Align::Right && width + GuiStyle::ButtonPad < r.width)
                x = r.right() - GuiStyle::ButtonPad - width;
        x = column(x);
        if (x < r.x) x = columnUp(r.x);
        if (_framed) drawBevel(painter, outer, _frame);
        (void)painter.fill(r, face);
        const uint16_t pad = uint16_t(UiScale::pxColumn(4)), u = GuiStyle::unit();
        if (_highlighted && !text.isEmpty() && x >= r.x + pad) {
                // Lit around the text only, as a selected label is.
                const uint32_t right = x + width + pad < r.right() ? x + width + pad : r.right();
                (void)painter.fill(Rect{uint16_t(x - pad), uint16_t(GuiStyle::textTop(r, font(), false) - u),
                                        uint16_t(right - (x - pad)), uint16_t(textHeight() + 2 * u)},
                                   bg);
        }
        if (!text.isEmpty() && x < r.right()) {
                (void)painter.text(static_cast<uint16_t>(x), GuiStyle::textTop(r, font(), false), text, font(), fg, bg,
                                   static_cast<uint16_t>(r.right() - x));
                Mnemonic::draw(painter, static_cast<uint16_t>(x), GuiStyle::textTop(r, font(), false), text, m.at, fg,
                               r.right(), font());
        }
        return;
}

// ---- Button

Button::Button(Widget *parent, StringView text) : Widget(parent) {
        setFocusable(true);
        setTouchTarget(true);
        const Mnemonic::Stripped m = Mnemonic::strip(text, Span<char>(_text, sizeof(_text)));
        _underline = m.at;
        _key = m.key;
}

void Button::setText(StringView text) {
        char                     next[MaxText + 1];
        const Mnemonic::Stripped m = Mnemonic::strip(text, Span<char>(next, sizeof(next)));
        if (std::strcmp(next, _text) == 0 && m.at == _underline) return;
        std::memcpy(_text, next, sizeof(_text));
        _underline = m.at;
        _key = m.key;
        update();
        return;
}

void Button::click() {
        if (!isEnabled()) return;
        if (_clicked != nullptr) {
                _clicked(_clickedArg, *this);
        } else {
                press(0);
        }
        return;
}

void Button::press(uint8_t which) {
        if (_pressed == nullptr) return;
        const Point at = mapToGlobal(Point{0, int32_t(rect().bottom())}); // its bottom-left corner on the screen
        _pressed(_pressedArg, *this, which, static_cast<uint16_t>(at.x), static_cast<uint16_t>(at.y));
        return;
}

void Button::mnemonicActivated() {
        setFocus();
        click();
        return;
}

bool Button::keyPressed(const KeyEvent &event) {
        constexpr uint8_t F10 = HidKey::F1 + 9;
        if (!isEnabled() || event.hasCtrl() || event.hasAlt()) return false;
        if (event.usage == HidKey::Space || event.usage == HidKey::Enter || event.usage == HidKey::KeypadEnter) {
                click();
                return true;
        }
        if (event.usage == HidKey::Application || (event.usage == F10 && event.hasShift())) {
                if (_pressed == nullptr) return false;
                press(PointerEvent::Right);
                return true;
        }
        return false;
}

void Button::setIcon(const Icon *icon) {
        if (icon == _icon) return;
        _icon = icon;
        update();
        return;
}

void Button::setLook(Look look) {
        _look = look;
        update();
        return;
}

void Button::setChecked(bool checked) {
        if (checked == _checked) return;
        _checked = checked;
        update();
        return;
}

GuiSize Button::sizeHint() const {
        const uint32_t icon = _icon != nullptr && _icon->isValid() ? GuiStyle::IconSize + GuiStyle::IconGap : 0;
        if ((_text[0] == '\0' || _textHidden) && icon != 0)
                return GuiSize{columnUp(GuiStyle::IconSize + GuiStyle::ButtonPad), buttonHeight()};
        return GuiSize{columnUp(font().textWidth(StringView(_text)) + 2 * GuiStyle::ButtonPad + icon), buttonHeight()};
}

void Button::setTextShown(bool shown) {
        if (shown != _textHidden) return;
        _textHidden = !shown;
        update();
        return;
}

StringView Button::toolTip() const {
        return _textHidden && _icon != nullptr && _icon->isValid() ? text() : StringView();
}

bool Button::inside(int x, int y) const {
        const Rect &r = rect();
        return x >= r.x && y >= r.y && uint32_t(x) < r.right() && uint32_t(y) < r.bottom();
}

void Button::setCentered(bool centered) {
        _centered = centered;
        update();
        return;
}

void Button::paint(Painter &painter) {
        const WindowPalette &p = painter.palette();
        GuiWindow           *window = this->window();
        const bool           isDefault = window != nullptr && window->defaultButton() == this;
        const uint16_t       u = GuiStyle::unit(); // the outline's and the focus ring's lines
        const Rect r = isDefault ? Rect{uint16_t(rect().x + u), uint16_t(rect().y + u), uint16_t(rect().width - 2 * u),
                                        uint16_t(rect().height - 2 * u)}
                                 : rect();
        const bool           pressed = _down && _over;
        const bool           in = pressed || _checked; // drawn pressed in
        // The edge: raised, or sunk while pressed or checked; a flat button's only under the pointer.
        bool         edged = true;
        Bevel::Style style = in ? Bevel::Style::Sunken : Bevel::Style::Raised;
        if (_look == Look::Flat) {
                edged = in || _over;
                style = in ? Bevel::Style::Status : Bevel::Style::Thin;
        }
        const Rect     face = edged ? Bevel::inside(r, style) : r;
        const uint32_t bg = _checked && !pressed ? p.color(Role::FaceLight) : p.color(Role::Face);
        const uint32_t fg = isEnabled() ? p.color(Role::FaceText) : p.color(Role::DisabledText);
        if (isDefault) {
                // The default button's dark outline, around its bevel.
                Rect outline[4];
                GuiStyle::ring(rect(), u, outline);
                (void)painter.fill(Span<const Rect>(outline), p.color(Role::FaceDark));
        }
        if (edged) drawBevel(painter, r, style);
        (void)painter.fill(face, bg);
        if (hasFocus() && window != nullptr && window->isActive() && r.width > 4 * u && r.height > 4 * u) {
                // The focus: a ring in the highlight's color where the bevel's inner line is (its
                // outer edge without one), outside the text's rows, so it never crosses the text.
                const uint16_t inset = edged && Bevel::width(style) >= 2 * u ? u : 0;
                const Rect     f{uint16_t(r.x + inset), uint16_t(r.y + inset), uint16_t(r.width - 2 * inset),
                             uint16_t(r.height - 2 * inset)};
                Rect           ring[4];
                GuiStyle::ring(f, u, ring);
                (void)painter.fill(Span<const Rect>(ring), p.color(Role::Highlight));
        }
        // From the button's own edge, as sizeHint() counts: a default button's outline takes a pixel,
        // which rounded up to the next column clipped its text's end.
        uint16_t       x = columnUp(rect().x + GuiStyle::ButtonPad);
        const uint16_t ix = columnUp(r.x + GuiStyle::ButtonPad / 2); // the icon's column
        // Room for the icon where it goes (not where text would: a tool button on an odd column).
        const bool iconShown = _icon != nullptr && _icon->isValid() && _icon->width <= GuiStyle::IconSize &&
                               _icon->height <= GuiStyle::IconSize && ix + _icon->width <= r.right();
        if (iconShown) {
                // The icon first, a pixel lower pressed in as the text, then the text after a gap.
                const uint16_t iy =
                        static_cast<uint16_t>(GuiStyle::textTop(r, font(), in) + (textHeight() - _icon->height) / 2);
                (void)painter.image(ix, iy, *_icon, bg);
                x = columnUp(ix + _icon->width + GuiStyle::IconGap);
        }
        const uint32_t textWidth = font().textWidth(StringView(_text));
        if (_centered && _icon == nullptr && textWidth + 2 * GuiStyle::ButtonPad < r.width)
                x = column(r.x + (r.width - textWidth) / 2);
        if (_text[0] != '\0' && !(_textHidden && iconShown) && x + GuiStyle::ButtonPad / 2 < r.right()) {
                // Cut to the room, with the pad at the right kept; a pixel lower pressed in.
                const uint32_t room = r.right() - x - GuiStyle::ButtonPad / 2;
                (void)painter.text(x, GuiStyle::textTop(r, font(), in), StringView(_text), font(), fg, bg,
                                   static_cast<uint16_t>(room));
                Mnemonic::draw(painter, x, GuiStyle::textTop(r, font(), in), StringView(_text), _underline, fg,
                               x + room, font());
        }
        return;
}

void Button::mousePressed(const WindowManager::MouseEvent &event) {
        if (!isEnabled()) return;
        if (event.button == PointerEvent::Left) {
                _down = true;
                _over = true;
                update();
        }
        if (_pressed != nullptr) {
                const Point at = mapToGlobal(Point{event.x, event.y});
                _pressed(_pressedArg, *this, event.button, static_cast<uint16_t>(at.x), static_cast<uint16_t>(at.y));
        }
        return;
}

void Button::mouseReleased(const WindowManager::MouseEvent &event) {
        if (event.button != PointerEvent::Left || !_down) return;
        _down = false;
        const bool over = inside(event.x, event.y);
        _over = over;
        update();
        if (over && isEnabled() && _clicked != nullptr) _clicked(_clickedArg, *this);
        return;
}

void Button::mouseMoved(const WindowManager::MouseEvent &event) {
        const bool over = inside(event.x, event.y);
        if (over == _over) return;
        _over = over;
        update();
        return;
}

void Button::mouseLeft() {
        if (!_over && !_down) return;
        _over = false;
        _down = false;
        update();
        return;
}

// ---- CheckBox

namespace {

        constexpr UiScale::Px CheckGap{6}; // the box to the text

        // The tick, a row each of its 7 × 7 (Windows 95's): the first pixel and the run.
        constexpr uint8_t Tick[7][2] = {{6, 1}, {5, 2}, {0, 1}, {0, 2}, {0, 5}, {1, 3}, {2, 1}};
        constexpr uint8_t TickMore[7][2] = {{0, 0}, {0, 0}, {4, 3}, {3, 3}, {0, 0}, {0, 0}, {0, 0}};

} // namespace

CheckBox::CheckBox(Widget *parent, StringView text) : Widget(parent) {
        setFocusable(true);
        setTouchTarget(true);
        setText(text);
}

void CheckBox::setText(StringView text) {
        char                     next[MaxText + 1];
        const Mnemonic::Stripped m = Mnemonic::strip(text, Span<char>(next, sizeof(next)));
        std::memcpy(_text, next, sizeof(_text));
        _underline = m.at;
        _key = m.key;
        update();
        return;
}

void CheckBox::setChecked(bool checked) {
        if (checked == _checked) return;
        _checked = checked;
        update();
        return;
}

void CheckBox::setHighlighted(bool highlighted) {
        if (highlighted == _highlighted) return;
        _highlighted = highlighted;
        update();
        return;
}

void CheckBox::toggle() {
        if (!isEnabled()) return;
        setChecked(!_checked);
        if (_toggled != nullptr) _toggled(_toggledArg, *this);
        return;
}

GuiSize CheckBox::sizeHint() const {
        return GuiSize{columnUp(BoxSide + CheckGap + font().textWidth(StringView(_text)) + GuiStyle::Column),
                       buttonHeight()};
}

void CheckBox::paint(Painter &painter) {
        const WindowPalette &p = painter.palette();
        const Rect          &r = rect();
        const uint32_t       face = p.color(Role::Face);
        (void)painter.fill(r, face);
        // The box: a field's bevel around white (the face when disabled), the tick in the text's colour.
        const Rect box{r.x, uint16_t(r.y + (r.height > BoxSide ? (r.height - BoxSide) / 2 : 0)), BoxSide, BoxSide};
        drawBevel(painter, box, Bevel::Style::Field);
        const Rect     in = Bevel::inside(box, Bevel::Style::Field);
        const uint32_t fg = p.color(isEnabled() ? Role::FaceText : Role::DisabledText);
        (void)painter.fill(in, isEnabled() ? p.color(Role::FaceHighlight) : face);
        if (_checked) {
                Rect           runs[14];
                size_t         n = 0;
                const uint16_t u = uint16_t(UiScale::textWhole()); // its pixels u × u
                for (uint16_t row = 0; row < 7; ++row) {
                        const uint16_t y = uint16_t(in.y + u * (1 + row));
                        runs[n++] = Rect{uint16_t(in.x + u * (1 + Tick[row][0])), y, uint16_t(u * Tick[row][1]), u};
                        if (TickMore[row][1] != 0)
                                runs[n++] = Rect{uint16_t(in.x + u * (1 + TickMore[row][0])), y,
                                                 uint16_t(u * TickMore[row][1]), u};
                }
                (void)painter.fill(Span<const Rect>(runs, n), fg);
        }
        const uint16_t x = columnUp(r.x + BoxSide + CheckGap);
        if (_text[0] == '\0' || x >= r.right()) return;
        const uint16_t   top = GuiStyle::textTop(r, font(), false);
        const StringView text(_text);
        const uint32_t   width = font().textWidth(text);
        const uint16_t   room = uint16_t(r.right() - x);
        const uint32_t   textBg = _highlighted ? p.color(Role::Highlight) : face;
        const uint32_t   textFg = _highlighted ? p.color(Role::HighlightText) : fg;
        const uint16_t   pad = uint16_t(UiScale::pxColumn(4)), lu = GuiStyle::unit();
        if (_highlighted && x >= r.x + pad) {
                const uint32_t right = x + width + pad < r.right() ? x + width + pad : r.right();
                (void)painter.fill(Rect{uint16_t(x - pad), uint16_t(top - lu), uint16_t(right - (x - pad)),
                                        uint16_t(textHeight() + 2 * lu)},
                                   textBg);
        }
        (void)painter.text(x, top, text, font(), textFg, textBg, room);
        Mnemonic::draw(painter, x, top, text, _underline, textFg, r.right(), font());
        GuiWindow *window = this->window();
        const uint16_t around = uint16_t(UiScale::px(2));
        if (hasFocus() && window != nullptr && window->isActive() && top > r.y && x >= r.x + around) {
                // The focus: a ring around the text, outside its rows.
                const uint16_t w = uint16_t((width < room ? width : room) + 2 * around);
                const Rect     f{uint16_t(x - around), uint16_t(top - lu), w, uint16_t(textHeight() + 2 * lu)};
                Rect           ring[4];
                GuiStyle::ring(f, lu, ring);
                (void)painter.fill(Span<const Rect>(ring), p.color(Role::Highlight));
        }
        return;
}

void CheckBox::mousePressed(const WindowManager::MouseEvent &event) {
        if (event.button != PointerEvent::Left || !isEnabled()) return;
        _down = true;
        setFocus();
        return;
}

void CheckBox::mouseReleased(const WindowManager::MouseEvent &event) {
        if (event.button != PointerEvent::Left || !_down) return;
        _down = false;
        const Rect &r = rect();
        if (event.x >= r.x && event.y >= r.y && uint32_t(event.x) < r.right() && uint32_t(event.y) < r.bottom())
                toggle();
        return;
}

bool CheckBox::keyPressed(const KeyEvent &event) {
        if (!isEnabled() || event.hasCtrl() || event.hasAlt() || event.usage != HidKey::Space) return false;
        toggle();
        return true;
}

void CheckBox::mnemonicActivated() {
        setFocus();
        toggle();
        return;
}

// ---- BoxLayout

BoxLayout::BoxLayout(Widget *parent, Direction direction) : Widget(parent), _direction(direction) {}

uint16_t BoxLayout::margin(size_t i) const {
        return i % 2 == 0 ? _margins[i].toPixelsAcross() : _margins[i].toPixels();
}

uint16_t BoxLayout::spacingPixels() const {
        return _direction == Direction::Horizontal ? _spacing.toPixelsAcross() : _spacing.toPixels();
}

void BoxLayout::setSpacing(GuiLength spacing) {
        _spacing = spacing;
        relayout();
        return;
}

void BoxLayout::setMargins(GuiLength left, GuiLength top, GuiLength right, GuiLength bottom) {
        _margins[0] = left;
        _margins[1] = top;
        _margins[2] = right;
        _margins[3] = bottom;
        relayout();
        return;
}

void BoxLayout::setFrame(Bevel::Style style) {
        _frame = style;
        _framed = true;
        update();
        return;
}

GuiSize BoxLayout::sizeHint() const {
        GuiSize size;
        size_t  n = 0;
        for (Widget *c = firstChild(); c != nullptr; c = c->next()) {
                if (!c->isVisible()) continue;
                const GuiSize h = c->sizeHint();
                if (_direction == Direction::Horizontal) {
                        size.width = static_cast<uint16_t>(size.width + h.width);
                        if (h.height > size.height) size.height = h.height;
                } else {
                        size.height = static_cast<uint16_t>(size.height + h.height);
                        if (h.width > size.width) size.width = h.width;
                }
                ++n;
        }
        const uint32_t gaps = n > 1 ? uint32_t(spacingPixels()) * (n - 1) : 0;
        if (_direction == Direction::Horizontal) {
                size.width = static_cast<uint16_t>(size.width + gaps);
        } else {
                size.height = static_cast<uint16_t>(size.height + gaps);
        }
        size.width = static_cast<uint16_t>(size.width + margin(0) + margin(2));
        size.height = static_cast<uint16_t>(size.height + margin(1) + margin(3));
        return size;
}

void BoxLayout::setDirection(Direction direction) {
        if (direction == _direction) return;
        _direction = direction;
        relayout();
        update();
        return;
}

void BoxLayout::relayout() {
        const Rect      &g = rect();
        const uint16_t   ml = margin(0), mt = margin(1), mr = margin(2), mb = margin(3);
        const Rect       r = g.width > ml + mr && g.height > mt + mb
                                     ? Rect{uint16_t(g.x + ml), uint16_t(g.y + mt), uint16_t(g.width - ml - mr),
                                      uint16_t(g.height - mt - mb)}
                                     : Rect{g.x, g.y, 0, 0};
        LineLayout::Item items[MaxItems];
        Widget          *widgets[MaxItems];
        size_t           n = 0;
        const bool       across = _direction == Direction::Horizontal;
        for (Widget *c = firstChild(); c != nullptr && n < MaxItems; c = c->next()) {
                if (!c->isVisible()) continue;
                const GuiSize h = c->sizeHint();
                // Down: its height at the width it gets (wrapped text, a form's help), not at its
                // hint's width, as a dialog asks.
                items[n].hint = across ? h.width : r.width > 0 ? c->heightForWidth(r.width) : h.height;
                items[n].most = across ? c->maximumWidth() : UINT16_MAX;
                items[n].stretch = c->stretch();
                widgets[n++] = c;
        }
        uint16_t pos[MaxItems], size[MaxItems];
        LineLayout::arrange(Span<const LineLayout::Item>(items, n), across ? r.width : r.height, spacingPixels(),
                            across ? GuiStyle::Column : 1, Span<uint16_t>(pos, n), Span<uint16_t>(size, n));
        for (size_t i = 0; i < n; ++i) {
                const Rect c = across ? Rect{uint16_t(r.x + pos[i]), r.y, size[i], r.height}
                                      : Rect{r.x, uint16_t(r.y + pos[i]), r.width, size[i]};
                widgets[i]->setGeometry(c); // a child that moves asks for its old and new places
        }
        return;
}

void BoxLayout::resized() {
        relayout();
        return;
}

void BoxLayout::paint(Painter &painter) {
        // Its frame, in the margins; the gaps: what's inside it less its visible children's.
        if (_framed) drawBevel(painter, rect(), _frame);
        fillOutsideChildren(painter, _framed ? Bevel::inside(rect(), _frame) : rect(),
                            painter.palette().color(Role::Face));
        return;
}

BMDS_NAMESPACE_END
