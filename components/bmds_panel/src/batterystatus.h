/**
 * @file      batterystatus.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <atomic>
#include <cstdint>
#include <bmds/config.h>
#include <bmds/error.h>
#include <bmds/guiapplication.h>
#include <bmds/menu.h>
#include <bmds/power.h>
#include <bmds/trayicon.h>

#include "batteryview.h"

BMDS_NAMESPACE_BEGIN

/**
 * @brief The tray's battery (devplan/power.md §2): its charge drawn, its tooltip and menu the
 *        power's lines, Power Settings... and Remove from Panel; redrawn as the power changes
 *        (its watch). Only where the board has a battery reading.
 *
 * @par Thread Safety
 * The application's loop; its watch's notification posts to it.
 */
class BatteryStatus {
        public:
                /** @brief The setting Remove from Panel clears (the panel's). */
                static constexpr const char *ShownKey = "panel/tray/battery";

                explicit BatteryStatus(GuiApplication &app);
                ~BatteryStatus();
                BatteryStatus(const BatteryStatus &) = delete;
                BatteryStatus &operator=(const BatteryStatus &) = delete;

                /** @brief Shows it and starts its watch. @return `Ok`, `NotExist` (no battery), or why not. */
                Error start();

                /** @brief Told to open Settings at a page (Power Settings...). */
                using OpenSettings = void (*)(void *arg, const char *page);

                void setOpenSettings(OpenSettings fn, void *arg) {
                        _openSettings = fn;
                        _openSettingsArg = arg;
                        return;
                }

                /** @brief Has @p fn asked to shut down (its Shut Down... item; none without it). */
                void setShutDown(void (*fn)(void *arg), void *arg) {
                        _shutDown = fn;
                        _shutDownArg = arg;
                        return;
                }

        private:
                enum Choice : int {
                        ChooseSettings = 1,
                        ChooseRemove,
                        ChooseShutDown,
                };

                static void changed(void *arg);
                static void changeDue(void *arg);
                static void activated(void *arg, TrayIcon &icon, TrayIcon::Reason reason);
                static void chosen(void *arg, int item);
                static void removeDue(void *arg);
                void        show();

                GuiApplication   &_app;
                TrayIcon          _icon;
                Menu              _menu;
                Power::Watcher    _watcher;
                std::atomic<bool> _posted{false};
                OpenSettings      _openSettings = nullptr;
                void             *_openSettingsArg = nullptr;
                void (*_shutDown)(void *arg) = nullptr;
                void             *_shutDownArg = nullptr;
                uint32_t          _pixels[BatteryView::Side * BatteryView::Side] = {};
                char              _tip[TrayProtocol::MaxToolTip + 1] = {};
};

BMDS_NAMESPACE_END
