/**
 * @file      keyboardapp.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * /bin/keyboard, the on-screen keyboard (devplan/tablet.md §5): the input method. Shown when a
 * text field takes the focus with no keyboard attached, hidden when it loses it or by its Hide
 * key; across the work area, at its bottom (its top when the field would be under it). Its
 * window is never focused, so the keys it types go to the field. It runs until stopped.
 * `keyboard -a`: shown with a keyboard attached too. Its command line is an interface once
 * shipped: append only.
 */

#include <cstring>
#include <new>
#include <bmds/bevel.h>
#include <bmds/builtinprograms.h>
#include <bmds/fdtable.h>
#include <bmds/guiapplication.h>
#include <bmds/guiwindow.h>
#include <bmds/inputevent.h>
#include <bmds/memory.h>
#include <bmds/system.h>
#include <bmds/uiscale.h>
#include <bmds/widget.h>
#include "keyboardlayouts.h"

BMDS_NAMESPACE_BEGIN

namespace {

        using KeyboardLayouts::Action;
        using KeyboardLayouts::Key;
        using KeyboardLayouts::Page;

        constexpr uint32_t ShowPressedMs = 120;    // a tapped key shows pressed this long
        constexpr uint32_t DoubleShiftUs = 400000; // Shift tapped twice within it: Caps Lock
        constexpr uint32_t RepeatDelayMs = 500;    // a held key starts repeating after this
        constexpr uint32_t RepeatMs = 60;          // and then repeats this often

        // A key that repeats while held: Backspace and the arrows.
        bool repeats(const Key &key) {
                return key.action == Action::Key && key.usage != HidKey::Enter && key.usage != HidKey::Escape &&
                       key.usage != HidKey::Tab;
        }

        void say(const BuiltinProgram::Context &context, const char *text) {
                FileHandle *err = context.fds != nullptr ? context.fds->handle(FdTable::Stderr) : nullptr;
                if (err != nullptr)
                        (void)err->write(ByteSpan(reinterpret_cast<const uint8_t *>(text), std::strlen(text)),
                                         WaitForever);
                return;
        }

        GuiWindow::Config windowConfig() {
                GuiWindow::Config c;
                c.title = "Keyboard";
                c.decorations = WindowFrame::None;
                c.level = WindowManager::Level::Notification; // above the panel, never focused
                c.focusable = false;
                c.focusOnPress = false;
                c.kind = "keyboard";
                return c;
        }

        class KeyboardWindow final : public GuiWindow {
                public:
                        KeyboardWindow(GuiApplication &app, bool always)
                            : GuiWindow(app, windowConfig()), _always(always) {
                                setTouchTarget(true);
                                (void)setTouchWidget(*this, true); // fingers as contacts (tablet.md §6)
                        }

                        /** @brief The input method's news: shown, moved or hidden for the text focus. */
                        static void focusEntry(void *arg) {
                                static_cast<KeyboardWindow *>(arg)->place();
                                return;
                        }

                        void paint(Painter &painter) override;
                        void mousePressed(const WindowManager::MouseEvent &event) override;
                        void mouseReleased(const WindowManager::MouseEvent &event) override;
                        void mouseMoved(const WindowManager::MouseEvent &event) override;
                        void mouseLeft() override;
                        void touchEvent(const WindowManager::TouchEvent &event) override;

                protected:
                        void screenChanged() override { place(); }
                        void resized() override {
                                GuiWindow::resized();
                                layOut();
                        }

                private:
                        void        place();
                        void        layOut();
                        int         keyAt(int x, int y) const;
                        void        activate(const Key &key);
                        void        light(int index, uint32_t ms);
                        static void unlightEntry(void *arg);
                        const Page &page() const { return KeyboardLayouts::us(_page); }
                        uint16_t    rowHeight(const Rect &work) const;

                        Rect        _rects[KeyboardLayouts::MaxKeys];
                        const Key  *_keys[KeyboardLayouts::MaxKeys] = {};
                        size_t      _count = 0;
                        uint8_t     _page = KeyboardLayouts::Letters;
                        bool        _shift = false;
                        bool        _caps = false;
                        bool        _ctrl = false;
                        uint64_t    _shiftUs = 0;
                        int         _lit = -1;
                        int         _unlitTimer = -1;
                        int         _repeatTimer = -1;
                        int         _repeatKey = -1;    // the held key that repeats
                        uint8_t     _repeatContact = 0; // and the contact holding it
                        bool        _repeating = false; // past the delay
                        static void repeatEntry(void *arg);
                        void        stopRepeat();
                        uint8_t     _dismissed = 0;  // Hide: the window whose field it was hidden for
                        bool        _always = false; // -a: shown with a keyboard attached too
        };

