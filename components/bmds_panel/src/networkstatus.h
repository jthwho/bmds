/**
 * @file      networkstatus.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <bmds/config.h>
#include <bmds/error.h>
#include <bmds/guiapplication.h>
#include <bmds/menu.h>
#include <bmds/netstatus.h>
#include <bmds/trayicon.h>

#include "networkview.h"

BMDS_NAMESPACE_BEGIN

/**
 * @brief The tray's network icons (`devplan/network.md` §17, §20, §38.4): one an interface
 *        (the loopback left out), each showing its kind's picture of its state (`NetworkView`:
 *        a wired socket, Wi-Fi's bars), its tooltip its lines. Only the kernel's public
 *        `NetStatus`, as any program could.
 *
 * It watches `NetStatus` for its life: a change on the network task posts one refresh to the
 * application's loop, so nothing runs while nothing changes; an interface that comes or goes
 * gains or loses its icon then. A click, left or right, opens that interface's menu read at that
 * moment: its lines again (with the lease's time left), Copy Address, Renew Lease (holding a DHCP
 * lease), Network Settings, and Remove from Panel: that interface's icon hidden
 * (`panel/tray/network-hidden`), the last one's `panel/tray/network` false.
 *
 * @par Thread Safety
 * The application's lock; the watch's notification from the network task.
 */
class NetworkStatus {
        public:
                /** @brief The setting the last icon's Remove from Panel clears (the panel's). */
                static constexpr const char *ShownKey = "panel/tray/network";

                /** @brief The interfaces whose icons are hidden: their names, separated by spaces. */
                static constexpr const char *HiddenKey = "panel/tray/network-hidden";

                explicit NetworkStatus(GuiApplication &app);
                ~NetworkStatus();
                NetworkStatus(const NetworkStatus &) = delete;
                NetworkStatus &operator=(const NetworkStatus &) = delete;

                /**
                 * @brief Starts watching (when there is a network stack) and shows the icons.
                 * @return `Ok`, or the tray's error.
                 */
                Error start();

                /** @brief Told to open Settings at a page (its Settings... item; the panel starts it). */
                using OpenSettings = void (*)(void *arg, const char *page);

                /** @brief Has @p fn told of its Settings... item (none without it). */
                void setOpenSettings(OpenSettings fn, void *arg) {
                        _openSettings = fn;
                        _openSettingsArg = arg;
                        return;
                }

                /** @brief The interfaces' hidden list (`HiddenKey`) changed: the icons shown again. */
                void hiddenChanged() { refresh(); }

        private:
                // The interfaces read at most (with lo), and the icons shown at most.
                static constexpr size_t MaxInterfaces = 6;
                static constexpr size_t MaxIcons = 4;

                enum Choice : int {
                        ChooseCopy = 1,
                        ChooseRemove,
                        ChooseSettings,
                        ChooseRenew,
                };

                // An interface's icon: made in place as its interface appears.
                struct Slot {
                                Slot(GuiApplication &app, NetworkStatus &status) : icon(app), menu(app), owner(status) {}

                                TrayIcon       icon;
                                Menu           menu;
                                NetworkStatus &owner;
                                char           name[16] = {};
                                size_t         position = 0;     // its interface's in NetStatus
                                char           address[24] = {}; // Copy Address's
                                uint32_t       pixels[NetworkView::Side * NetworkView::Side] = {};
                                char           tip[TrayProtocol::MaxToolTip + 1] = {};
                };

                static void changed(void *arg);
                static void changeDue(void *arg);
                static void activated(void *arg, TrayIcon &icon, TrayIcon::Reason reason);
                static void chosen(void *arg, int item);
                static void removeDue(void *arg);
                void        read();
                void        refresh();
                void        show(Slot &slot, const NetStatus::Info &info);
                void        fillMenu(Slot &slot, const NetStatus::Info &info);
                bool        isHidden(const char *name) const;
                Slot       *slotFor(const char *name);
                void        drop(size_t index);

                GuiApplication    &_app;
                NetStatus::Watcher _watcher;
                std::atomic<bool>  _posted{false}; // changeDue() on its way
                size_t             _count = 0;
                NetStatus::Info    _interfaces[MaxInterfaces];
                Slot              *_slots[MaxIcons] = {}; // in the interfaces' order (PSRAM)
                size_t             _slotCount = 0;
                char               _removing[16] = {}; // Remove from Panel's interface, until its post runs
                OpenSettings       _openSettings = nullptr;
                void              *_openSettingsArg = nullptr;
};

BMDS_NAMESPACE_END
