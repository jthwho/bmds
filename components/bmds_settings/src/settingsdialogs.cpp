/**
 * @file      settingsdialogs.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * Settings' own dialogs: a time zone from the database's folders, a password asked twice
 * (devplan/controlpanel.md §5, §6.4).
 */

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>
#include <bmds/detailsview.h>
#include <bmds/formlayout.h>
#include <bmds/lineedit.h>
#include <bmds/memory.h>
#include <bmds/netstatus.h>
#include <bmds/password.h>
#include <bmds/wifinetworks.h>
#include <bmds/shacrypt.h>
#include <bmds/vfs.h>
#include <bmds/uiscale.h>

#include "settingsdialogs.h"

BMDS_NAMESPACE_BEGIN

namespace {

        constexpr StringView SameAsSystem("Same as the system");
        constexpr StringView Other("Other");

        // The names in folder @p path, folders' (or files') only, in the order read.
        template <typename Fn> void eachName(StringView path, bool folders, Fn fn) {
                auto [dir, err] = Vfs::openDirectory(path, Vfs::Context{"/", nullptr});
                if (err.isError()) return;
                for (;;) {
                        Result<FileInfo> e = dir.next();
                        if (e.isError()) break;
                        const FileInfo  &info = e.value();
                        const StringView name = info.name.view();
                        if (name.isEmpty() || name.startsWith('.')) continue;
                        if ((info.type == FileType::Directory) == folders) fn(name);
                }
                return;
        }

        int rowOf(const ListItemModel &m, StringView text) {
                for (size_t i = 0; i < m.count(); ++i)
                        if (m.text(i) == text) return int(i);
                return -1;
        }

} // namespace

// ---- ZoneDialog

ZoneDialog::ZoneDialog(GuiApplication &app) : Dialog(app, "Time Zone", 440, 280) {}

ZoneDialog::~ZoneDialog() = default;

Error ZoneDialog::build() {
        auto *row = Widget::create<BoxLayout>(content(), BoxLayout::Direction::Horizontal);
        if (row == nullptr) return Error::NoMem;
        row->setStretch(1);
        row->setSpacing(8);
        _regionView = Widget::create<DetailsView>(row);
        _placeView = Widget::create<DetailsView>(row);
        if (_regionView == nullptr || _placeView == nullptr) return Error::NoMem;
        const StringView       regionTitle[1] = {"Region"};
        const StringView       placeTitle[1] = {"Place"};
        const uint16_t         regionWidth[1] = {150};
        const uint16_t         placeWidth[1] = {230};
        const ItemModel::Align left[1] = {ItemModel::Align::Left};
        _regions.setColumns(Span<const StringView>(regionTitle), Span<const uint16_t>(regionWidth),
                            Span<const ItemModel::Align>(left));
        _places.setColumns(Span<const StringView>(placeTitle), Span<const uint16_t>(placeWidth),
                           Span<const ItemModel::Align>(left));
        for (DetailsView *v : {_regionView, _placeView}) {
                v->setSingleSelection(true);
                v->setStretch(1);
        }
        _regionView->setMaximumWidth(176);
        _regionView->setModel(&_regions);
        _placeView->setModel(&_places);
        _regionView->setChanged(regionChanged, this);
        _placeView->setActivated(placeChosen, this);
        (void)addButton("OK", Accepted);
        (void)addButton("Cancel", Rejected);
        setCancelResult(Rejected);
        return Error::Ok;
}

void ZoneDialog::fillRegions(StringView select) {
        _filling = true;
        _regions.clear();
        if (_allowEmpty) (void)_regions.add(SameAsSystem, nullptr, nullptr);
        eachName(StringView(ZoneDir), true, [this](StringView name) { (void)_regions.add(name, nullptr, nullptr); });
        (void)_regions.add(Other, nullptr, nullptr);
        int row = rowOf(_regions, select);
        if (row < 0) row = 0;
        const size_t r = size_t(row);
        _regionView->resetTo(Span<const size_t>(&r, 1), row);
        _regionView->showRow(r);
        _filling = false;
        return;
}