        // A row's height: a fingertip's (44 logical pixels) where there is room, else what keeps
        // the keyboard within 45 % of the work area's height.
        uint16_t KeyboardWindow::rowHeight(const Rect &work) const {
                const int finger = UiScale::px(44);
                const int room = work.height * 45 / 100 / int(page().rowCount);
                return uint16_t(finger < room ? finger : room);
        }

        void KeyboardWindow::place() {
                GuiApplication                &app = application();
                const WindowManager::TextFocus f = app.textFocus();
                if (f.window == 0 || f.window != _dismissed) _dismissed = 0;
                if (f.window == 0 || (f.keyboards != 0 && !_always) || _dismissed != 0) {
                        stopRepeat();
                        if (isShown()) close();
                        // Shown again as new: letters, no Shift.
                        _page = KeyboardLayouts::Letters;
                        _shift = _caps = _ctrl = false;
                        _lit = -1;
                        return;
                }
                const Rect     work = app.windowManager().workArea();
                const uint16_t height = uint16_t(rowHeight(work) * page().rowCount + 2 * GuiStyle::unit());
                const uint16_t width = uint16_t(work.width & ~3u);
                // At the bottom, unless the field would be under it and fits above it at the top.
                uint16_t y = uint16_t(work.bottom() - height);
                if (f.field.bottom() > y && f.field.y >= work.y + height) y = work.y;
                const Rect want{uint16_t(work.x & ~3u), y, width, height};
                if (isShown()) {
                        auto [client, err] = app.windowManager().clientRect(id());
                        if (err.isOk() && client.width == want.width && client.height == want.height) {
                                if (client.x != want.x || client.y != want.y) (void)move(want.x, want.y);
                                return;
                        }
                        close(); // another size: opened again
                }
                (void)show(want);
                return;
        }

        void KeyboardWindow::layOut() {
                const Rect     r = rect();
                const Page    &p = page();
                const uint16_t gap = uint16_t(GuiStyle::unit());
                const uint16_t rows = uint16_t(p.rowCount);
                const uint16_t rowH = rows != 0 ? uint16_t((r.height - 2 * gap) / rows) : 0;
                _count = 0;
                for (size_t ri = 0; ri < p.rowCount; ++ri) {
                        const KeyboardLayouts::Row &row = p.rows[ri];
                        uint32_t                    at = 0; // hundredths of the row, so far
                        for (size_t i = 0; i < row.count && _count < KeyboardLayouts::MaxKeys; ++i) {
                                const Key     &k = row.keys[i];
                                const uint32_t x0 = gap + (r.width - 2u * gap) * at / 100;
                                at += k.width;
                                const uint32_t x1 = gap + (r.width - 2u * gap) * at / 100;
                                if (k.action == Action::Gap) continue;
                                _rects[_count] = Rect{uint16_t(x0 + gap), uint16_t(gap + ri * rowH + gap),
                                                      uint16_t(x1 - x0 - 2 * gap), uint16_t(rowH - 2 * gap)};
                                _keys[_count] = &k;
                                ++_count;
                        }
                }
                if (_lit >= int(_count)) _lit = -1;
                update();
                return;
        }

        void KeyboardWindow::paint(Painter &painter) {
                const WindowPalette &p = painter.palette();
                (void)painter.fill(rect(), p.color(WindowPalette::Role::FaceShadow));
                const Font f = font();
                for (size_t i = 0; i < _count; ++i) {
                        const Key &k = *_keys[i];
                        const bool on =
                                (k.action == Action::Shift && (_shift || _caps)) || (k.action == Action::Ctrl && _ctrl);
                        const bool         lit = int(i) == _lit;
                        const Rect        &r = _rects[i];
                        const Bevel::Style style = lit ? Bevel::Style::Sunken : Bevel::Style::Raised;
                        const Rect         face = Bevel::inside(r, style);
                        const bool         plain = k.action == Action::Text;
                        const uint32_t     bg = on || lit ? p.color(WindowPalette::Role::Highlight)
                                                : plain   ? p.color(WindowPalette::Role::Face)
                                                          : p.color(WindowPalette::Role::FaceLight);
                        const uint32_t     fg = on || lit ? p.color(WindowPalette::Role::HighlightText)
                                                          : p.color(WindowPalette::Role::FaceText);
                        drawBevel(painter, r, style);
                        (void)painter.fill(face, bg);
                        const char *label = (_shift || _caps) && k.shifted != nullptr ? k.shifted : k.label;
                        if (label[0] == ' ' && label[1] == '\0') label = "space";
                        const uint32_t w = f.textWidth(StringView(label));
                        if (w >= face.width) continue;
                        const uint16_t x = uint16_t((face.x + (face.width - w) / 2) & ~uint32_t(GuiStyle::Column - 1));
                        (void)painter.text(x, GuiStyle::textTop(face, f, lit), StringView(label), f, fg, bg,
                                           uint16_t(face.right() - x));
                }
                return;
        }

