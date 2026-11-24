/**
 * @file      networkstatus.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * The tray's network icons (devplan/network.md §17, §20, §38.4): the kernel's NetStatus, read
 * when it changes, as an icon an interface with its picture, tooltip and menu.
 */

#include <cstdio>
#include <cstring>
#include <new>
#include <bmds/ethernet.h>
#include <bmds/guiclipboard.h>
#include <bmds/icon.h>
#include <bmds/memory.h>
#include <bmds/menulayout.h>
#include <bmds/string.h>
#include <bmds/sysconf.h>

#include "networkstatus.h"

BMDS_NAMESPACE_BEGIN

NetworkStatus::NetworkStatus(GuiApplication &app) : _app(app) {}

NetworkStatus::~NetworkStatus() {
        _watcher.stop();        // a notification running has ended
        _app.cancelPosts(this); // a change or a Remove from Panel not taken yet
        while (_slotCount > 0) drop(_slotCount - 1);
}

Error NetworkStatus::start() {
        // No network stack: nothing shown, and nothing will change.
        if (!_watcher.isStarted()) (void)_watcher.start(changed, this);
        refresh();
        return Error::Ok;
}

// On the network task, the core lock held: the loop told, once until it reads.
void NetworkStatus::changed(void *arg) {
        auto *self = static_cast<NetworkStatus *>(arg);
        if (self->_posted.exchange(true, std::memory_order_acq_rel)) return;
        if (self->_app.post(changeDue, self).isError()) self->_posted.store(false, std::memory_order_release);
        return;
}

void NetworkStatus::changeDue(void *arg) {
        auto *self = static_cast<NetworkStatus *>(arg);
        self->_posted.store(false, std::memory_order_release); // a change after this posts again
        self->refresh();
        return;
}

void NetworkStatus::read() {
        _count = 0;
        while (_count < MaxInterfaces && NetStatus::info(_count, _interfaces[_count]).isOk()) ++_count;
        return;
}

bool NetworkStatus::isHidden(const char *name) const {
        String list;
        if (SysConf::get(StringView(HiddenKey), list).isError()) return false;
        const StringView all = list.view();
        const size_t     n = std::strlen(name);
        size_t           at = 0;
        while (at < all.size()) {
                while (at < all.size() && all[at] == ' ') ++at;
                size_t end = at;
                while (end < all.size() && all[end] != ' ') ++end;
                if (end - at == n && std::memcmp(all.data() + at, name, n) == 0) return true;
                at = end;
        }
        return false;
}

NetworkStatus::Slot *NetworkStatus::slotFor(const char *name) {
        for (size_t i = 0; i < _slotCount; ++i)
                if (std::strcmp(_slots[i]->name, name) == 0) return _slots[i];
        return nullptr;
}

void NetworkStatus::drop(size_t index) {
        Slot *s = _slots[index];
        s->~Slot(); // its icon leaves the tray
        Memory::free(s);
        for (size_t i = index + 1; i < _slotCount; ++i) _slots[i - 1] = _slots[i];
        --_slotCount;
        return;
}

// The icons for the interfaces now: each one's made, updated, or (its interface gone or hidden)
// dropped.
void NetworkStatus::refresh() {
        read();
        bool wanted[MaxIcons] = {};
        for (size_t i = 0; i < _count; ++i) {
                const NetStatus::Info &info = _interfaces[i];
                if (info.loopback || isHidden(info.name)) continue;
                Slot *s = slotFor(info.name);
                if (s == nullptr && _slotCount < MaxIcons) {
                        void *mem = Memory::alloc(MemSpace::Psram, sizeof(Slot));
                        if (mem == nullptr) continue;
                        s = ::new (mem) Slot(_app, *this);
                        std::snprintf(s->name, sizeof(s->name), "%s", info.name);
                        s->icon.setCategory(TrayIcon::Category::Hardware);
                        s->icon.setActivated(activated, s);
                        s->menu.setTriggered(chosen, s);
                        _slots[_slotCount++] = s;
                        show(*s, info); // the picture before it is shown
                        (void)s->icon.show();
                }
                if (s == nullptr) continue;
                s->position = i;
                show(*s, info);
                for (size_t k = 0; k < _slotCount; ++k)
                        if (_slots[k] == s) wanted[k] = true;
        }
        for (size_t k = _slotCount; k-- > 0;)
                if (!wanted[k]) drop(k);
        return;
}

