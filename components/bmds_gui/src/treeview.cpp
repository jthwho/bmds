/**
 * @file      treeview.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * A tree of folders (devplan/filebrowser.md §4g).
 */

#include <cstdio>
#include <cstring>
#include <bmds/bitmapfont.h>
#include <bmds/guiwindow.h>
#include <bmds/treeview.h>
#include <bmds/uiscale.h>

BMDS_NAMESPACE_BEGIN

namespace {

        using Role = WindowPalette::Role;

        constexpr uint8_t  KeypadMinus = 0x56;
        constexpr uint8_t  KeypadPlus = 0x57;
        constexpr UiScale::PxText BoxSide{9};

        Rect cut(int x, int y, int w, int h, const Rect &clip) {
                const int l = x > clip.x ? x : clip.x, t = y > clip.y ? y : clip.y;
                const int r = x + w < int(clip.right()) ? x + w : int(clip.right());
                const int b = y + h < int(clip.bottom()) ? y + h : int(clip.bottom());
                if (r <= l || b <= t) return Rect();
                return Rect{uint16_t(l), uint16_t(t), uint16_t(r - l), uint16_t(b - t)};
        }

} // namespace

TreeView::TreeView(Widget *parent) : ItemView(parent) {
        setSingleSelection(true);
        setLineSteps(uint16_t(UiScale::pxColumn(16)), rowHeight());
        setModel(&_model);
}

void TreeView::setIcons(const Icon *root, const Icon *folder, const Icon *open) {
        _rootIcon = root;
        _folderIcon = folder;
        _openIcon = open;
        update();
        return;
}

void TreeView::setChildIcon(StringView name, const Icon *icon) {
        std::snprintf(_childName, sizeof(_childName), "%.*s", int(name.size()), name.data());
        _childIcon = icon;
        update();
        return;
}

Error TreeView::setPathIcon(StringView path, const Icon *icon) {
        if (path.size() >= sizeof(PathIcon::path)) return Error::Invalid;
        PathIcon *free = nullptr;
        for (PathIcon &e : _pathIcons) {
                if (e.icon == nullptr) {
                        if (free == nullptr) free = &e;
                        continue;
                }
                if (StringView(e.path) != path) continue;
                e.icon = icon;
                update();
                return Error::Ok;
        }
        if (icon == nullptr) return Error::Ok;
        if (free == nullptr) return Error::Full;
        std::snprintf(free->path, sizeof(free->path), "%.*s", int(path.size()), path.data());
        free->icon = icon;
        update();
        return Error::Ok;
}

void TreeView::clearPathIcons() {
        for (PathIcon &e : _pathIcons) e.icon = nullptr;
        update();
        return;
}

Error TreeView::mark(StringView path, const StringView *badge, int attention) {
        if (path.size() > MaxMarkPath) return Error::Invalid;
        size_t at = 0;
        while (at < _marks.size() && StringView(_marks[at].path) != path) ++at;
        if (at == _marks.size()) {
                if ((badge == nullptr || badge->isEmpty()) && attention <= 0) return Error::Ok; // nothing to mark
                Mark m;
                std::memcpy(m.path, path.data(), path.size());
                const Error err = _marks.append(m);
                if (err.isError()) return err;
        }
        Mark &m = _marks[at];
        bool  changed = false;
        if (badge != nullptr) {
                size_t n = badge->size() < MaxBadge ? badge->size() : MaxBadge;
                while (n > 0 && n < badge->size() && (uint8_t((*badge)[n]) & 0xc0) == 0x80) --n;
                if (StringView(m.badge) != badge->left(n)) {
                        std::memcpy(m.badge, badge->data(), n);
                        m.badge[n] = '\0';
                        changed = true;
                }
        }
        if (attention >= 0) {
                const uint8_t level = attention > 2 ? 2 : uint8_t(attention);
                changed = changed || m.attention != level;
                m.attention = level;
        }
        if (m.badge[0] == '\0' && m.attention == 0) _marks.removeAt(at);
        if (changed) update();
        return Error::Ok;
}

Error TreeView::setBadge(StringView path, StringView badge) {
        return mark(path, &badge, -1);
}

Error TreeView::setAttention(StringView path, uint8_t level) {
        return mark(path, nullptr, level);
}

