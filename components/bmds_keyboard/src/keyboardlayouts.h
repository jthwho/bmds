/**
 * @file      keyboardlayouts.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * The on-screen keyboard's layouts, as data (devplan/tablet.md §5): pages of rows of keys.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <bmds/config.h>

BMDS_NAMESPACE_BEGIN

namespace KeyboardLayouts {

        /** @brief What a key does. */
        enum class Action : uint8_t {
                Text,  ///< Types `text` (`shifted` with Shift or Caps Lock, when it has one).
                Key,   ///< Types key `usage` (Enter, Backspace, the arrows).
                Shift, ///< Shift for the next key; tapped twice quickly, Caps Lock.
                Ctrl,  ///< Ctrl for the next key.
                Page,  ///< Shows page `page`.
                Hide,  ///< Hides the keyboard until the focus moves.
                Gap,   ///< Room: no key.
        };

        /** @brief A key. Widths are hundredths of the row: a letter's is 10. */
        struct Key {
                        const char *label = "";
                        const char *text = "";
                        const char *shifted = nullptr; ///< Its label and text with Shift (null: as without).
                        Action      action = Action::Text;
                        uint8_t     width = 10;
                        uint8_t     usage = 0; ///< `Key`: the HID usage.
                        uint8_t     page = 0;  ///< `Page`: which.
        };

        /** @brief A row: its keys, their widths adding up to 100. */
        struct Row {
                        const Key *keys = nullptr;
                        size_t     count = 0;
        };

        /** @brief Rows a page has at most. */
        constexpr size_t MaxRows = 5;

        /** @brief Keys a page has at most. */
        constexpr size_t MaxKeys = 64;

        /** @brief A page of keys. */
        struct Page {
                        Row    rows[MaxRows];
                        size_t rowCount = 0;
        };

        /** @brief The pages: letters, then digits and symbols, then more symbols. */
        enum PageId : uint8_t {
                Letters = 0,
                Symbols = 1,
                MoreSymbols = 2,
                PageCount = 3
        };

        /** @brief Returns page @p id of the US layout (`Letters` for an unknown one). */
        const Page &us(uint8_t id);

} // namespace KeyboardLayouts

BMDS_NAMESPACE_END