bool ZoneDialog::regionIsOther(size_t row) const {
        return row + 1 == _regions.count(); // the last
}

void ZoneDialog::fillPlaces(StringView select) {
        _places.clear();
        const int cur = _regionView->current();
        if (cur >= 0 && !(_allowEmpty && cur == 0)) {
                if (regionIsOther(size_t(cur))) {
                        eachName(StringView(ZoneDir), false,
                                 [this](StringView name) { (void)_places.add(name, nullptr, nullptr); });
                } else {
                        // The region's places, and those a level down (America/Argentina/Salta).
                        char path[96];
                        std::snprintf(path, sizeof(path), "%s/%.*s", ZoneDir, int(_regions.text(size_t(cur)).size()),
                                      _regions.text(size_t(cur)).data());
                        eachName(StringView(path), false,
                                 [this](StringView name) { (void)_places.add(name, nullptr, nullptr); });
                        eachName(StringView(path), true, [this, &path](StringView sub) {
                                char inner[128];
                                std::snprintf(inner, sizeof(inner), "%s/%.*s", path, int(sub.size()), sub.data());
                                eachName(StringView(inner), false, [this, sub](StringView name) {
                                        char      both[64];
                                        const int n = std::snprintf(both, sizeof(both), "%.*s/%.*s", int(sub.size()),
                                                                    sub.data(), int(name.size()), name.data());
                                        if (n > 0 && size_t(n) < sizeof(both))
                                                (void)_places.add(StringView(both, size_t(n)), nullptr, nullptr);
                                });
                        });
                }
        }
        const int    row = rowOf(_places, select);
        const size_t r = row >= 0 ? size_t(row) : 0;
        _placeView->resetTo(Span<const size_t>(&r, row >= 0 ? 1 : 0), row);
        if (row >= 0) _placeView->showRow(r);
        return;
}

Error ZoneDialog::open(StringView zone, bool allowEmpty) {
        _allowEmpty = allowEmpty;
        // Region/Place, else a zone not in a region (Other), else the system's.
        const size_t slash = zone.indexOf('/');
        StringView   region, place;
        if (zone.isEmpty() && allowEmpty) {
                region = SameAsSystem;
        } else if (slash != StringView::NPos) {
                region = zone.left(slash);
                place = zone.mid(slash + 1);
        } else {
                region = Other;
                place = zone;
        }
        fillRegions(region);
        fillPlaces(place);
        return Dialog::open();
}

StringView ZoneDialog::zone() {
        _chosen.clear();
        const int r = _regionView->current(), p = _placeView->current();
        if (r < 0 || (_allowEmpty && r == 0)) return _chosen.view(); // the system's
        if (p < 0) return _chosen.view();
        if (!regionIsOther(size_t(r))) {
                (void)_chosen.append(_regions.text(size_t(r)));
                (void)_chosen.append('/');
        }
        (void)_chosen.append(_places.text(size_t(p)));
        return _chosen.view();
}

bool ZoneDialog::hasChoice() const {
        const int r = _regionView->current();
        return (r >= 0 && _allowEmpty && r == 0) || _placeView->current() >= 0;
}

void ZoneDialog::regionChanged(void *arg, ItemView &) {
        auto *self = static_cast<ZoneDialog *>(arg);
        if (!self->_filling) self->fillPlaces(StringView());
        return;
}

void ZoneDialog::placeChosen(void *arg, ItemView &, size_t) {
        static_cast<ZoneDialog *>(arg)->finish(Accepted);
        return;
}

// ---- PasswordDialog

PasswordDialog::PasswordDialog(GuiApplication &app) : Dialog(app, "Set Password", 340, 56) {}