        int KeyboardWindow::keyAt(int x, int y) const {
                for (size_t i = 0; i < _count; ++i) {
                        const Rect &r = _rects[i];
                        if (x >= r.x && x < int(r.right()) && y >= r.y && y < int(r.bottom())) return int(i);
                }
                // Between keys: the nearest in that row's band.
                int      best = -1;
                uint32_t bestD = UINT32_MAX;
                for (size_t i = 0; i < _count; ++i) {
                        const Rect &r = _rects[i];
                        if (y < r.y - 2 * GuiStyle::unit() || y >= int(r.bottom()) + 2 * GuiStyle::unit()) continue;
                        const int      cx = r.x + r.width / 2;
                        const uint32_t d = uint32_t(x > cx ? x - cx : cx - x);
                        if (d < bestD) {
                                bestD = d;
                                best = int(i);
                        }
                }
                return best;
        }

        void KeyboardWindow::light(int index, uint32_t ms) {
                if (index != _lit) {
                        if (_lit >= 0) invalidate(_rects[_lit]);
                        _lit = index;
                        if (_lit >= 0) invalidate(_rects[_lit]);
                }
                GuiApplication &app = application();
                if (_unlitTimer >= 0) app.stopTimer(_unlitTimer);
                _unlitTimer = -1;
                if (index >= 0 && ms != 0) {
                        auto [id, err] = app.startTimer(ms, false, unlightEntry, this);
                        if (err.isOk()) _unlitTimer = id;
                }
                return;
        }

        void KeyboardWindow::unlightEntry(void *arg) {
                auto *self = static_cast<KeyboardWindow *>(arg);
                self->_unlitTimer = -1;
                self->light(-1, 0);
                return;
        }

        void KeyboardWindow::activate(const Key &key) {
                GuiApplication &app = application();
                const bool      shifted = _shift || _caps;
                switch (key.action) {
                        case Action::Text: {
                                const char *t = shifted && key.shifted != nullptr ? key.shifted : key.text;
                                // Ctrl and a letter: the letter's key with Ctrl (a terminal's Ctrl+C).
                                if (_ctrl && t[0] != '\0' && t[1] == '\0' &&
                                    ((t[0] | 0x20) >= 'a' && (t[0] | 0x20) <= 'z'))
                                        app.typeKey(uint8_t(HidKey::A + ((t[0] | 0x20) - 'a')), KeyEvent::LeftCtrl);
                                else
                                        app.typeText(StringView(t));
                                if (_shift && !_caps) _shift = false;
                                _ctrl = false;
                                break;
                        }
                        case Action::Key:
                                app.typeKey(key.usage, uint8_t((_ctrl ? KeyEvent::LeftCtrl : 0) |
                                                               (_shift ? KeyEvent::LeftShift : 0)));
                                if (_shift && !_caps) _shift = false;
                                _ctrl = false;
                                break;
                        case Action::Shift: {
                                const uint64_t now = System::uptimeUs();
                                if (_caps) {
                                        _caps = _shift = false;
                                } else if (_shift && now - _shiftUs < DoubleShiftUs) {
                                        _caps = true;
                                } else {
                                        _shift = !_shift;
                                }
                                _shiftUs = now;
                                break;
                        }
                        case Action::Ctrl: _ctrl = !_ctrl; break;
                        case Action::Page:
                                _page = key.page;
                                _shift = _caps = false;
                                _lit = -1;
                                layOut();
                                break;
                        case Action::Hide: {
                                _dismissed = app.textFocus().window;
                                place();
                                return;
                        }
                        case Action::Gap: break;
                }
                update(); // the shift state shows on every key
                return;
        }

        void KeyboardWindow::mousePressed(const WindowManager::MouseEvent &event) {
                // A finger's tap comes as a press at its lift; a long one as the right button's.
                const int i = keyAt(event.x, event.y);
                if (i < 0) return;
                const Key &key = *_keys[i];
                light(i, event.touch ? ShowPressedMs : 0);
                activate(key);
                return;
        }

