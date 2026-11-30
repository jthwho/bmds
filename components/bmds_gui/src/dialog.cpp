/**
 * @file      dialog.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * A window asking something (devplan/filebrowser.md §4e).
 */

#include <bmds/dialog.h>
#include <bmds/bitmapfont.h>
#include <bmds/furniturelayout.h>
#include <bmds/guiapplication.h>
#include <bmds/uiscale.h>

BMDS_NAMESPACE_BEGIN

namespace {

        using Role = WindowPalette::Role;

        constexpr UiScale::Px Gap{12}; // the content from the buttons
        constexpr uint8_t  Decorations = WindowFrame::Border | WindowFrame::TitleBar | WindowFrame::CloseButton;
        constexpr UiScale::Px Spacing{8}; // between the content's rows

        GuiWindow::Config configFor() {
                GuiWindow::Config c;
                c.decorations = Decorations;
                c.level = WindowManager::Level::Above;
                c.kind = "dialog";
                return c;
        }

        uint16_t textWidthOf(const Button &b) {
                return static_cast<uint16_t>(b.font().textWidth(b.text()));
        }

} // namespace

// The content's size as asked: logical pixels unless said (GuiLength, devplan/uiscale.md).
Dialog::Dialog(GuiApplication &app, StringView title, GuiLength width, GuiLength height)
    : GuiWindow(app, configFor()), _width(static_cast<uint16_t>((width.toPixelsAcross() + 3u) & ~3u)),
      _height(height.toPixels()) {
        size_t n = title.size() < WindowManager::MaxTitle ? title.size() : WindowManager::MaxTitle;
        while (n > 0 && n < title.size() && (uint8_t(title[n]) & 0xc0) == 0x80) --n;
        setTitle(title.left(n)); // the window's: setTitle() changes it, open or not
        _content = Widget::create<BoxLayout>(this, BoxLayout::Direction::Vertical);
        if (_content != nullptr) _content->setSpacing(Spacing);
}

Button *Dialog::addButton(StringView text, int result) {
        if (_count == MaxButtons) return nullptr;
        auto *b = Widget::create<Button>(this, text);
        if (b == nullptr) return nullptr;
        b->setClicked(clicked, this);
        b->setCentered(true);
        _buttons[_count] = b;
        _results[_count++] = result;
        if (_count == 1) {
                setDefaultButton(b);
                setFocusWidget(b);
        }
        resized();
        return b;
}

int Dialog::cancelResult() const {
        if (_cancelSet || _count == 0) return _cancel;
        return _results[_count - 1];
}

Error Dialog::open() {
        uint16_t widths[MaxButtons];
        for (size_t i = 0; i < _count; ++i) widths[i] = textWidthOf(*_buttons[i]);
        const uint16_t row = ButtonRow::width(Span<const uint16_t>(widths, _count));
        const Rect     area = application().windowManager().workArea();
        // The content area as asked, its height grown to what the rows take at its width (more lines than
        // the caller measured, or text wrapping at it): never cut off at the bottom, though never past the
        // work area. The width stays the caller's: wrapping text would otherwise ask for its unwrapped width.
        const uint16_t buttons = static_cast<uint16_t>(_count > 0 ? Gap + buttonHeight() : 0);
        const uint16_t frameHeight =
                static_cast<uint16_t>(WindowFrame::outerHeight(0, Decorations) + 2 * Margin + buttons + heading());
        uint32_t wanted = 0;
        size_t   rows = 0;
        for (Widget *c = _content != nullptr ? _content->firstChild() : nullptr; c != nullptr; c = c->next()) {
                if (!c->isVisible()) continue;
                wanted += c->heightForWidth(_width) + (rows++ > 0 ? Spacing : 0);
        }
        uint16_t contentHeight =
                wanted > _height ? static_cast<uint16_t>(wanted < UINT16_MAX ? wanted : UINT16_MAX) : _height;
        if (area.height > frameHeight && contentHeight > area.height - frameHeight)
                contentHeight = static_cast<uint16_t>(area.height - frameHeight);
        uint16_t clientWidth = static_cast<uint16_t>(_width + 2 * Margin);
        if (clientWidth < row + 2 * Margin) clientWidth = static_cast<uint16_t>(row + 2 * Margin);
        clientWidth = static_cast<uint16_t>((clientWidth + 3u) & ~3u);
        const uint16_t clientHeight = static_cast<uint16_t>(Margin + heading() + contentHeight + buttons + Margin);
        const uint16_t width = WindowFrame::outerWidth(clientWidth, Decorations);
        const uint16_t height = WindowFrame::outerHeight(clientHeight, Decorations);
        const Rect     at{uint16_t((area.x + (area.width > width ? (area.width - width) / 2 : 0)) & ~3u),
                      uint16_t(area.y + (area.height > height ? (area.height - height) / 2 : 0)), width, height};
        _finishedOnce = false;
        const Error err = show(at);
        if (err.isOk()) activate();
        return err;
}