uint8_t TreeView::attention(StringView path) const {
        for (size_t i = 0; i < _marks.size(); ++i)
                if (StringView(_marks[i].path) == path) return _marks[i].attention;
        return 0;
}

void TreeView::clearMarks() {
        if (_marks.size() == 0) return;
        _marks.clear();
        update();
        return;
}

void TreeView::changedRows(int keep) {
        resetSelecting(keep, false);
        if (keep >= 0) showRow(size_t(keep));
        return;
}

Error TreeView::addRoot(StringView path) {
        const Error err = _rows.addRoot(path);
        if (err.isOk()) {
                changedRows(current());
                tellRowsChanged();
        }
        return err;
}

Error TreeView::setChildren(size_t row, Span<const StringView> names) {
        // The selected row found again by its path (it may be under this one).
        String    path(MemSpace::Psram);
        const int was = current();
        if (was >= 0 && _rows.pathOf(size_t(was), path).isError()) path.clear();
        const Error err = _rows.setChildren(row, names);
        if (err.isError()) return err;
        int keep = was >= 0 ? _rows.find(path.view()) : -1;
        if (was >= 0 && keep < 0) keep = int(row); // it went: the row it was under
        changedRows(keep);
        tellRowsChanged();
        return Error::Ok;
}

void TreeView::expand(size_t row) {
        if (row >= _rows.count()) return;
        const uint8_t flags = _rows.row(row).flags;
        if ((flags & TreeRows::Expanded) != 0 || (flags & TreeRows::HasChildren) == 0) return;
        if (_expanding != nullptr) _expanding(_expandingArg, *this, row);
        return;
}

void TreeView::collapse(size_t row) {
        if (row >= _rows.count() || (_rows.row(row).flags & TreeRows::Expanded) == 0) return;
        const size_t end = _rows.endOf(row);
        const int    was = current();
        _rows.collapse(row);
        if (was > int(row) && size_t(was) < end) {
                // It was under the row collapsed: the selection moves up to it.
                resetSelecting(int(row), true);
                showRow(row);
                tellRowsChanged();
                return;
        }
        changedRows(was > int(row) ? was - int(end - row - 1) : was);
        tellRowsChanged();
        return;
}

void TreeView::setHasChildren(size_t row, bool has) {
        if (row >= _rows.count()) return;
        _rows.setHasChildren(row, has);
        update();
        return;
}

void TreeView::clear() {
        _rows.clear();
        modelReset();
        tellRowsChanged();
        return;
}

int TreeView::selectPath(StringView path) {
        const int row = _rows.find(path);
        if (row >= 0 && row != current()) selectOnly(row);
        return row;
}

void TreeView::styleChanged() {
        setLineSteps(uint16_t(UiScale::pxColumn(16)), rowHeight());
        ItemView::styleChanged();
        return;
}

void TreeView::relayout() {
        uint32_t width = 0;
        for (size_t r = 0; r < _rows.count(); ++r) {
                const uint32_t right =
                        textX(_rows.row(r).depth) + font().textWidth(_rows.name(r)) + UiScale::pxColumn(4);
                if (right > width) width = right;
        }
        setContentSize(width, uint32_t(_rows.count()) * rowHeight());
        return;
}

ContentRect TreeView::rowRect(size_t row) const {
        return ContentRect{0, uint32_t(row) * rowHeight(), contentWidth() > 0 ? contentWidth() : 1, rowHeight()};
}

int TreeView::rowAt(uint32_t x, uint32_t y) const {
        (void)x;
        const size_t row = y / rowHeight();
        return row < _rows.count() ? int(row) : -1;
}

bool TreeView::onBox(size_t row, uint32_t x) const {
        if ((_rows.row(row).flags & TreeRows::HasChildren) == 0) return false;
        const uint32_t left = uint32_t(_rows.row(row).depth) * Indent;
        return x >= left && x < left + Indent;
}

bool TreeView::onName(size_t row, uint32_t x, uint32_t y) const {
        (void)y;
        return x >= textX(_rows.row(row).depth);
}

size_t TreeView::neighbour(size_t row, int dx, int dy) const {
        (void)dx;
        if (dy < 0) return row > 0 ? row - 1 : row;
        if (dy > 0) return row + 1 < _rows.count() ? row + 1 : row;
        return row;
}