        void KeyboardWindow::mouseReleased(const WindowManager::MouseEvent &event) {
                if (!event.touch) light(-1, 0);
                return;
        }

        void KeyboardWindow::mouseMoved(const WindowManager::MouseEvent &event) {
                // A finger going down moves the pointer there first: the key shows pressed at once.
                if (event.touch && event.buttons == 0) light(keyAt(event.x, event.y), 600);
                return;
        }

        void KeyboardWindow::mouseLeft() {
                light(-1, 0);
                return;
        }

        // A finger (devplan/tablet.md §6): its key types as it goes down, shows pressed while it is
        // down, and Backspace and the arrows repeat while it is held. Fingers may overlap.
        void KeyboardWindow::touchEvent(const WindowManager::TouchEvent &event) {
                using Contact = PointerEvent::Contact;
                switch (event.action) {
                        case Contact::Down: {
                                const int i = keyAt(event.x, event.y);
                                if (i < 0) break;
                                const Key &key = *_keys[i];
                                stopRepeat();
                                light(i, 0);
                                activate(key); // may change the page, or hide it
                                if (isShown() && repeats(key) && i < int(_count) && _keys[i] == &key) {
                                        auto [id, err] =
                                                application().startTimer(RepeatDelayMs, false, repeatEntry, this);
                                        if (err.isOk()) {
                                                _repeatTimer = id;
                                                _repeatKey = i;
                                                _repeatContact = event.id;
                                        }
                                }
                                break;
                        }
                        case Contact::Up:
                        case Contact::Cancel:
                                if (event.id == _repeatContact) stopRepeat();
                                if (event.contacts == 0) light(_lit, ShowPressedMs);
                                break;
                        default: break;
                }
                return;
        }

        void KeyboardWindow::stopRepeat() {
                if (_repeatTimer >= 0) application().stopTimer(_repeatTimer);
                _repeatTimer = -1;
                _repeatKey = -1;
                _repeating = false;
                return;
        }

        void KeyboardWindow::repeatEntry(void *arg) {
                auto *self = static_cast<KeyboardWindow *>(arg);
                if (self->_repeatKey < 0 || self->_repeatKey >= int(self->_count)) {
                        self->stopRepeat();
                        return;
                }
                self->activate(*self->_keys[self->_repeatKey]);
                // The delay's one-shot timer ended: every RepeatMs from now on.
                if (!self->_repeating) {
                        self->_repeating = true;
                        auto [id, err] = self->application().startTimer(RepeatMs, true, repeatEntry, self);
                        self->_repeatTimer = err.isOk() ? id : -1;
                }
                return;
        }

        int keyboardMain(const BuiltinProgram::Context &context) {
                void *memory = Memory::alloc(MemSpace::Psram, sizeof(GuiApplication));
                if (memory == nullptr) return 1;
                auto *app = ::new (memory) GuiApplication();
                app->setApplicationName("Keyboard");
                // -a: shown whenever a field has the focus, a keyboard attached or not.
                bool always = false;
                for (size_t i = 1; i < context.args.size(); ++i) {
                        if (StringView(context.args[i]) == StringView("-a")) {
                                always = true;
                        } else {
                                say(context, "usage: keyboard [-a]\n");
                                return 2;
                        }
                }
                int status = 1;
                if (app->connect(0).isError()) {
                        say(context, "keyboard: the window system isn't running ('win start')\n");
                } else if (void *wmem = Memory::alloc(MemSpace::Psram, sizeof(KeyboardWindow)); wmem != nullptr) {
                        auto *window = ::new (wmem) KeyboardWindow(*app, always);
                        Error err;
                        {
                                Mutex::Locker lock(app->lock(), WaitForever);
                                err = app->setInputMethod(KeyboardWindow::focusEntry, window);
                        }
                        if (err.isOk())
                                status = app->exec();
                        else if (err == Error::Busy)
                                say(context, "keyboard: another input method is running\n");
                        else
                                say(context, "keyboard: can't be the input method\n");
                        {
                                Mutex::Locker lock(app->lock(), WaitForever);
                                app->clearInputMethod();
                                window->close();
                                window->~KeyboardWindow();
                        }
                        Memory::free(wmem);
                }
                app->~GuiApplication();
                Memory::free(memory);
                return status;
        }

} // namespace

BMDS_PROGRAM(keyboard, keyboardMain, 8 * 1024)

BMDS_NAMESPACE_END
