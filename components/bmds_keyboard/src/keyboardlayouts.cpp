/**
 * @file      keyboardlayouts.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * The US layout's pages (devplan/tablet.md §5), all in rodata. Each page has the same first row
 * (the keys a terminal wants: Esc, Tab, Ctrl, the arrows) and the same last one (the page key,
 * the space bar, Hide, Enter).
 */

#include <bmds/inputevent.h>
#include "keyboardlayouts.h"

BMDS_NAMESPACE_BEGIN

namespace KeyboardLayouts {

        namespace {

                constexpr Key text(const char *t, const char *shifted = nullptr, uint8_t width = 10) {
                        Key k;
                        k.label = t;
                        k.text = t;
                        k.shifted = shifted;
                        k.width = width;
                        return k;
                }

                constexpr Key key(const char *label, uint8_t usage, uint8_t width) {
                        Key k;
                        k.label = label;
                        k.action = Action::Key;
                        k.usage = usage;
                        k.width = width;
                        return k;
                }

                constexpr Key act(const char *label, Action action, uint8_t width, uint8_t page = 0) {
                        Key k;
                        k.label = label;
                        k.action = action;
                        k.width = width;
                        k.page = page;
                        return k;
                }

                constexpr Key gap(uint8_t width) {
                        return act("", Action::Gap, width);
                }

                constexpr Key Extras[] = {
                        key("Esc", HidKey::Escape, 14),  key("Tab", HidKey::Tab, 14), act("Ctrl", Action::Ctrl, 15),
                        key("Left", HidKey::Left, 14),   key("Up", HidKey::Up, 14),   key("Down", HidKey::Down, 14),
                        key("Right", HidKey::Right, 15),
                };

                // ---- Letters

                constexpr Key LettersTop[] = {
                        text("q", "Q"), text("w", "W"), text("e", "E"), text("r", "R"), text("t", "T"),
                        text("y", "Y"), text("u", "U"), text("i", "I"), text("o", "O"), text("p", "P"),
                };
                constexpr Key LettersMiddle[] = {
                        gap(5),         text("a", "A"), text("s", "S"), text("d", "D"), text("f", "F"), text("g", "G"),
                        text("h", "H"), text("j", "J"), text("k", "K"), text("l", "L"), gap(5),
                };
                constexpr Key LettersBottom[] = {
                        act("Shift", Action::Shift, 15),
                        text("z", "Z"),
                        text("x", "X"),
                        text("c", "C"),
                        text("v", "V"),
                        text("b", "B"),
                        text("n", "N"),
                        text("m", "M"),
                        key("Bksp", HidKey::Backspace, 15),
                };
                constexpr Key LettersSpace[] = {
                        act("?123", Action::Page, 15, Symbols),
                        text(",", "!"),
                        text(" ", nullptr, 40),
                        text(".", "?"),
                        act("Hide", Action::Hide, 10),
                        key("Enter", HidKey::Enter, 15),
                };

                // ---- Digits and symbols

                constexpr Key SymbolsTop[] = {
                        text("1"), text("2"), text("3"), text("4"), text("5"),
                        text("6"), text("7"), text("8"), text("9"), text("0"),
                };
                constexpr Key SymbolsMiddle[] = {
                        text("@"), text("#"), text("$"), text("%"), text("&"),
                        text("-"), text("+"), text("("), text(")"), text("/"),
                };
                constexpr Key SymbolsBottom[] = {
                        act("=\\<", Action::Page, 15, MoreSymbols),
                        text("*"),
                        text("\""),
                        text("'"),
                        text(":"),
                        text(";"),
                        text("!"),
                        text("?"),
                        key("Bksp", HidKey::Backspace, 15),
                };
                constexpr Key SymbolsSpace[] = {
                        act("ABC", Action::Page, 15, Letters),
                        text(","),
                        text(" ", nullptr, 40),
                        text("."),
                        act("Hide", Action::Hide, 10),
                        key("Enter", HidKey::Enter, 15),
                };

                // ---- More symbols

                constexpr Key MoreTop[] = {
                        text("~"), text("`"), text("|"), text("\\"), text("{"),
                        text("}"), text("["), text("]"), text("<"),  text(">"),
                };
                constexpr Key MoreMiddle[] = {
                        text("^"), text("_"), text("="), text("£"), text("¥"),
                        text("¢"), text("°"), text("§"), text("«"), text("»"),
                };
                constexpr Key MoreBottom[] = {
                        act("?123", Action::Page, 15, Symbols),
                        text("©"),
                        text("®"),
                        text("±"),
                        text("×"),
                        text("÷"),
                        text("¿"),
                        text("¡"),
                        key("Bksp", HidKey::Backspace, 15),
                };

                template <size_t N> constexpr Row row(const Key (&keys)[N]) {
                        return Row{keys, N};
                }

                constexpr Page Pages[PageCount] = {
                        {{row(Extras), row(LettersTop), row(LettersMiddle), row(LettersBottom), row(LettersSpace)}, 5},
                        {{row(Extras), row(SymbolsTop), row(SymbolsMiddle), row(SymbolsBottom), row(SymbolsSpace)}, 5},
                        {{row(Extras), row(MoreTop), row(MoreMiddle), row(MoreBottom), row(SymbolsSpace)}, 5},
                };

                // Every row 100 wide, and no page with more keys than a window holds.
                constexpr bool checked() {
                        for (const Page &p : Pages) {
                                size_t keys = 0;
                                for (size_t r = 0; r < p.rowCount; ++r) {
                                        unsigned width = 0;
                                        for (size_t i = 0; i < p.rows[r].count; ++i) width += p.rows[r].keys[i].width;
                                        if (width != 100) return false;
                                        keys += p.rows[r].count;
                                }
                                if (keys > MaxKeys) return false;
                        }
                        return true;
                }
                static_assert(checked(), "a row isn't 100 wide, or a page has too many keys");

        } // namespace

        const Page &us(uint8_t id) {
                return Pages[id < PageCount ? id : uint8_t(Letters)];
        }

} // namespace KeyboardLayouts

BMDS_NAMESPACE_END