Error PasswordDialog::build() {
        auto *form = Widget::create<BoxLayout>(content(), BoxLayout::Direction::Vertical);
        if (form == nullptr) return Error::NoMem;
        form->setSpacing(8);
        for (int i = 0; i < 2; ++i) {
                auto *row = Widget::create<BoxLayout>(form, BoxLayout::Direction::Horizontal);
                if (row == nullptr) return Error::NoMem;
                row->setSpacing(8);
                auto *label = Widget::create<Label>(row, i == 0 ? "&New password" : "&Again");
                auto *edit = Widget::create<LineEdit>(row);
                if (label == nullptr || edit == nullptr) return Error::NoMem;
                label->setMinimumWidth(128);
                label->setBuddy(edit);
                edit->setStretch(1);
                edit->setMasked(true);
                edit->setMaxLength(ShaCrypt::MaxPassword);
                (i == 0 ? _first : _second) = edit;
        }
        (void)addButton("OK", 1);
        (void)addButton("Cancel", 0);
        setCancelResult(0);
        return Error::Ok;
}

Error PasswordDialog::open() {
        _first->setText(StringView());
        _second->setText(StringView());
        const Error err = Dialog::open();
        if (err.isOk()) setFocusWidget(_first);
        return err;
}

Error PasswordDialog::take(const char *&problem) {
        Error err = Error::Ok;
        problem = nullptr;
        const StringView a = _first->text(), b = _second->text();
        if (a.isEmpty()) {
                problem = "empty: unchanged (Remove takes it away)";
                err = Error::Invalid;
        } else if (a != b) {
                problem = "the two differ: unchanged";
                err = Error::Invalid;
        } else {
                err = Password::set(a);
                if (err.isError()) problem = err.desc();
        }
        _first->setText(StringView());
        _second->setText(StringView());
        return err;
}

// ---- NameDialog

NameDialog::NameDialog(GuiApplication &app) : Dialog(app, "Name", 340, 28) {}

Error NameDialog::build() {
        auto *row = Widget::create<BoxLayout>(content(), BoxLayout::Direction::Horizontal);
        if (row == nullptr) return Error::NoMem;
        row->setSpacing(8);
        _prompt = Widget::create<Label>(row, "&Name:");
        _edit = Widget::create<LineEdit>(row);
        if (_prompt == nullptr || _edit == nullptr) return Error::NoMem;
        _prompt->setBuddy(_edit);
        _edit->setStretch(1);
        _edit->setMaxLength(64);
        (void)addButton("OK", Accepted);
        (void)addButton("Cancel", Rejected);
        setCancelResult(Rejected);
        return Error::Ok;
}

Error NameDialog::open(StringView title, StringView prompt, StringView initial) {
        setTitle(title);
        _prompt->setText(prompt);
        _edit->setText(initial);
        const Error err = Dialog::open();
        if (err.isOk()) setFocusWidget(_edit);
        return err;
}

StringView NameDialog::name() const {
        return _edit->text().trimmed();
}

// ---- NetworkDialog

NetworkDialog::NetworkDialog(GuiApplication &app) : Dialog(app, "Choose a Network", 480, 300) {
        _done.setCall(scanned, this);
}

NetworkDialog::~NetworkDialog() {
        _thread.join(); // a scan still running (it ends by its timeout at the latest)
        application().cancel(_done);
        if (_found != nullptr) Memory::free(_found);
}