void NetworkStatus::show(Slot &slot, const NetStatus::Info &info) {
        NetworkView::drawInterface(info, slot.pixels);
        (void)slot.icon.setIcon(Icon{NetworkView::Side, NetworkView::Side, slot.pixels});
        NetworkView::toolTip(Span<const NetStatus::Info>(&info, 1), Span<char>(slot.tip, sizeof(slot.tip)));
        slot.icon.setToolTip(StringView(slot.tip));
        return;
}

// A click, left or right: its interface's menu, read now (the lease's time left is the moment's).
void NetworkStatus::activated(void *arg, TrayIcon &icon, TrayIcon::Reason reason) {
        auto &slot = *static_cast<Slot *>(arg);
        if (reason != TrayIcon::Reason::Trigger && reason != TrayIcon::Reason::Context) return;
        NetworkStatus  &self = slot.owner;
        NetStatus::Info info;
        if (NetStatus::info(slot.position, info).isError() || std::strcmp(info.name, slot.name) != 0) {
                self.refresh(); // the interfaces moved: this one's icon, if it is still there, next time
                return;
        }
        self.show(slot, info);
        self.fillMenu(slot, info);
        (void)slot.menu.popup(icon.geometry());
        return;
}

void NetworkStatus::fillMenu(Slot &slot, const NetStatus::Info &info) {
        Menu &menu = slot.menu;
        menu.clear();
        slot.address[0] = '\0';
        char         lines[NetworkView::MaxLines][NetworkView::LineBytes];
        const size_t n = NetworkView::lines(info, true, lines);
        for (size_t l = 0; l < n; ++l) (void)menu.addItem(StringView(lines[l]), 0, MenuLayout::Disabled);
        if (NetworkView::stateOf(info) == NetworkView::State::Connected) {
                uint8_t b[4];
                std::memcpy(b, &info.address, sizeof(b));
                std::snprintf(slot.address, sizeof(slot.address), "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
        }
        (void)menu.addSeparator();
        (void)menu.addItem("&Copy Address", ChooseCopy, slot.address[0] != '\0' ? 0 : MenuLayout::Disabled);
        if (info.dhcp == NetStatus::Dhcp::Bound) (void)menu.addItem("&Renew Lease", ChooseRenew);
        (void)menu.addSeparator();
        if (_openSettings != nullptr) (void)menu.addItem("Network &Settings...", ChooseSettings);
        (void)menu.addItem("&Remove from Panel", ChooseRemove);
        return;
}

void NetworkStatus::chosen(void *arg, int item) {
        auto          &slot = *static_cast<Slot *>(arg);
        NetworkStatus &self = slot.owner;
        if (item == ChooseCopy) {
                GuiClipboard *clipboard = self._app.clipboard();
                if (clipboard != nullptr && slot.address[0] != '\0')
                        (void)clipboard->copyText(Clipboard::Selection::Clipboard, StringView(slot.address));
        } else if (item == ChooseRemove) {
                // After the menu's call returns: the icon (and this menu) goes with the refresh.
                std::snprintf(self._removing, sizeof(self._removing), "%s", slot.name);
                if (self._app.post(removeDue, &self).isError()) removeDue(&self);
        } else if (item == ChooseSettings) {
                if (self._openSettings != nullptr) self._openSettings(self._openSettingsArg, "network");
        } else if (item == ChooseRenew) {
                (void)NetStatus::renewLease(slot.position); // the watch tells what came of it
        }
        return;
}

// Its interface added to the hidden ones; the last icon's turns the whole network icon off. Saved,
// kept across a restart; the panel's menu shows them again.
void NetworkStatus::removeDue(void *arg) {
        auto &self = *static_cast<NetworkStatus *>(arg);
        if (self._removing[0] == '\0') return;
        if (self._slotCount <= 1) {
                (void)SysConf::set(StringView(HiddenKey), "");
                if (SysConf::set(StringView(ShownKey), "false").isOk()) (void)SysConf::save(StringView(ShownKey));
                (void)SysConf::save(StringView(HiddenKey));
        } else {
                String list;
                (void)SysConf::get(StringView(HiddenKey), list);
                if (!list.isEmpty()) (void)list.append(" ");
                (void)list.append(StringView(self._removing));
                if (SysConf::set(StringView(HiddenKey), list.view()).isOk()) (void)SysConf::save(StringView(HiddenKey));
                self.refresh();
        }
        self._removing[0] = '\0';
        return;
}

BMDS_NAMESPACE_END
