/**
 * @file      shadewindow.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * Tablet mode's pull-down shade and the status bar's title it is pulled from
 * (devplan/tablet-shell.md §4.4).
 */

#include <cstdio>
#include <cstdlib>
#include <bmds/clock.h>
#include <bmds/datetime.h>
#include <bmds/guiapplication.h>
#include <bmds/power.h>
#include <bmds/sysconf.h>
#include <bmds/uiscale.h>

#include "shadewindow.h"

BMDS_NAMESPACE_BEGIN

namespace {

        using Role = WindowPalette::Role;

        // The settings it shows and changes (each its owner's: the network's, the display's, the
        // notifications', the window manager's, the audio's).
        constexpr const char *WifiKey = "net/wlan0/enabled";
        constexpr const char *RotationKey = "display/rotation";
        constexpr const char *QuietKey = "notify/quiet";
        constexpr const char *TabletKey = "wm/tablet-mode";
        constexpr const char *BrightnessKey = "display/brightness";
        constexpr const char *VolumeKey = "audio/dsp0/volume";
        constexpr const char *MuteKey = "audio/dsp0/mute";
        constexpr int32_t     QuietestDb = -60; // the volume setting's least

        constexpr UiScale::Px       PullDistance{12}; // a drag down this far on the title asks for the shade
        constexpr UiScale::Px       Gap{8};
        constexpr UiScale::PxColumn Margin{12};
        constexpr uint32_t          TickMs = 10'000;

        bool boolSetting(const char *key) {
                const Result<bool> v = SysConf::getBool(StringView(key));
                return v.isOk() && v.value();
        }

        int32_t intSetting(const char *key, int32_t fallback) {
                String value;
                if (SysConf::get(StringView(key), value).isError() || value.isEmpty()) return fallback;
                return int32_t(std::strtol(value.cStr(), nullptr, 10));
        }

        void setSetting(const char *key, StringView value, bool save) {
                if (SysConf::set(StringView(key), value).isOk() && save) (void)SysConf::save(StringView(key));
                return;
        }

        void setInt(const char *key, int32_t value, bool save) {
                char text[16];
                std::snprintf(text, sizeof(text), "%ld", long(value));
                setSetting(key, StringView(text), save);
                return;
        }

} // namespace

// ---- ShadeHandle

void ShadeHandle::mousePressed(const WindowManager::MouseEvent &event) {
        if (event.button != PointerEvent::Left) return;
        _pressY = event.y;
        _down = true;
        return;
}

void ShadeHandle::mouseMoved(const WindowManager::MouseEvent &event) {
        if (!_down || (event.buttons & PointerEvent::Left) == 0) return;
        if (event.y - _pressY >= UiScale::px(PullDistance.logical)) {
                _down = false; // pulled down: once
                if (_pulled != nullptr) _pulled(_arg);
        }
        return;
}

void ShadeHandle::mouseReleased(const WindowManager::MouseEvent &event) {
        if (event.button != PointerEvent::Left || !_down) return;
        _down = false;
        if (event.x >= 0 && event.y >= 0 && event.x < int(rect().width) && event.y < int(rect().height) &&
            _pulled != nullptr)
                _pulled(_arg); // a tap
        return;
}

// ---- ShadeWindow

namespace {

        GuiWindow::Config shadeConfig() {
                GuiWindow::Config c;
                c.title = "Shade";
                c.decorations = WindowFrame::None;
                c.level = WindowManager::Level::Panel; // over the applications, beside the bar
                c.kind = "shade";
                return c;
        }

        constexpr const char *TileNames[] = {"Wi-Fi", "Auto-rotate", "Do Not Disturb", "Tablet layout", "Screenshot"};

} // namespace