void TreeView::activate(size_t row) {
        if (row < _rows.count()) {
                if ((_rows.row(row).flags & TreeRows::Expanded) != 0) {
                        collapse(row);
                } else {
                        expand(row);
                }
        }
        ItemView::activate(row);
        return;
}

void TreeView::mousePressed(const WindowManager::MouseEvent &event) {
        const Rect v = viewport();
        if (event.button == PointerEvent::Left && event.x >= v.x && event.y >= v.y && event.x < v.right() &&
            event.y < v.bottom()) {
                const int row = rowAt(contentX(event.x), contentY(event.y));
                if (row >= 0 && onBox(size_t(row), contentX(event.x))) {
                        if ((_rows.row(size_t(row)).flags & TreeRows::Expanded) != 0) {
                                collapse(size_t(row));
                        } else {
                                expand(size_t(row));
                        }
                        return;
                }
        }
        ItemView::mousePressed(event);
        return;
}

bool TreeView::keyPressed(const KeyEvent &event) {
        const int row = current();
        if (row >= 0 && !event.hasCtrl() && !event.hasAlt()) {
                const uint8_t flags = _rows.row(size_t(row)).flags;
                const bool    open = (flags & TreeRows::Expanded) != 0;
                switch (event.usage) {
                        case HidKey::Right:
                                if (!open) {
                                        expand(size_t(row));
                                } else if (size_t(row) + 1 < _rows.count()) {
                                        selectOnly(row + 1);
                                }
                                return true;
                        case HidKey::Left:
                                if (open) {
                                        collapse(size_t(row));
                                } else if (_rows.parent(size_t(row)) >= 0) {
                                        selectOnly(_rows.parent(size_t(row)));
                                }
                                return true;
                        case KeypadPlus: expand(size_t(row)); return true;
                        case KeypadMinus: collapse(size_t(row)); return true;
                        default: break;
                }
        }
        return ItemView::keyPressed(event);
}

Rect TreeView::nameRect(size_t row) const {
        GuiWindow *w = window();
        if (row >= _rows.count() || w == nullptr) return Rect();
        const Point s = mapToGlobal(Point{}); // its corner on the screen
        const Rect v = viewport();
        const int  u = UiScale::textWhole();
        const int  x = int(v.x) + int(textX(_rows.row(row).depth)) - int(scrollX()) - UiScale::pxColumn(4);
        const int  y = int(v.y) + int(row) * rowHeight() - int(scrollY()) + u;
        return Rect{uint16_t(s.x + (x > 0 ? x : 0)), uint16_t(s.y + y), uint16_t(UiScale::pxColumn(160)),
                    uint16_t(rowHeight() - 2 * u)};
}

