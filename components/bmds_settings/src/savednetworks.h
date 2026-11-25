/**
 * @file      savednetworks.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstddef>
#include <bmds/config.h>
#include <bmds/itemmodel.h>
#include <bmds/widget.h>
#include <bmds/wifinetworks.h>

BMDS_NAMESPACE_BEGIN

class Button;
class CheckBox;
class ItemView;
class Label;
class SettingsWindow;
class ShortList;

/**
 * @brief The Network page's saved Wi-Fi networks (devplan/network.md §38.5): in the order they are
 *        joined by themselves (priority, then the one joined last), moved up or down (the
 *        priorities renumbered), each allowed to join by itself or not, or forgotten (its
 *        passphrase with it). The settings themselves change (`WifiNetworks`), saved at once;
 *        it follows them changing elsewhere (`refresh()`).
 *
 * @par Thread Safety
 * The loop's thread, as the widgets.
 */
class SavedNetworksPanel final : public BoxLayout {
        public:
                SavedNetworksPanel(Widget *parent, SettingsWindow &window);

                /** @brief Makes the widgets and reads the list. @return `Ok` or `NoMem`. */
                Error build();

                /** @brief Reads the list again, the chosen network kept. */
                void refresh();

        private:
                static void clicked(void *arg, Button &button);
                static void toggled(void *arg, CheckBox &box);
                static void selectionChanged(void *arg, ItemView &view);

                const WifiNetworks::Saved *current() const; // the chosen row's, or null
                void                       updateButtons();
                void                       move(int by); // up (-1) or down (+1)
                void                       say(StringView text);

                SettingsWindow     &_window;
                ListItemModel       _model;
                ShortList          *_view = nullptr;
                Button             *_up = nullptr;
                Button             *_down = nullptr;
                CheckBox           *_autoJoin = nullptr;
                Button             *_forget = nullptr;
                Label              *_state = nullptr;
                WifiNetworks::Saved _saved[WifiNetworks::MaxSaved];
                size_t              _count = 0;
                bool                _filling = false;
};

BMDS_NAMESPACE_END