Error NetworkDialog::build() {
        void *mem = Memory::alloc(MemSpace::Psram, sizeof(NetDevice::AccessPoint) * MaxNetworks);
        if (mem == nullptr) return Error::NoMem;
        _found = static_cast<NetDevice::AccessPoint *>(mem);
        for (size_t i = 0; i < MaxNetworks; ++i) ::new (&_found[i]) NetDevice::AccessPoint();

        _view = Widget::create<DetailsView>(content());
        auto *bar = Widget::create<BoxLayout>(content(), BoxLayout::Direction::Horizontal);
        auto *row = Widget::create<BoxLayout>(content(), BoxLayout::Direction::Horizontal);
        if (_view == nullptr || bar == nullptr || row == nullptr) return Error::NoMem;
        const StringView       titles[3] = {"Network", "Signal", "Security"};
        const uint16_t         widths[3] = {200, 160, 100};
        const ItemModel::Align aligns[3] = {ItemModel::Align::Left, ItemModel::Align::Left, ItemModel::Align::Left};
        _model.setColumns(Span<const StringView>(titles), Span<const uint16_t>(widths),
                          Span<const ItemModel::Align>(aligns));
        _view->setSingleSelection(true);
        _view->setStretch(1);
        _view->setModel(&_model);
        _view->setChanged(rowChanged, this);
        _view->setActivated(rowActivated, this);

        bar->setSpacing(8);
        _state = Widget::create<Label>(bar);
        _rescan = Widget::create<Button>(bar, "&Scan Again");
        if (_state == nullptr || _rescan == nullptr) return Error::NoMem;
        _state->setStretch(1);
        _rescan->setClicked(rescanClicked, this);

        row->setSpacing(8);
        _passLabel = Widget::create<Label>(row, "&Passphrase");
        _pass = Widget::create<LineEdit>(row);
        if (_passLabel == nullptr || _pass == nullptr) return Error::NoMem;
        _passLabel->setBuddy(_pass);
        _pass->setStretch(1);
        _pass->setMasked(true);
        _pass->setMaxLength(64); // WPA's: 8 to 63 characters, or 64 hex digits
        _pass->setAccepted(passAccepted, this);
        // Saved networks join by themselves only when allowed (devplan/network.md §38.5).
        _autoJoin = Widget::create<CheckBox>(content(), "Join &automatically");
        if (_autoJoin == nullptr) return Error::NoMem;
        _autoJoin->setChecked(true);

        (void)addButton("&Join", Accepted);
        (void)addButton("Cancel", Rejected);
        setCancelResult(Rejected);
        return Error::Ok;
}

Error NetworkDialog::open(StringView name, StringView current) {
        std::snprintf(_interface, sizeof(_interface), "%.*s", int(name.size()), name.data());
        std::snprintf(_chosen, sizeof(_chosen), "%.*s", int(current.size()), current.data());
        char title[48];
        std::snprintf(title, sizeof(title), "Choose a Network (%s)", _interface);
        setTitle(StringView(title));
        _pass->setText(StringView());
        _autoFor[0] = '\0';
        _autoJoin->setChecked(true);
        // Its position among the interfaces, for the scan.
        NetStatus::Info info;
        _position = SIZE_MAX;
        for (size_t i = 0; NetStatus::info(i, info).isOk(); ++i)
                if (StringView(info.name) == name) _position = i;
        if (!_scanning) _foundCount = 0;
        fill();
        const Error err = Dialog::open();
        if (err.isOk()) {
                setFocusWidget(_view);
                startScan();
        }
        return err;
}

void NetworkDialog::startScan() {
        if (_scanning) return;
        _thread.join(); // the last one's, ended
        if (_position == SIZE_MAX) {
                _state->setText("No such interface");
                return;
        }
        Thread::Config config;
        config.name = "netscan";
        config.stackBytes = 6144;
        _scanning = true;
        if (_thread.start(config, scanEntry, this).isError()) {
                _scanning = false;
                _state->setText("Can't scan: no memory");
                return;
        }
        _state->setText("Scanning...");
        _rescan->setEnabled(false);
        return;
}

// The scan's thread: the access points into `_found`, then the loop told.
void NetworkDialog::scanEntry(void *arg) {
        auto *self = static_cast<NetworkDialog *>(arg);
        auto [n, err] = NetStatus::scan(self->_position, Span<NetDevice::AccessPoint>(self->_found, MaxNetworks),
                                        ScanTimeoutMs);
        self->_foundCount = err.isOk() ? n : 0;
        self->_scanError = err;
        self->application().post(self->_done); // its lock orders the writes before the loop's reads
        return;
}

void NetworkDialog::scanned(void *arg) {
        auto *self = static_cast<NetworkDialog *>(arg);
        self->_thread.join();
        self->_scanning = false;
        self->_rescan->setEnabled(true);
        // Each network once, at its strongest (the scan's order), hidden ones left out.
        size_t kept = 0;
        for (size_t i = 0; i < self->_foundCount; ++i) {
                const NetDevice::AccessPoint &ap = self->_found[i];
                bool                          seen = ap.network[0] == '\0';
                for (size_t k = 0; k < kept && !seen; ++k) seen = std::strcmp(self->_found[k].network, ap.network) == 0;
                if (!seen) self->_found[kept++] = ap;
        }
        self->_foundCount = kept;
        const Error err = self->_scanError;
        if (err == Error::InvalidState || err == Error::NotReady)
                self->_state->setText("Wi-Fi is off (Use it, first)");
        else if (err.isError())
                self->_state->setText(err == Error::NotSupported ? "Not a Wi-Fi interface" : err.desc());
        self->fill();
        return;
}

