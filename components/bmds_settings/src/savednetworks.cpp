/**
 * @file      savednetworks.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * The Network page's saved Wi-Fi networks (devplan/network.md §38.5).
 */

#include <cstdio>
#include <cstring>
#include <bmds/detailsview.h>
#include <bmds/formlayout.h>

#include "savednetworks.h"
#include "settingswindow.h"
#include "shortlist.h"

BMDS_NAMESPACE_BEGIN

SavedNetworksPanel::SavedNetworksPanel(Widget *parent, SettingsWindow &window)
    : BoxLayout(parent, BoxLayout::Direction::Vertical), _window(window) {}

Error SavedNetworksPanel::build() {
        setSpacing(6);
        auto *intro = Widget::create<TextBlock>(this, "With no network chosen, the first of these around that "
                                                      "joins by itself is joined");
        _view = Widget::create<ShortList>(this, uint16_t(5));
        auto *buttons = Widget::create<BoxLayout>(this, BoxLayout::Direction::Horizontal);
        _autoJoin = Widget::create<CheckBox>(this, "&Joins by itself");
        _state = Widget::create<Label>(this);
        if (intro == nullptr || _view == nullptr || buttons == nullptr || _autoJoin == nullptr || _state == nullptr)
                return Error::NoMem;
        buttons->setSpacing(6);
        _up = Widget::create<Button>(buttons, "Move &Up");
        _down = Widget::create<Button>(buttons, "Move &Down");
        _forget = Widget::create<Button>(buttons, "&Forget");
        if (_up == nullptr || _down == nullptr || _autoJoin == nullptr || _forget == nullptr) return Error::NoMem;
        for (Button *b : {_up, _down, _forget}) b->setClicked(clicked, this);
        _autoJoin->setToggled(toggled, this);

        const StringView       titles[4] = {"Network", "By itself", "Passphrase", "Joined"};
        const uint16_t         widths[4] = {150, 80, 90, 80};
        const ItemModel::Align aligns[4] = {ItemModel::Align::Left, ItemModel::Align::Left, ItemModel::Align::Left,
                                            ItemModel::Align::Left};
        _model.setColumns(Span<const StringView>(titles), Span<const uint16_t>(widths),
                          Span<const ItemModel::Align>(aligns));
        _view->setSingleSelection(true);
        _view->setChanged(selectionChanged, this);
        _view->setModel(&_model);
        refresh();
        return Error::Ok;
}

void SavedNetworksPanel::refresh() {
        // The chosen one kept by its name (the list's order may have changed).
        char chosen[33] = {};
        if (const WifiNetworks::Saved *c = current(); c != nullptr)
                std::snprintf(chosen, sizeof(chosen), "%s", c->ssid);
        _count = WifiNetworks::list(Span<WifiNetworks::Saved>(_saved, WifiNetworks::MaxSaved));
        _filling = true;
        _model.clear();
        int select = -1;
        for (size_t i = 0; i < _count; ++i) {
                const WifiNetworks::Saved &s = _saved[i];
                char                       joined[16];
                if (s.recency < 0)
                        std::snprintf(joined, sizeof(joined), "Never");
                else if (s.recency == 0)
                        std::snprintf(joined, sizeof(joined), "Last");
                else
                        std::snprintf(joined, sizeof(joined), "%d before", int(s.recency));
                const StringView columns[3] = {StringView(s.autoJoin ? "Yes" : "No"),
                                               StringView(s.hasPassphrase ? "Saved" : "None"), StringView(joined)};
                (void)_model.add(StringView(s.ssid), nullptr, nullptr, Span<const StringView>(columns));
                if (std::strcmp(s.ssid, chosen) == 0) select = int(i);
        }
        _view->setModel(&_model);
        if (select >= 0) _view->setCurrent(select);
        _filling = false;
        if (_count == 0) say("None saved yet: a network joined with its passphrase is saved");
        updateButtons();
        return;
}

const WifiNetworks::Saved *SavedNetworksPanel::current() const {
        if (_view == nullptr) return nullptr;
        const int at = _view->current();
        return at >= 0 && size_t(at) < _count ? &_saved[at] : nullptr;
}

void SavedNetworksPanel::updateButtons() {
        const int                  at = _view->current();
        const WifiNetworks::Saved *c = current();
        _up->setEnabled(c != nullptr && at > 0);
        _down->setEnabled(c != nullptr && size_t(at) + 1 < _count);
        _forget->setEnabled(c != nullptr);
        _autoJoin->setEnabled(c != nullptr);
        _autoJoin->setChecked(c != nullptr && c->autoJoin);
        return;
}

void SavedNetworksPanel::say(StringView text) {
        _state->setText(text);
        return;
}

// The chosen one moved, the priorities renumbered to the new order (saved in one write).
void SavedNetworksPanel::move(int by) {
        const int at = _view->current();
        const int to = at + by;
        if (current() == nullptr || to < 0 || size_t(to) >= _count) return;
        StringView order[WifiNetworks::MaxSaved];
        for (size_t i = 0; i < _count; ++i) order[i] = StringView(_saved[i].ssid);
        const StringView moved = order[at];
        order[at] = order[to];
        order[to] = moved;
        const Error err = WifiNetworks::reorder(Span<const StringView>(order, _count));
        if (err.isError()) {
                char text[96];
                std::snprintf(text, sizeof(text), "Not moved: %s", err.desc());
                say(StringView(text));
        }
        refresh(); // the settings' change tells it too; the selection follows the name
        return;
}

void SavedNetworksPanel::clicked(void *arg, Button &button) {
        auto &self = *static_cast<SavedNetworksPanel *>(arg);
        if (&button == self._up) {
                self.move(-1);
        } else if (&button == self._down) {
                self.move(1);
        } else if (&button == self._forget) {
                const WifiNetworks::Saved *c = self.current();
                if (c == nullptr) return;
                char name[33], text[96];
                std::snprintf(name, sizeof(name), "%s", c->ssid);
                const Error err = WifiNetworks::forget(StringView(name));
                if (err.isOk())
                        std::snprintf(text, sizeof(text), "%s forgotten, with its passphrase", name);
                else
                        std::snprintf(text, sizeof(text), "%s not forgotten: %s", name, err.desc());
                self.say(StringView(text));
                self.refresh();
        }
        return;
}

void SavedNetworksPanel::toggled(void *arg, CheckBox &box) {
        auto                      &self = *static_cast<SavedNetworksPanel *>(arg);
        const WifiNetworks::Saved *c = self.current();
        if (c == nullptr) return;
        char name[33];
        std::snprintf(name, sizeof(name), "%s", c->ssid);
        const Error err = WifiNetworks::setAutoJoin(StringView(name), box.isChecked());
        if (err.isError()) {
                char text[96];
                std::snprintf(text, sizeof(text), "%s: %s", name, err.desc());
                self.say(StringView(text));
        }
        self.refresh();
        return;
}

void SavedNetworksPanel::selectionChanged(void *arg, ItemView &) {
        auto &self = *static_cast<SavedNetworksPanel *>(arg);
        if (self._filling) return;
        self.say(StringView());
        self.updateButtons();
        return;
}

BMDS_NAMESPACE_END