ShadeWindow::ShadeWindow(GuiApplication &app, const Actions &actions)
    : GuiWindow(app, shadeConfig()), _actions(actions) {
        _column = Widget::create<BoxLayout>(this, BoxLayout::Direction::Vertical);
        if (_column == nullptr) return;
        _column->setMargins(Margin, Gap, Margin, Gap);
        _column->setSpacing(Gap);
        _column->setFrame(Bevel::Style::Window);
        // The date and the time, the battery.
        auto *top = Widget::create<BoxLayout>(_column, BoxLayout::Direction::Horizontal);
        if (top != nullptr) {
                _when = Widget::create<Label>(top, StringView());
                if (_when != nullptr) _when->setStretch(1);
                _battery = Widget::create<Label>(top, StringView());
        }
        // The tiles, three a row.
        BoxLayout *row = nullptr;
        for (size_t i = 0; i < TileCount; ++i) {
                if (i % 3 == 0) {
                        row = Widget::create<BoxLayout>(_column, BoxLayout::Direction::Horizontal);
                        if (row != nullptr) row->setSpacing(Gap);
                }
                if (row == nullptr) continue;
                _tiles[i] = Widget::create<Button>(row, StringView(TileNames[i]));
                if (_tiles[i] == nullptr) continue;
                _tiles[i]->setStretch(1);
                _tiles[i]->setCentered(true);
                _tiles[i]->setClicked(tileClicked, this);
        }
        // Brightness and volume.
        for (Slider **s : {&_brightness, &_volume}) {
                auto *line = Widget::create<BoxLayout>(_column, BoxLayout::Direction::Horizontal);
                if (line == nullptr) continue;
                line->setSpacing(Gap);
                (void)Widget::create<Label>(line, StringView(s == &_brightness ? "Brightness" : "Volume"));
                *s = Widget::create<Slider>(line, Slider::Orientation::Horizontal);
                if (*s == nullptr) continue;
                (*s)->setStretch(1);
                (*s)->setChanged(sliderChanged, this);
                (*s)->setReleased(sliderReleased, this);
        }
        if (_brightness != nullptr) _brightness->setRange(1, 100);
        if (_volume != nullptr) _volume->setRange(QuietestDb, 0);
        // The notifications, Settings, Shut Down.
        auto *bottom = Widget::create<BoxLayout>(_column, BoxLayout::Direction::Horizontal);
        if (bottom != nullptr) {
                bottom->setSpacing(Gap);
                _notifications = Widget::create<Button>(bottom, StringView("Notifications"));
                _settings = Widget::create<Button>(bottom, StringView("Settings"));
                _shutDown = Widget::create<Button>(bottom, StringView("Shut Down"));
                for (Button *b : {_notifications, _settings, _shutDown}) {
                        if (b == nullptr) continue;
                        b->setStretch(1);
                        b->setCentered(true);
                        b->setClicked(buttonClicked, this);
                }
                if (_shutDown != nullptr && !Power::canPowerOff()) _shutDown->setVisible(false);
        }
        // Wi-Fi only where there is a Wi-Fi interface.
        if (_tiles[Wifi] != nullptr && SysConf::find(StringView(WifiKey)).isError()) _tiles[Wifi]->setVisible(false);
}

ShadeWindow::~ShadeWindow() {
        if (_timer >= 0) application().stopTimer(_timer);
}

uint16_t ShadeWindow::contentHeight() const {
        if (_column == nullptr) return 0;
        const uint16_t h = _column->heightForWidth(rect().width);
        return h < rect().height ? h : rect().height;
}

Error ShadeWindow::open(const Rect &area) {
        refresh();
        if (!isShown()) {
                const Error err = show(area);
                if (err.isError()) return err;
        }
        activate();
        if (_timer < 0) {
                auto [id, terr] = application().startTimer(TickMs, true, tick, this);
                _timer = terr.isOk() ? id : -1;
        }
        return Error::Ok;
}

void ShadeWindow::dismiss() {
        if (_timer >= 0) application().stopTimer(_timer);
        _timer = -1;
        if (isShown()) close();
        return;
}

void ShadeWindow::resized() {
        if (_column != nullptr) _column->setGeometry(Rect{0, 0, rect().width, contentHeight()});
        update();
        return;
}

// The work area under its contents darkened: a tap there closes it.
void ShadeWindow::paint(Painter &painter) {
        const uint16_t top = contentHeight();
        if (top < rect().height)
                (void)painter.fill(Rect{0, top, rect().width, uint16_t(rect().height - top)},
                                   painter.palette().color(Role::FaceDark));
        return;
}

void ShadeWindow::mousePressed(const WindowManager::MouseEvent &event) {
        if (event.y >= int(contentHeight())) dismiss();
        return;
}

bool ShadeWindow::keyPressed(const KeyEvent &event) {
        if (event.usage != HidKey::Escape) return false;
        dismiss();
        return true;
}