void NetworkDialog::fill() {
        _model.clear();
        int select = -1;
        for (size_t i = 0; i < _foundCount; ++i) {
                const NetDevice::AccessPoint &ap = _found[i];
                static constexpr const char  *Words[] = {"Very weak", "Weak", "Fair", "Good", "Excellent"};
                char                          signal[32];
                std::snprintf(signal, sizeof(signal), "%s (%d dBm)", Words[NetStatus::signalBars(ap.rssi)],
                              int(ap.rssi));
                const StringView columns[2] = {StringView(signal), StringView(NetDevice::securityName(ap.security))};
                (void)_model.add(StringView(ap.network), nullptr, nullptr, Span<const StringView>(columns));
                if (std::strcmp(ap.network, _chosen) == 0) select = int(i);
        }
        _view->setModel(&_model);
        if (select >= 0) _view->setCurrent(select);
        if (!_scanning && _scanError.isOk()) {
                char text[48];
                std::snprintf(text, sizeof(text), "%u network%s around", unsigned(_foundCount),
                              _foundCount == 1 ? "" : "s");
                _state->setText(StringView(text));
        }
        chosenChanged();
        return;
}

// The passphrase's field only for a network that takes one; Join automatically as a saved
// network has it (on for a new one), set when another network is chosen.
void NetworkDialog::chosenChanged() {
        const int  cur = _view->current();
        const bool open = cur < 0 || size_t(cur) >= _foundCount || security() == NetDevice::Security::Open;
        _pass->setEnabled(!open);
        _passLabel->setEnabled(!open);
        const StringView name = network();
        if (!name.isEmpty() && name != StringView(_autoFor)) {
                std::snprintf(_autoFor, sizeof(_autoFor), "%.*s", int(name.size()), name.data());
                WifiNetworks::Saved saved;
                _autoJoin->setChecked(WifiNetworks::find(name, saved).isError() || saved.autoJoin);
        }
        return;
}

bool NetworkDialog::autoJoin() const {
        return _autoJoin->isChecked();
}

StringView NetworkDialog::network() const {
        const int cur = _view->current();
        return cur >= 0 && size_t(cur) < _foundCount ? StringView(_found[cur].network) : StringView();
}

NetDevice::Security NetworkDialog::security() const {
        const int cur = _view->current();
        return cur >= 0 && size_t(cur) < _foundCount ? _found[cur].security : NetDevice::Security::Open;
}

StringView NetworkDialog::passphrase() const {
        return _pass->text();
}

void NetworkDialog::clearPassphrase() {
        _pass->setText(StringView());
        return;
}

void NetworkDialog::rowChanged(void *arg, ItemView &) {
        auto     *self = static_cast<NetworkDialog *>(arg);
        const int cur = self->_view->current();
        if (cur >= 0 && size_t(cur) < self->_foundCount)
                std::snprintf(self->_chosen, sizeof(self->_chosen), "%s", self->_found[cur].network);
        self->chosenChanged();
        return;
}

// A network double-clicked: joined if it takes no passphrase, else its field given the keys.
void NetworkDialog::rowActivated(void *arg, ItemView &, size_t) {
        auto *self = static_cast<NetworkDialog *>(arg);
        if (self->security() == NetDevice::Security::Open)
                self->finish(Accepted);
        else
                self->setFocusWidget(self->_pass);
        return;
}

void NetworkDialog::rescanClicked(void *arg, Button &) {
        static_cast<NetworkDialog *>(arg)->startScan();
        return;
}

void NetworkDialog::passAccepted(void *arg, LineEdit &) {
        static_cast<NetworkDialog *>(arg)->finish(Accepted);
        return;
}

BMDS_NAMESPACE_END
