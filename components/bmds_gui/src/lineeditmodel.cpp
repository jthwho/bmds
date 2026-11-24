/**
 * @file      lineeditmodel.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * A line of text being edited (devplan/gui.md §4q).
 */

#include <cstring>
#include <bmds/lineeditmodel.h>
#include <bmds/utf8.h>

BMDS_NAMESPACE_BEGIN

namespace {

        bool isContinuation(char ch) {
                return Utf8::isContinuation(static_cast<uint8_t>(ch));
        }

} // namespace

size_t LineEditModel::before(size_t at) const {
        if (at == 0) return 0;
        --at;
        while (at > 0 && isContinuation(_text[at])) --at;
        return at;
}

size_t LineEditModel::after(size_t at) const {
        if (at >= _length) return _length;
        ++at;
        while (at < _length && isContinuation(_text[at])) ++at;
        return at;
}

void LineEditModel::setText(StringView text) {
        _length = 0;
        _cursor = _anchor = 0;
        (void)insert(text);
        _anchor = _cursor;
        return;
}

void LineEditModel::selectAll() {
        _anchor = 0;
        _cursor = _length;
        return;
}

void LineEditModel::removeSelection() {
        const size_t from = selectionStart(), to = selectionEnd();
        std::memmove(_text + from, _text + to, _length - to);
        _length -= to - from;
        _text[_length] = '\0';
        _cursor = _anchor = from;
        return;
}

bool LineEditModel::insert(StringView text) {
        bool changed = hasSelection();
        if (changed) removeSelection();
        size_t i = 0;
        while (i < text.size()) {
                // A whole character, or nothing.
                size_t n = 1;
                while (i + n < text.size() && isContinuation(text[i + n])) ++n;
                const auto lead = static_cast<uint8_t>(text[i]);
                if (lead < 0x20 || lead == 0x7f) { // controls (a pasted LF, a tab) left out
                        i += n;
                        continue;
                }
                if (_length + n > _max) break;
                std::memmove(_text + _cursor + n, _text + _cursor, _length - _cursor);
                std::memcpy(_text + _cursor, text.data() + i, n);
                _length += n;
                _cursor += n;
                i += n;
                changed = true;
        }
        _text[_length] = '\0';
        _anchor = _cursor;
        return changed;
}

bool LineEditModel::backspace() {
        if (hasSelection()) {
                removeSelection();
                return true;
        }
        if (_cursor == 0) return false;
        _anchor = before(_cursor);
        removeSelection();
        return true;
}

bool LineEditModel::erase() {
        if (hasSelection()) {
                removeSelection();
                return true;
        }
        if (_cursor == _length) return false;
        _anchor = after(_cursor);
        removeSelection();
        return true;
}

void LineEditModel::left(bool select) {
        if (!select && hasSelection()) {
                _cursor = _anchor = selectionStart();
                return;
        }
        _cursor = before(_cursor);
        if (!select) _anchor = _cursor;
        return;
}

void LineEditModel::right(bool select) {
        if (!select && hasSelection()) {
                _cursor = _anchor = selectionEnd();
                return;
        }
        _cursor = after(_cursor);
        if (!select) _anchor = _cursor;
        return;
}

void LineEditModel::setCursor(size_t offset, bool select) {
        if (offset > _length) offset = _length;
        while (offset > 0 && offset < _length && isContinuation(_text[offset])) --offset;
        _cursor = offset;
        if (!select) _anchor = _cursor;
        return;
}

BMDS_NAMESPACE_END
