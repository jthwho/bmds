/**
 * @file      formlayout.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * Forms: wrapped text, sections, labelled rows, scrolled by rows (devplan/gui.md §4u).
 */

#include <cstring>
#include <bmds/bitmapfont.h>
#include <bmds/formlayout.h>
#include <bmds/lineeditmodel.h>

BMDS_NAMESPACE_BEGIN

namespace {

        using Role = WindowPalette::Role;

        // @p text into @p out (@p size bytes with the NUL), cut on a character's boundary.
        void copyText(char *out, size_t size, StringView text) {
                size_t n = text.size() < size - 1 ? text.size() : size - 1;
                if (n < text.size())
                        while (n > 0 && (static_cast<uint8_t>(text[n]) & 0xc0u) == 0x80u) --n;
                std::memcpy(out, text.data(), n);
                out[n] = '\0';
                return;
        }

        uint16_t columnUp(uint32_t x) {
                return static_cast<uint16_t>((x + GuiStyle::Column - 1) & ~uint32_t(GuiStyle::Column - 1));
        }

} // namespace

// ---- TextBlock

TextBlock::TextBlock(Widget *parent, StringView text) : Widget(parent) {
        copyText(_text, sizeof(_text), text);
}

void TextBlock::setText(StringView text) {
        char next[MaxText + 1];
        copyText(next, sizeof(next), text);
        if (std::strcmp(next, _text) == 0) return;
        std::memcpy(_text, next, sizeof(_text));
        update();
        return;
}

void TextBlock::setColor(WindowPalette::Role role) {
        _role = role;
        update();
        return;
}

size_t TextBlock::wrapped(uint16_t width, StringView (&lines)[MaxLines]) const {
        if (_text[0] == '\0' || width == 0) return 0;
        return GuiStyle::wrap(StringView(_text), font(), width, Span<StringView>(lines, MaxLines));
}

GuiSize TextBlock::sizeHint() const {
        StringView   lines[MaxLines];
        const size_t n = wrapped(UINT16_MAX - 7, lines); // only its own line breaks
        uint32_t     width = 0;
        for (size_t i = 0; i < n; ++i) {
                const uint32_t w = font().textWidth(lines[i]);
                if (w > width) width = w;
        }
        return GuiSize{columnUp(width), static_cast<uint16_t>(n * textHeight())};
}

uint16_t TextBlock::heightForWidth(uint16_t width) const {
        StringView lines[MaxLines];
        return static_cast<uint16_t>(wrapped(width, lines) * textHeight());
}

void TextBlock::paint(Painter &painter) {
        const Rect    &r = rect();
        const uint32_t bg = painter.palette().color(Role::Face);
        const uint32_t fg = painter.palette().color(isEnabled() ? _role : Role::DisabledText);
        (void)painter.fill(r, bg);
        const uint16_t x = columnUp(r.x);
        if (x >= r.right()) return;
        StringView   lines[MaxLines];
        const size_t n = wrapped(static_cast<uint16_t>(r.right() - x), lines);
        for (size_t i = 0; i < n; ++i) {
                const uint32_t y = r.y + i * textHeight();
                if (y + textHeight() > r.bottom()) break;
                (void)painter.text(x, int(y), lines[i], font(), fg, bg, static_cast<uint16_t>(r.right() - x));
        }
        return;
}

// ---- FormSection

FormSection::FormSection(Widget *parent, StringView title) : Widget(parent) {
        copyText(_title, sizeof(_title), title);
}

void FormSection::setTitle(StringView title) {
        copyText(_title, sizeof(_title), title);
        update();
        return;
}

GuiSize FormSection::sizeHint() const {
        return GuiSize{columnUp(font().textWidth(StringView(_title)) + UiScale::pxColumn(16)),
                       static_cast<uint16_t>(Above + buttonHeight())};
}

void FormSection::paint(Painter &painter) {
        const WindowPalette &p = painter.palette();
        const Rect          &r = rect();
        const uint32_t       bg = p.color(Role::Face);
        (void)painter.fill(r, bg);
        const uint16_t x = columnUp(r.x);
        const uint32_t top = r.y + Above + (buttonHeight() - textHeight()) / 2;
        if (x >= r.right() || top + textHeight() > r.bottom()) return;
        const StringView title(_title);
        (void)painter.text(x, int(top), title, font(), p.color(isEnabled() ? Role::FaceText : Role::DisabledText), bg,
                           static_cast<uint16_t>(r.right() - x));
        // The etched line, from after the title to the right edge, at the text's middle.
        const uint32_t gap = uint32_t(UiScale::px(8));
        const uint32_t from = x + font().textWidth(title) + gap;
        if (from + gap > r.right()) return;
        const uint16_t u = GuiStyle::unit(); // each line's thickness
        const auto     y = static_cast<uint16_t>(top + textHeight() / 2);
        const auto     w = static_cast<uint16_t>(r.right() - from);
        (void)painter.fill(Rect{uint16_t(from), y, w, u}, p.color(Role::FaceShadow));
        (void)painter.fill(Rect{uint16_t(from), uint16_t(y + u), w, u}, p.color(Role::FaceHighlight));
        return;
}

// ---- FormRow

FormRow::FormRow(Widget *parent, StringView label, StringView help) : Widget(parent) {
        _label = Widget::create<Label>(this, label);
        _field = Widget::create<BoxLayout>(this, BoxLayout::Direction::Horizontal);
        if (_field != nullptr) _field->setSpacing(8);
        if (!help.isEmpty()) _help = Widget::create<TextBlock>(this, help);
        if (_help != nullptr) _help->setColor(Role::DisabledText);
}

