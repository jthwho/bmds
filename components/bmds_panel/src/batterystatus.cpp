/**
 * @file      batterystatus.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * The tray's battery (devplan/power.md §2).
 */

#include <cstdio>
#include <bmds/icon.h>
#include <bmds/menulayout.h>
#include <bmds/sysconf.h>

#include "batterystatus.h"

BMDS_NAMESPACE_BEGIN

BatteryStatus::BatteryStatus(GuiApplication &app) : _app(app), _icon(app), _menu(app) {}

BatteryStatus::~BatteryStatus() {
        _watcher.stop();        // a notification running has ended
        _app.cancelPosts(this); // a change or a Remove from Panel not taken yet
}

Error BatteryStatus::start() {
        if (!Power::hasBattery()) return Error::NotExist;
        if (Error err = _watcher.start(changed, this); err.isError()) return err;
        _icon.setCategory(TrayIcon::Category::Hardware);
        _icon.setActivated(activated, this);
        _menu.setTriggered(chosen, this);
        show();
        return _icon.show();
}

// On the power task: the loop told, once until it reads.
void BatteryStatus::changed(void *arg) {
        auto *self = static_cast<BatteryStatus *>(arg);
        if (self->_posted.exchange(true, std::memory_order_acq_rel)) return;
        if (self->_app.post(changeDue, self).isError()) self->_posted.store(false, std::memory_order_release);
        return;
}

void BatteryStatus::changeDue(void *arg) {
        auto *self = static_cast<BatteryStatus *>(arg);
        self->_posted.store(false, std::memory_order_release);
        self->show();
        return;
}

void BatteryStatus::show() {
        const Power::State s = Power::state();
        BatteryView::draw(s, _pixels);
        (void)_icon.setIcon(Icon{BatteryView::Side, BatteryView::Side, _pixels});
        char         lines[BatteryView::MaxLines][BatteryView::LineBytes];
        const size_t n = BatteryView::lines(s, lines);
        std::snprintf(_tip, sizeof(_tip), "%s%s%s", lines[0], n > 1 ? "\n" : "", n > 1 ? lines[1] : "");
        _icon.setToolTip(StringView(_tip));
        return;
}

// A click, left or right: the lines read now, then the choices.
void BatteryStatus::activated(void *arg, TrayIcon &icon, TrayIcon::Reason reason) {
        auto &self = *static_cast<BatteryStatus *>(arg);
        if (reason != TrayIcon::Reason::Trigger && reason != TrayIcon::Reason::Context) return;
        self.show();
        Menu &menu = self._menu;
        menu.clear();
        char         lines[BatteryView::MaxLines][BatteryView::LineBytes];
        const size_t n = BatteryView::lines(Power::state(), lines);
        for (size_t l = 0; l < n; ++l) (void)menu.addItem(StringView(lines[l]), 0, MenuLayout::Disabled);
        (void)menu.addSeparator();
        if (self._openSettings != nullptr) (void)menu.addItem("Power &Settings...", ChooseSettings);
        (void)menu.addItem("&Remove from Panel", ChooseRemove);
        if (self._shutDown != nullptr) {
                (void)menu.addSeparator();
                (void)menu.addItem("Sh&ut Down...", ChooseShutDown);
        }
        (void)menu.popup(icon.geometry());
        return;
}

void BatteryStatus::chosen(void *arg, int item) {
        auto &self = *static_cast<BatteryStatus *>(arg);
        if (item == ChooseSettings && self._openSettings != nullptr) self._openSettings(self._openSettingsArg, "power");
        if (item == ChooseShutDown && self._shutDown != nullptr) self._shutDown(self._shutDownArg);
        // After the menu's call returns: the icon (and this menu) goes with the setting.
        if (item == ChooseRemove && self._app.post(removeDue, &self).isError()) removeDue(&self);
        return;
}

void BatteryStatus::removeDue(void *) {
        if (SysConf::set(StringView(ShownKey), "false").isOk()) (void)SysConf::save(StringView(ShownKey));
        return;
}

BMDS_NAMESPACE_END