// In tablet mode a dialog is a sheet without a title bar (the window manager's, devplan/tablet-shell.md
// §4.2): its title a row at its top instead.
uint16_t Dialog::heading() const {
        return application().windowManager().isTablet() ? uint16_t(buttonHeight() + Gap / 2) : 0;
}

void Dialog::screenChanged() {
        resized();
        return;
}

void Dialog::resized() {
        const Rect &g = rect();
        if (g.width < 2 * Margin || g.height < 2 * Margin) return;
        const uint16_t top = uint16_t(Margin + heading()); // the content's
        const uint16_t buttonsTop =
                static_cast<uint16_t>(g.height > Margin + buttonHeight() ? g.height - Margin - buttonHeight() : 0);
        const uint16_t contentBottom =
                _count > 0 && buttonsTop > Gap ? uint16_t(buttonsTop - Gap) : uint16_t(g.height - Margin);
        if (_content != nullptr)
                _content->setGeometry(Rect{Margin, top, uint16_t(g.width - 2 * Margin),
                                           uint16_t(contentBottom > top ? contentBottom - top : 0)});
        uint16_t widths[MaxButtons];
        Rect     places[MaxButtons];
        for (size_t i = 0; i < _count; ++i) widths[i] = textWidthOf(*_buttons[i]);
        ButtonRow::place(Span<const uint16_t>(widths, _count), uint16_t(g.width - Margin), buttonsTop, buttonHeight(),
                         Span<Rect>(places, _count));
        for (size_t i = 0; i < _count; ++i) _buttons[i]->setGeometry(places[i]);
        update();
        return;
}

void Dialog::finish(int result) {
        if (_finishedOnce) return;
        _finishedOnce = true;
        close();
        if (_finished != nullptr) _finished(_finishedArg, *this, result);
        return;
}

void Dialog::clicked(void *arg, Button &button) {
        auto *self = static_cast<Dialog *>(arg);
        for (size_t i = 0; i < self->_count; ++i)
                if (self->_buttons[i] == &button) self->finish(self->_results[i]);
        return;
}

void Dialog::closedByManager() {
        finish(cancelResult()); // the close box
        return;
}

// Escape cancels; Left and Right move between the buttons (Tab and Enter are the window's).
bool Dialog::keyPressed(const KeyEvent &event) {
        if (event.usage == HidKey::Escape) {
                finish(cancelResult());
                return true;
        }
        if (event.usage == HidKey::Left || event.usage == HidKey::Right) {
                for (size_t i = 0; i < _count; ++i)
                        if (focusWidget() == _buttons[i]) {
                                const size_t next = (i + (event.usage == HidKey::Right ? 1 : _count - 1)) % _count;
                                setFocusWidget(_buttons[next]);
                                return true;
                        }
        }
        return false;
}

void Dialog::paint(Painter &painter) {
        const WindowPalette &p = painter.palette();
        (void)painter.fill(rect(), p.color(Role::Face));
        // A sheet's title (no title bar shows it).
        if (const uint16_t h = heading(); h != 0 && rect().width > 2 * Margin) {
                const uint16_t room = uint16_t(rect().width - 2 * Margin);
                (void)painter.text(Margin, GuiStyle::textTop(Rect{Margin, Margin, room, buttonHeight()}, font()),
                                   title(), font(), p.color(Role::FaceText), p.color(Role::Face), room);
        }
        return;
}

BMDS_NAMESPACE_END