void TreeView::paintRows(Painter &painter, const Rect &viewport) {
        const WindowPalette &p = painter.palette();
        const uint32_t       background = p.color(Role::FaceHighlight);
        (void)painter.fill(viewport, background);
        const size_t first = scrollY() / rowHeight();
        const size_t last = (scrollY() + viewport.height) / rowHeight();
        const bool   focus = showsFocus();
        int          pathRows[MaxPathIcons]; // setPathIcon()'s rows, found once
        for (size_t k = 0; k < MaxPathIcons; ++k)
                pathRows[k] = _pathIcons[k].icon != nullptr ? _rows.find(StringView(_pathIcons[k].path)) : -1;
        // The marks of the rows shown (the first VisibleMarks of them), found once.
        constexpr size_t VisibleMarks = 128;
        int16_t          marks[VisibleMarks];
        for (int16_t &m : marks) m = -1;
        for (size_t k = 0; k < _marks.size(); ++k) {
                const int row = _rows.find(StringView(_marks[k].path));
                if (row >= int(first) && size_t(row) <= last && size_t(row) - first < VisibleMarks)
                        marks[size_t(row) - first] = int16_t(k);
        }
        for (size_t row = first; row <= last && row < _rows.count(); ++row) {
                const TreeRows::Row &r = _rows.row(row);
                const int            y = int(viewport.y) + int(row) * rowHeight() - int(scrollY());
                const int            x = int(viewport.x) - int(scrollX()) + int(r.depth) * Indent;
                const bool           open = (r.flags & TreeRows::Expanded) != 0;
                if ((r.flags & TreeRows::HasChildren) != 0) {
                        // The box: an outline, a minus, and a plus's upright while closed.
                        const int      bx = x + (Indent - BoxSide) / 2, by = y + (rowHeight() - BoxSide) / 2;
                        const uint32_t edge = p.color(Role::FaceShadow), mark = p.color(Role::FaceText);
                        const int      u = UiScale::textWhole(); // its lines u thick
                        const int      side = BoxSide;
                        const Rect parts[] = {cut(bx, by, side, u, viewport), cut(bx, by + side - u, side, u, viewport),
                                              cut(bx, by + u, u, side - 2 * u, viewport),
                                              cut(bx + side - u, by + u, u, side - 2 * u, viewport)};
                        for (const Rect &e : parts)
                                if (!e.isEmpty()) (void)painter.fill(e, edge);
                        const int  mid = (side - u) / 2;
                        const Rect minus = cut(bx + 2 * u, by + mid, side - 4 * u, u, viewport);
                        if (!minus.isEmpty()) (void)painter.fill(minus, mark);
                        const Rect upright = cut(bx + mid, by + 2 * u, u, side - 4 * u, viewport);
                        if (!open && !upright.isEmpty()) (void)painter.fill(upright, mark);
                }
                const Icon *icon = r.depth == 0 && _rootIcon != nullptr ? _rootIcon
                                   : open && _openIcon != nullptr       ? _openIcon
                                                                        : _folderIcon;
                if (r.depth == 1 && _childIcon != nullptr && _rows.name(row) == StringView(_childName))
                        icon = _childIcon;
                for (size_t k = 0; k < MaxPathIcons; ++k)
                        if (pathRows[k] == int(row)) icon = _pathIcons[k].icon;
                if (icon != nullptr && icon->isValid() && icon->height <= GuiStyle::IconSize)
                        (void)painter.image(x + Indent, y + (rowHeight() - icon->height) / 2, *icon, background);
                if (int(row) == editing()) continue;
                const StringView name = _rows.name(row);
                const int        tx = int(viewport.x) - int(scrollX()) + int(textX(r.depth));
                const int        tw = int(font().textWidth(name));
                const bool       selected = selection().isSelected(row);
                const bool       current = int(row) == this->current();
                const uint32_t   bg = drawLabel(painter, viewport, tx - 2 * UiScale::textWhole(), y,
                                                tw + 4 * UiScale::textWhole(), selected, focus, current, background);
                const Mark    *m = row - first < VisibleMarks && marks[row - first] >= 0
                                           ? &_marks[size_t(marks[row - first])]
                                           : nullptr;
                const uint8_t  level = m != nullptr ? m->attention : 0;
                const uint32_t fg = selected && focus ? p.color(Role::HighlightText)
                                    : level == 2      ? p.color(Role::CloseBox)
                                    : level == 1      ? p.color(Role::Highlight)
                                                      : p.color(Role::FaceText);
                const int      ty = y + (rowHeight() - textHeight()) / 2;
                (void)painter.text(tx, ty, name, font(), fg, bg, uint16_t(tw > 0 ? tw : 1));
                if (m != nullptr && m->badge[0] != '\0') {
                        // The badge in a pill after the name, its text on a column (as a tab's).
                        const StringView badge(m->badge);
                        const int        bw = int(font().textWidth(badge));
                        const int        bx = (tx + tw + UiScale::px(8) + 3) & ~3;
                        const uint32_t   pill = level == 2   ? p.color(Role::CloseBox)
                                                : level == 1 ? p.color(Role::Highlight)
                                                             : p.color(Role::FaceShadow);
                        const uint32_t   ink = level == 2 ? p.color(Role::CloseMark) : p.color(Role::HighlightText);
                        const Rect       box =
                                cut(bx - UiScale::pxColumn(4), y, bw + UiScale::pxColumn(8), rowHeight(), viewport);
                        if (!box.isEmpty()) {
                                (void)painter.fill(box, pill);
                                (void)painter.text(bx, ty, badge, font(), ink, pill, uint16_t(bw > 0 ? bw : 1));
                        }
                }
                if (!selected && focus && current)
                        focusRect(painter, viewport, tx - 2 * UiScale::textWhole(), y, tw + 4 * UiScale::textWhole());
        }
        return;
}

BMDS_NAMESPACE_END