void ShadeWindow::refresh() {
        // The date and the time (local), the battery.
        if (_when != nullptr) {
                // The system's local time (its zone, as the panel's clock's), from the fields.
                static constexpr const char *Days[] = {"Sunday",   "Monday", "Tuesday", "Wednesday",
                                                       "Thursday", "Friday", "Saturday"};
                static constexpr const char *Months[] = {"January",   "February", "March",    "April",
                                                         "May",       "June",     "July",     "August",
                                                         "September", "October",  "November", "December"};
                const DateTime               t = Clock::localTime(Clock::now()).local;
                char                         text[64] = {};
                if (t.weekday < 7 && t.month >= 1 && t.month <= 12) {
                        const int hour = t.hour % 12 == 0 ? 12 : t.hour % 12;
                        std::snprintf(text, sizeof(text), "%s, %s %u   %d:%02u %s", Days[t.weekday],
                                      Months[t.month - 1], unsigned(t.day), hour, unsigned(t.minute),
                                      t.hour < 12 ? "AM" : "PM");
                }
                _when->setText(StringView(text));
        }
        if (_battery != nullptr) {
                const Power::State s = Power::state();
                char               text[32] = {};
                if (s.battery)
                        std::snprintf(text, sizeof(text), "%u%%%s", unsigned(s.percent), s.charging ? " charging" : "");
                _battery->setText(StringView(text));
        }
        // Each tile as its setting is.
        const bool on[TileCount] = {
                boolSetting(WifiKey),
                [] {
                        String v;
                        return SysConf::get(StringView(RotationKey), v).isOk() && v.view() == "held";
                }(),
                boolSetting(QuietKey),
                application().windowManager().isTablet(),
                false,
        };
        for (size_t i = 0; i < TileCount; ++i)
                if (_tiles[i] != nullptr) _tiles[i]->setChecked(on[i]);
        if (_brightness != nullptr) _brightness->setValue(intSetting(BrightnessKey, 80));
        if (_volume != nullptr)
                _volume->setValue(boolSetting(MuteKey) ? QuietestDb : intSetting(VolumeKey, QuietestDb));
        return;
}

void ShadeWindow::tick(void *arg) {
        auto *self = static_cast<ShadeWindow *>(arg);
        if (self->isShown()) self->refresh();
        return;
}

// Closed first, then the panel told (a screenshot without the shade in it; a dialog over the
// applications, not under the shade).
void ShadeWindow::act(void (*fn)(void *arg)) {
        dismiss();
        if (fn != nullptr) fn(_actions.arg);
        return;
}

void ShadeWindow::tileClicked(void *arg, Button &button) {
        auto *self = static_cast<ShadeWindow *>(arg);
        if (&button == self->_tiles[Wifi]) {
                setSetting(WifiKey, boolSetting(WifiKey) ? "false" : "true", true);
        } else if (&button == self->_tiles[Rotate]) {
                String     v;
                const bool held = SysConf::get(StringView(RotationKey), v).isOk() && v.view() == "held";
                setSetting(RotationKey, held ? "auto" : "held", true);
        } else if (&button == self->_tiles[Quiet]) {
                setSetting(QuietKey, boolSetting(QuietKey) ? "false" : "true", true);
        } else if (&button == self->_tiles[Tablet]) {
                // Off from tablet mode; on (not auto: auto may be what keeps it off) from the classic.
                const bool tablet = self->application().windowManager().isTablet();
                self->dismiss(); // the panel lays itself out again
                setSetting(TabletKey, tablet ? "off" : "on", true);
                return;
        } else if (&button == self->_tiles[Screenshot]) {
                self->act(self->_actions.screenshot);
                return;
        }
        self->refresh();
        return;
}

void ShadeWindow::buttonClicked(void *arg, Button &button) {
        auto *self = static_cast<ShadeWindow *>(arg);
        if (&button == self->_notifications) self->act(self->_actions.notifications);
        if (&button == self->_settings) self->act(self->_actions.openSettings);
        if (&button == self->_shutDown) self->act(self->_actions.shutDown);
        return;
}

// Applied as it moves, saved when let go.
void ShadeWindow::sliderChanged(void *arg, Slider &slider, int32_t value) {
        auto *self = static_cast<ShadeWindow *>(arg);
        if (&slider == self->_brightness) setInt(BrightnessKey, value, false);
        if (&slider == self->_volume) {
                setInt(VolumeKey, value, false);
                setSetting(MuteKey, value <= QuietestDb ? "true" : "false", false);
        }
        return;
}

void ShadeWindow::sliderReleased(void *arg, Slider &slider, int32_t value) {
        auto *self = static_cast<ShadeWindow *>(arg);
        sliderChanged(arg, slider, value);
        if (&slider == self->_brightness) (void)SysConf::save(StringView(BrightnessKey));
        if (&slider == self->_volume) {
                (void)SysConf::save(StringView(VolumeKey));
                (void)SysConf::save(StringView(MuteKey));
        }
        return;
}

BMDS_NAMESPACE_END
