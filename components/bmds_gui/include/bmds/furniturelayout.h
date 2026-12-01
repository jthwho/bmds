/**
 * @file      furniturelayout.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <bmds/config.h>
#include <bmds/rect.h>
#include <bmds/span.h>
#include <bmds/uiscale.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief A menu bar's titles, pure (`devplan/filebrowser.md` §4e): side by
 *        side from the left, each its text and padding, on 4-pixel columns.
 *
 * @par Thread Safety
 * Reentrant.
 */
struct MenuBarLayout {
                static constexpr UiScale::PxColumn Pad{8}; ///< Each side of a title's text.

                /**
                 * @brief Places titles whose texts are @p textWidths wide from @p x,
                 *        @p height high at @p y, into @p out (as many as there are).
                 */
                static void place(Span<const uint16_t> textWidths, uint16_t x, uint16_t y, uint16_t height,
                                  Span<Rect> out);

                /** @brief Returns the title at (@p x, @p y), or -1. */
                static int titleAt(Span<const Rect> titles, int x, int y);

                /** @brief Returns the title @p step from @p from among @p count, around the ends. */
                static size_t neighbour(size_t from, int step, size_t count);
};

/**
 * @brief Where a splitter's handle goes, pure: each side at least its least.
 *
 * @par Thread Safety
 * Reentrant.
 */
struct SplitterLayout {
                static constexpr UiScale::PxColumn Handle{4}; ///< The handle's thickness.

                /**
                 * @brief Returns the first side's size for @p wanted along @p length:
                 *        a multiple of @p unit, no less than @p firstLeast and leaving
                 *        the second side @p secondLeast (when both can't be, the
                 *        first side's least wins), within the length.
                 */
                static uint16_t firstSize(int wanted, uint16_t length, uint16_t firstLeast, uint16_t secondLeast,
                                          uint16_t unit);

                /**
                 * @brief Returns true if @p first and @p second fit side by side in
                 *        @p length with the handle between (a `MasterDetail` split).
                 */
                static bool fits(uint16_t length, uint16_t first, uint16_t second);
};

/**
 * @brief Where a form's labels go, pure (`FormLayout`; `devplan/tablet-shell.md`
 *        §4.6 item 5): beside their fields, or over them where that doesn't fit.
 *
 * @par Thread Safety
 * Reentrant.
 */
struct FormLabels {
                static constexpr UiScale::PxColumn Gap{8};          ///< The label column to the fields.
                static constexpr UiScale::PxColumn FieldLeast{160}; ///< The fields' least beside the labels.

                /**
                 * @brief Returns true if labels @p widest wide go over their fields in a
                 *        form @p width wide: they would take more than half of it, or leave
                 *        the fields (from the next 4-pixel column after the gap) less than
                 *        `FieldLeast`.
                 */
                static bool stacked(uint16_t widest, uint16_t width);
};

/**
 * @brief Touch mode's hit areas, pure (`devplan/tablet-shell.md` §4.6 item 1): a target drawn
 *        smaller than a finger's reaches past its edges, half the shortfall each side; the
 *        nearest target within reach takes a press on nothing else.
 *
 * @par Thread Safety
 * Reentrant.
 */
struct TouchReach {
                /** @brief Returns how far past each edge a side @p drawn long reaches, for @p target. */
                static constexpr uint16_t reach(uint16_t drawn, uint16_t target) {
                        return drawn < target ? uint16_t((target - drawn + 1) / 2) : uint16_t(0);
                }

                /**
                 * @brief Returns the squared distance from (@p x, @p y) to @p shown (what shows of a
                 *        target @p width × @p height), or -1 if it is beyond the target's reach for
                 *        @p target (0: on it).
                 */
                static int64_t distance(const Rect &shown, uint16_t width, uint16_t height, int x, int y,
                                        uint16_t target);

                /** @brief Returns the point of @p r (not empty) nearest (@p x, @p y). */
                static Point nearest(const Rect &r, int x, int y);
};

/**
 * @brief A progress bar's blocks, pure (as Windows 95's: blocks with gaps).
 *
 * @par Thread Safety
 * Reentrant.
 */
struct ProgressLayout {
                static constexpr UiScale::PxColumn Block{8}; ///< A block's width.
                static constexpr UiScale::PxColumn Gap{4};   ///< Between blocks (blocks on 4-pixel columns).

                /** @brief Returns the blocks that fit @p width. */
                static uint16_t capacity(uint16_t width) {
                        return static_cast<uint16_t>((width + Gap) / (Block + Gap));
                }

                /**
                 * @brief Returns the blocks showing @p value of @p maximum in @p width:
                 *        rounded down, all of them only at the maximum.
                 */
                static uint16_t blocks(uint64_t value, uint64_t maximum, uint16_t width);
};

/**
 * @brief A dialog's buttons, pure: a row at the right, each its text and
 *        padding or a least width, on 4-pixel columns.
 *
 * @par Thread Safety
 * Reentrant.
 */
struct ButtonRow {
                static constexpr UiScale::PxColumn MinWidth{76}; ///< A button's least width.
                static constexpr UiScale::PxColumn Spacing{8};   ///< Between buttons.

                /** @brief Returns the width of a button whose text is @p textWidth wide. */
                static uint16_t buttonWidth(uint16_t textWidth);

                /** @brief Returns the row's width: the buttons and the spacing between. */
                static uint16_t width(Span<const uint16_t> textWidths);

                /**
                 * @brief Places buttons (texts @p textWidths wide) in a row ending
                 *        at @p right, @p height high at @p y, into @p out.
                 */
                static void place(Span<const uint16_t> textWidths, uint16_t right, uint16_t y, uint16_t height,
                                  Span<Rect> out);
};

BMDS_NAMESPACE_END
