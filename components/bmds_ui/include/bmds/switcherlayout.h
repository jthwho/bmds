/**
 * @file      switcherlayout.h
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
#include <bmds/uiscale.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief Alt+Tab's box (`devplan/gui.md` §4n): its windows' icons in a grid
 *        of cells, the chosen window's title in a field under them. In tablet
 *        mode (`layoutRows()`) the overview (`devplan/tablet-shell.md` §4.5):
 *        a finger-sized row a window, its icon, its title and a close box, in
 *        columns where the screen is wide.
 *
 * Rectangles are the box's own (its top-left corner at 0, 0). Cells and
 * icons start on 4-pixel columns, as the painter draws pictures, and so does
 * the title's text area.
 *
 * @par Thread Safety
 * A plain value.
 */
class SwitcherLayout {
        public:
                static constexpr UiScale::PxIcon   IconSide{32};    ///< An icon's.
                static constexpr UiScale::PxColumn Cell{48};        ///< A cell's side: the icon, 8 pixels around.
                static constexpr UiScale::PxColumn Margin{12};      ///< Inside the box's edge.
                static constexpr UiScale::Px       TitleHeight{24}; ///< The title's field.
                static constexpr UiScale::Px       Gap{8};          ///< Between the cells and the field.
                static constexpr size_t   MaxColumns = 8;
                static constexpr UiScale::PxColumn MinWidth{256};
                static constexpr UiScale::Px       RowHeight{64};    ///< The overview's row, at most.
                static constexpr UiScale::PxColumn RowMargin{16};    ///< Around the overview's rows.
                static constexpr UiScale::Px       RowGap{8};        ///< Between them.
                static constexpr UiScale::PxColumn RowMinWidth{360}; ///< A column's least (more where wide).
                static constexpr size_t            MaxRowColumns = 3;

                /** @brief Lays out @p count cells (one at least), as wide as @p maxWidth allows. */
                void layout(size_t count, uint16_t maxWidth);

                /**
                 * @brief Lays out @p count rows (one at least) over a @p width × @p height overview:
                 *        left to right, then down; the rows shorter if they don't fit.
                 */
                void layoutRows(size_t count, uint16_t width, uint16_t height);

                /** @brief Returns whether it is the overview's rows (`layoutRows()`). */
                bool isRows() const { return _rows; }

                uint16_t width() const { return _width; }
                uint16_t height() const { return _height; }
                size_t   count() const { return _count; }
                size_t   columns() const { return _columns; }

                /** @brief Returns cell @p i's rectangle (empty past the cells). */
                Rect cellRect(size_t i) const;

                /** @brief Returns where cell @p i's icon goes (32 × 32, centred). */
                Rect iconRect(size_t i) const;

                /** @brief Returns the title's field (a sunken bevel around its text); empty in rows. */
                Rect titleRect() const;

                /** @brief Returns row @p i's title (between its icon and its close box); empty in a grid. */
                Rect textRect(size_t i) const;

                /** @brief Returns row @p i's close box (a square at its right); empty in a grid. */
                Rect closeRect(size_t i) const;

                /** @brief Returns the cell under (@p x, @p y), or -1. */
                int cellAt(int x, int y) const;

        private:
                uint16_t _width = 0;
                uint16_t _height = 0;
                uint16_t _left = 0; // the first column's left edge
                uint16_t _cellWidth = 0;
                uint16_t _cellHeight = 0;
                size_t   _count = 0;
                size_t   _columns = 1;
                bool     _rows = false;
};

BMDS_NAMESPACE_END
