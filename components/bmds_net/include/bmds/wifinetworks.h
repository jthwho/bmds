/**
 * @file      wifinetworks.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <bmds/config.h>
#include <bmds/error.h>
#include <bmds/span.h>
#include <bmds/string.h>
#include <bmds/stringview.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief Wi-Fi's saved networks (devplan/network.md §38.5): settings, as every system setting is,
 *        shared by every Wi-Fi interface. Slot N is `net/wifi/saved/N/ssid` (empty: free),
 *        `.../passphrase` (a secret), `.../auto-join` and `.../priority`; `net/wifi/recent` lists
 *        the slots most recently joined first (the one joined longest ago is the first to go when
 *        all are taken). A program does what these do by setting the keys.
 *
 * @par Thread Safety
 * Thread-safe in tasks (one lock); each change is saved (the store written once a change).
 */
namespace WifiNetworks {

        /** @brief Slots. */
        constexpr size_t MaxSaved = 16;

        /** @brief A saved network. */
        struct Saved {
                        char    ssid[33] = {};
                        uint8_t slot = 0;
                        bool    autoJoin = true; ///< It may join by itself.
                        int32_t priority = 0;    ///< Higher first.
                        int8_t  recency = -1;    ///< 0 the one joined last, 1 before it...; -1 never.
                        bool    hasPassphrase = false;
        };

        /** @brief Declares the slots' settings (once, when a Wi-Fi device appears). */
        Error declare();

        /**
         * @brief Returns the saved networks, highest priority first, then the one joined most
         *        recently. @return How many were written to @p out.
         */
        size_t list(Span<Saved> out);

        /** @brief Fills @p out with @p ssid's slot. @return `Ok`, `NotExist`. */
        Error find(StringView ssid, Saved &out);

        /**
         * @brief Saves @p ssid with @p passphrase (empty: an open network), updating its slot or
         *        taking a free one; with none free, the one joined longest ago that may not join
         *        by itself is replaced. @p autoJoin: 1 or 0 sets it; -1 keeps a slot's (a new one's:
         *        on). The priority is kept (a new one's: 0).
         * @return `Ok`, `Full` (every slot's network may join by itself), `Invalid` (an empty
         *         or too long name), or why it couldn't be set or saved.
         */
        Error save(StringView ssid, StringView passphrase, int autoJoin);

        /** @brief @p ssid's slot freed, its secret removed. @return `Ok`, `NotExist`, or as `save()`. */
        Error forget(StringView ssid);

        /** @brief Sets @p ssid's priority. @return `Ok`, `NotExist`, or as `save()`. */
        Error setPriority(StringView ssid, int32_t priority);

        /**
         * @brief Renumbers the priorities to @p ssids' order (the first highest: N-1 down to 0;
         *        Settings' Up and Down), saved in one write. Names not saved are skipped.
         * @return `Ok`, or as `save()`.
         */
        Error reorder(Span<const StringView> ssids);

        /** @brief Sets whether @p ssid may join by itself. @return `Ok`, `NotExist`, or as `save()`. */
        Error setAutoJoin(StringView ssid, bool autoJoin);

        /** @brief @p ssid made the one joined most recently. @return `Ok`, `NotExist`, or as `save()`. */
        Error markJoined(StringView ssid);

        /** @brief Sets @p out to @p ssid's passphrase. @return `Ok`, `NotExist`. */
        Error passphrase(StringView ssid, String &out);

} // namespace WifiNetworks

BMDS_NAMESPACE_END