FormRow::~FormRow() {
        if (_form != nullptr) _form->forget(this);
}

Error FormRow::setHelp(StringView text) {
        if (_help == nullptr && text.isEmpty()) return Error::Ok;
        if (_help == nullptr) {
                _help = Widget::create<TextBlock>(this, text);
                if (_help == nullptr) return Error::NoMem;
                _help->setColor(Role::DisabledText);
        }
        _help->setText(text);
        _help->setVisible(!text.isEmpty());
        layout();
        return Error::Ok;
}

uint16_t FormRow::labelHint() const {
        return _label != nullptr && !_label->text().isEmpty() ? _label->sizeHint().width : 0;
}

void FormRow::setLabelWidth(uint16_t width) {
        width = columnUp(width);
        if (width == _labelWidth) return;
        _labelWidth = width;
        layout();
        return;
}

void FormRow::setStacked(bool stacked) {
        if (stacked == _stacked) return;
        _stacked = stacked;
        layout();
        return;
}

uint16_t FormRow::labelAbove() const {
        return _stacked && labelHint() > 0 ? static_cast<uint16_t>(textHeight() + HelpGap) : 0;
}

uint16_t FormRow::fieldX(uint16_t width) const {
        const uint32_t x = _labelWidth > 0 && !_stacked ? uint32_t(_labelWidth) + Gap : 0;
        return static_cast<uint16_t>(x < width ? columnUp(x) : width);
}

uint16_t FormRow::fieldHeight() const {
        const uint16_t h = _field != nullptr ? _field->sizeHint().height : 0;
        return h > buttonHeight() ? h : buttonHeight();
}

GuiSize FormRow::sizeHint() const {
        const uint16_t fx = fieldX(UINT16_MAX);
        const GuiSize  f = _field != nullptr ? _field->sizeHint() : GuiSize();
        return GuiSize{static_cast<uint16_t>(fx + f.width), heightForWidth(static_cast<uint16_t>(fx + f.width))};
}

uint16_t FormRow::heightForWidth(uint16_t width) const {
        uint32_t h = uint32_t(labelAbove()) + fieldHeight();
        if (_help != nullptr && _help->isVisible()) {
                const uint16_t lines = _help->heightForWidth(static_cast<uint16_t>(width - fieldX(width)));
                if (lines > 0) h += HelpGap + lines;
        }
        return static_cast<uint16_t>(h > UINT16_MAX ? UINT16_MAX : h);
}

void FormRow::layout() {
        const Rect    &r = rect();
        const uint16_t fx = fieldX(r.width);
        const uint16_t fh = fieldHeight();
        const uint16_t fw = static_cast<uint16_t>(r.width - fx);
        const uint16_t above = labelAbove(); // stacked: the label's line, the field under it
        if (_label != nullptr && above > 0)
                _label->setGeometry(Rect{r.x, r.y, r.width, textHeight()});
        else if (_label != nullptr)
                _label->setGeometry(Rect{r.x, r.y, _labelWidth < r.width ? _labelWidth : r.width,
                                         fh < buttonHeight() ? fh : buttonHeight()});
        if (_field != nullptr) _field->setGeometry(Rect{uint16_t(r.x + fx), uint16_t(r.y + above), fw, fh});
        if (_help != nullptr && _help->isVisible()) {
                const uint32_t y = uint32_t(r.y) + above + fh + HelpGap;
                const uint32_t h = y < r.bottom() ? r.bottom() - y : 0;
                _help->setGeometry(Rect{uint16_t(r.x + fx), uint16_t(y), fw, uint16_t(h)});
        }
        return;
}

void FormRow::resized() {
        layout();
        return;
}

void FormRow::paint(Painter &painter) {
        fillOutsideChildren(painter, rect(), painter.palette().color(Role::Face));
        return;
}

// ---- FormLayout

FormLayout::FormLayout(Widget *parent) : ScrollView(parent) {}

FormLayout::~FormLayout() {
        for (size_t i = 0; i < _rowCount; ++i) _rows[i]->_form = nullptr; // destroyed with it, after this
}

FormSection *FormLayout::addSection(StringView title) {
        return Widget::create<FormSection>(this, title);
}

FormRow *FormLayout::addRow(StringView label, StringView help) {
        if (_rowCount == MaxRows) return nullptr;
        auto *row = Widget::create<FormRow>(this, label, help);
        if (row == nullptr) return nullptr;
        if (row->label() == nullptr || row->field() == nullptr || (!help.isEmpty() && row->help() == nullptr)) {
                row->destroy();
                return nullptr;
        }
        row->_form = this;
        _rows[_rowCount++] = row;
        return row;
}

void FormLayout::forget(FormRow *row) {
        for (size_t i = 0; i < _rowCount; ++i) {
                if (_rows[i] != row) continue;
                std::memmove(&_rows[i], &_rows[i + 1], (_rowCount - i - 1) * sizeof(_rows[0]));
                --_rowCount;
                return;
        }
        return;
}

void FormLayout::layingOut(uint16_t width) {
        // The label column: the widest label shown; stacked where that is more than half the width
        // or leaves the fields too little, so no label is cut nor field squeezed.
        uint16_t widest = 0;
        for (size_t i = 0; i < _rowCount; ++i) {
                if (!_rows[i]->isVisible()) continue;
                const uint16_t w = _rows[i]->labelHint();
                if (w > widest) widest = w;
        }
        _stacked = FormLabels::stacked(widest, width);
        for (size_t i = 0; i < _rowCount; ++i) {
                _rows[i]->setLabelWidth(widest);
                _rows[i]->setStacked(_stacked);
        }
        return;
}

BMDS_NAMESPACE_END
