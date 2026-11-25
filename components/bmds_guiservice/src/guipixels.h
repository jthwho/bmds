/**
 * @file      guipixels.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstdint>
#include <bmds/config.h>
#include <bmds/guiprotocol.h>
#include <bmds/uiscale.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief Which of the classes' values are pixels (`devplan/uiscale.md` §6, "As built"): a
 *        program's are logical unless its window says `devicePixels`, so the service converts
 *        them where requests and events pass, each class's code seeing device pixels only.
 *
 * Not the class ABI (`sdk/gui/classes.def` is): the service's own reading of it, appended to as
 * entries are. A canvas converts its own (its picture is at its logical size): its `width`,
 * `height`, `resized` and the mouse's points aren't here.
 *
 * @par Thread Safety
 * Pure.
 */
namespace GuiPixels {

        /** @brief A method's mask bit for its result (the arguments' are bits 0 to 5). */
        inline constexpr uint8_t Result = 0x80;

        /**
         * @brief The longest length a property or argument takes: a window's or canvas's side, a
         *        splitter's, a column's (BMDS_SURFACE_MAX_SIDE's, either side of a turned screen).
         */
        inline constexpr int64_t MaxLength = 2048;

        struct Entry {
                        const char *cls;
                        const char *name;
                        uint8_t     mask; ///< A property's 1; a method's arguments (and `Result`); an event's values.
        };

        inline constexpr Entry Entries[] = {
                // Properties.
                {"Window", "width", 1},
                {"Window", "height", 1},
                {"Window", "minWidth", 1},
                {"Window", "minHeight", 1},
                {"Window", "margin", 1},
                {"Window", "spacing", 1},
                {"Window", "reserve", 1},
                {"Box", "spacing", 1},
                {"Box", "margin", 1},
                {"Spacer", "size", 1},
                {"Splitter", "position", 1},
                {"Splitter", "minFirst", 1},
                {"Splitter", "minSecond", 1},
                {"Canvas", "preferredWidth", 1},
                {"Canvas", "preferredHeight", 1},
                {"Widget", "geometry", 1},
                {"Shell", "workArea", 1},
                // Methods.
                {"Menu", "popup", 0b11},
                {"DetailsView", "setColumnWidth", 0b10},
                {"StatusBar", "addField", 0b1},
                {"Shell", "showWindowMenu", 0b110},
                // Events.
                {"Window", "resized", 0b11},
                {"Widget", "contextMenu", 0b11},
                {"Widget", "dropped", 0b1100},
                {"TabPage", "menuRequested", 0b11},
                {"ItemView", "menuRequested", 0b110},
                {"TreeView", "menuRequested", 0b110},
                {"Shell", "workAreaChanged", 0b1},
                {"Window", "screenChanged", 0b11},
                {"InputMethod", "fieldChanged", 0b10},
        };

        constexpr bool same(const char *a, const char *b) {
                while (*a != '\0' && *a == *b) {
                        ++a;
                        ++b;
                }
                return *a == *b;
        }

        /** @brief Returns @p cls's entry @p name's mask (0: no pixels). */
        constexpr uint8_t mask(const char *cls, const char *name) {
                for (const Entry &e : Entries)
                        if (same(e.cls, cls) && same(e.name, name)) return e.mask;
                return 0;
        }

        /**
         * @brief A program's logical @p n in device pixels at @p percent. A length the screen
         *        held (`MaxLength` at most) stays within it: what was in a property's range stays in.
         */
        constexpr int64_t in(int64_t n, uint16_t percent) {
                if (percent == 100 || n < -4095 || n > 4095) return n;
                const int64_t v = UiScale::px(int(n), percent);
                return n <= MaxLength && v > MaxLength ? MaxLength : v;
        }

        /** @brief Device pixels @p n in a program's logical ones at @p percent (rounded). */
        constexpr int64_t out(int64_t n, uint16_t percent) {
                if (percent == 100) return n;
                return (n * 100 + (n >= 0 ? percent / 2 : -(percent / 2))) / percent;
        }

        /** @brief @p v converted @p in (or out) if it is a number or a rectangle. */
        inline void convert(GuiProtocol::Value &v, uint16_t percent, bool toDevice) {
                if (percent == 100) return;
                const auto f = [&](int64_t n) {
                        return toDevice ? in(n, percent) : out(n, percent);
                };
                if (v.tag == GuiProtocol::Tag::Int) {
                        v.number = f(v.number);
                } else if (v.tag == GuiProtocol::Tag::Rect) {
                        v.rect.x = int32_t(f(v.rect.x));
                        v.rect.y = int32_t(f(v.rect.y));
                        v.rect.width = uint32_t(f(v.rect.width));
                        v.rect.height = uint32_t(f(v.rect.height));
                }
                return;
        }

} // namespace GuiPixels

BMDS_NAMESPACE_END
