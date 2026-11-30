/**
 * @file      switcherlayout.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * Alt+Tab's box: a grid of icons and a title (devplan/gui.md §4n); in tablet mode the overview's
 * rows (devplan/tablet-shell.md §4.5).
 */

#include <bmds/switcherlayout.h>

BMDS_NAMESPACE_BEGIN

void SwitcherLayout::layout(size_t count, uint16_t maxWidth) {
        _rows = false;
        _count = count > 0 ? count : 1;
        // As many columns as fit (8 at most), the rows filled from the top.
        size_t fit = maxWidth > 2 * Margin ? size_t(maxWidth - 2 * Margin) / Cell : 1;
        if (fit == 0) fit = 1;
        if (fit > MaxColumns) fit = MaxColumns;
        _columns = _count < fit ? _count : fit;
        const size_t rows = (_count + _columns - 1) / _columns;
        uint32_t     width = uint32_t(_columns) * Cell + 2u * Margin;
        if (width < MinWidth) width = MinWidth;
        if (width > maxWidth) width = maxWidth;
        _width = static_cast<uint16_t>(width & ~3u);
        // The grid centred, on a 4-pixel column.
        const uint32_t grid = uint32_t(_columns) * Cell;
        _left = static_cast<uint16_t>(grid < _width ? ((_width - grid) / 2) & ~3u : 0);
        _height = static_cast<uint16_t>(Margin + rows * Cell + Gap + TitleHeight + Margin);
        _cellWidth = _cellHeight = Cell;
        return;
}

void SwitcherLayout::layoutRows(size_t count, uint16_t width, uint16_t height) {
        _rows = true;
        _count = count > 0 ? count : 1;
        _width = static_cast<uint16_t>(width & ~3u);
        _height = height;
        const uint32_t margin = RowMargin;
        const uint32_t room = _width > 2 * margin ? _width - 2 * margin : 4;
        // As many columns as their least width allows (three at most), no more than the rows.
        size_t fit = (room + margin) / (uint32_t(RowMinWidth) + margin);
        if (fit == 0) fit = 1;
        if (fit > MaxRowColumns) fit = MaxRowColumns;
        _columns = _count < fit ? _count : fit;
        // Each as wide as its share, half as wide again as the least at most; the lot centred.
        uint32_t       cell = (room - (_columns - 1) * margin) / _columns;
        const uint32_t most = uint32_t(RowMinWidth) * 3 / 2;
        if (cell > most) cell = most;
        _cellWidth = static_cast<uint16_t>(cell & ~3u);
        const uint32_t used = _columns * _cellWidth + (_columns - 1) * margin;
        _left = static_cast<uint16_t>(used < _width ? ((_width - used) / 2) & ~3u : 0);
        // Rows of their height, shorter if they don't fit (an icon's height at least).
        const size_t   perColumn = (_count + _columns - 1) / _columns;
        const uint32_t gap = RowGap;
        const uint32_t tall = _height > 2 * margin ? _height - 2 * margin : 0;
        uint32_t       row = (tall > (perColumn - 1) * gap ? tall - (perColumn - 1) * gap : 0) / perColumn;
        if (row > uint32_t(RowHeight)) row = RowHeight;
        const uint32_t least = uint32_t(IconSide) + 4;
        if (row < least) row = least;
        _cellHeight = static_cast<uint16_t>(row);
        return;
}

Rect SwitcherLayout::cellRect(size_t i) const {
        if (i >= _count) return Rect();
        if (_rows) {
                // Left to right, then down.
                return Rect{static_cast<uint16_t>(_left + (i % _columns) * (_cellWidth + RowMargin)),
                            static_cast<uint16_t>(RowMargin + (i / _columns) * (_cellHeight + RowGap)), _cellWidth,
                            _cellHeight};
        }
        return Rect{static_cast<uint16_t>(_left + (i % _columns) * Cell),
                    static_cast<uint16_t>(Margin + (i / _columns) * Cell), Cell, Cell};
}

Rect SwitcherLayout::iconRect(size_t i) const {
        const Rect c = cellRect(i);
        if (c.isEmpty()) return c;
        if (_rows) {
                const uint16_t side = IconSide;
                const uint16_t inset = uint16_t(((c.height - side) / 2 + 3) & ~3u);
                return Rect{static_cast<uint16_t>(c.x + inset), static_cast<uint16_t>(c.y + (c.height - side) / 2),
                            side, side};
        }
        const uint16_t Inset = uint16_t(((Cell - IconSide) / 2) & ~3u); // on a column (an 84-pixel cell at 175 %)
        return Rect{static_cast<uint16_t>(c.x + Inset), static_cast<uint16_t>(c.y + Inset), IconSide, IconSide};
}

Rect SwitcherLayout::titleRect() const {
        if (_rows) return Rect();
        const size_t rows = (_count + _columns - 1) / _columns;
        return Rect{Margin, static_cast<uint16_t>(Margin + rows * Cell + Gap),
                    static_cast<uint16_t>(_width - 2 * Margin), TitleHeight};
}

Rect SwitcherLayout::closeRect(size_t i) const {
        const Rect c = cellRect(i);
        if (!_rows || c.isEmpty()) return Rect();
        // A square of the row's height at its right, from a 4-pixel column.
        const uint16_t x = static_cast<uint16_t>((c.right() - c.height) & ~3u);
        return Rect{x, c.y, static_cast<uint16_t>(c.right() - x), c.height};
}

Rect SwitcherLayout::textRect(size_t i) const {
        const Rect c = cellRect(i);
        if (!_rows || c.isEmpty()) return Rect();
        const Rect     icon = iconRect(i);
        const Rect     close = closeRect(i);
        const uint16_t x = static_cast<uint16_t>((icon.right() + (icon.x - c.x) + 3) & ~3u);
        return Rect{x, c.y, static_cast<uint16_t>(close.x > x ? close.x - x : 0), c.height};
}

int SwitcherLayout::cellAt(int x, int y) const {
        for (size_t i = 0; i < _count; ++i) {
                const Rect c = cellRect(i);
                if (x >= c.x && x < int(c.right()) && y >= c.y && y < int(c.bottom())) return int(i);
        }
        return -1;
}

BMDS_NAMESPACE_END
