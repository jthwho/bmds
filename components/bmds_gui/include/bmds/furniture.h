/**
 * @file      furniture.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <bmds/config.h>
#include <bmds/stringview.h>
#include <bmds/widget.h>
#include <bmds/uiscale.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief A row of flat buttons (an icon, or text) and separators
 *        (`devplan/filebrowser.md` §4e). Tab doesn't stop on its buttons. Too
 *        narrow for its buttons' texts, the buttons with icons show them alone
 *        (their texts their tooltips).
 *
 * @par Thread Safety
 * As `Widget`.
 */
class ToolBar : public BoxLayout {
        public:
                explicit ToolBar(Widget *parent);

                /**
                 * @brief Adds a flat button showing @p icon (kept by the caller; null:
                 *        its text instead), clicked to @p fn.
                 * @return The button, or null (no memory).
                 */
                Button *addButton(const Icon *icon, StringView text, Button::Clicked fn, void *arg);

                /** @brief Adds an etched line between groups. @return It, or null (no memory). */
                Widget *addSeparator();

                GuiSize sizeHint() const override;

        protected:
                /** @brief Where its buttons' texts don't fit, those with icons show the icons alone. */
                void resized() override;

        private:
                static constexpr size_t MaxButtons = 24; // those that may hide their texts

                Button *_buttons[MaxButtons] = {};
                size_t  _count = 0;
};

/**
 * @brief A window's status bar: sunken fields in a row
 *        (`devplan/filebrowser.md` §4e).
 *
 * @par Thread Safety
 * As `Widget`.
 */
class StatusBar : public BoxLayout {
        public:
                static constexpr size_t   MaxFields = 6;
                static constexpr UiScale::Px Height{24};

                explicit StatusBar(Widget *parent);

                /**
                 * @brief Adds a field @p width logical pixels wide (scaled where it is laid out; 0: it
                 *        stretches to the room left).
                 * @return Its number, or -1 (`MaxFields` already, or no memory).
                 */
                int addField(uint16_t width);

                /** @brief Sets field @p field's text. */
                void setText(size_t field, StringView text);

                GuiSize sizeHint() const override;

        private:
                Label *_fields[MaxFields] = {};
                size_t _count = 0;
};

/**
 * @brief Two widgets side by side (or one above the other) with a handle
 *        between, dragged to share the room (`devplan/filebrowser.md` §4e).
 *
 * Each side keeps at least its least. When the splitter is resized, the
 * first side keeps its size (a folder tree stays as wide). Side by side,
 * the first side's width is a multiple of 4 (the second starts on a column).
 * The pointer over the handle is a double arrow.
 *
 * @par Thread Safety
 * As `Widget`.
 */
class Splitter : public Widget {
        public:
                enum class Orientation : uint8_t {
                        Horizontal, ///< Side by side.
                        Vertical,   ///< One above the other.
                };

                Splitter(Widget *parent, Orientation orientation);

                /** @brief Places its sides @p orientation from now on. */
                void setOrientation(Orientation orientation);

                /** @brief Returns how its sides are placed. */
                Orientation orientation() const { return _orientation; }

                /**
                 * @brief Sets the two sides (its children; null: none), placed again: call
                 *        again after hiding or showing one (a side hidden leaves all the room
                 *        to the other, without a handle).
                 */
                void setWidgets(Widget *first, Widget *second);

                /** @brief Sets the first side's size (kept within the least sizes). */
                void setPosition(uint16_t firstSize);

                /** @brief Returns the first side's size. */
                uint16_t position() const { return _position; }

                /** @brief Sets each side's least size. */
                void setLeast(uint16_t first, uint16_t second);

                void                   paint(Painter &painter) override;
                bool                   ownsTouchAt(int x, int y) const override;
                void                   mousePressed(const WindowManager::MouseEvent &event) override;
                void                   mouseReleased(const WindowManager::MouseEvent &event) override;
                void                   mouseMoved(const WindowManager::MouseEvent &event) override;
                WindowManager::Pointer pointerAt(int x, int y) const override;

        protected:
                void resized() override;

                /** @brief Gives @p only (one of its sides) all the room, no handle (null: both, as set). */
                void setAlone(Widget *only);

        private:
                Rect     handle() const;
                uint16_t length() const;
                void     place();
                Widget  *alone() const;

                Widget     *_first = nullptr;
                Widget     *_second = nullptr;
                Orientation _orientation;
                uint16_t    _position = 0;
                uint16_t    _wanted = 0; // the size asked for (kept as the room changes)
                uint16_t    _leastFirst = 0;
                uint16_t    _leastSecond = 0;
                Widget     *_only = nullptr; // setAlone()'s
                int         _grab = -1; // the press on the handle, from the first side's start
};

/**
 * @brief A list and its page (`devplan/tablet-shell.md` §4.6 item 5): side by
 *        side where both fit, a splitter's handle between; else the page alone
 *        under a bar (≡ and its title), the list a drawer sliding in over the
 *        page from the left at the bar's tap.
 *
 * Make the list in `master()` and the page in `detail()`, each a column; the
 * bar is `detail()`'s first child. Side by side when its width is at least
 * the list's width and the page's least with the handle between
 * (`setSizes()`). The drawer closes at a tap beside it, Esc (outside a text
 * field), or `closeMaster()` (a choice made in it). `Changed` hears each
 * change of either (to give the list the focus as it opens, or close it at a
 * choice where it is a drawer).
 *
 * @par Thread Safety
 * As `Widget`.
 */
class MasterDetail : public Splitter {
        public:
                /** @brief Told it went side by side or not, or its drawer opened or closed. */
                using Changed = void (*)(void *arg, MasterDetail &view);

                static constexpr uint32_t SlideMs = 160; ///< The drawer's slide, in or out.

                explicit MasterDetail(Widget *parent);
                ~MasterDetail() override;

                /** @brief Returns the column to make the list in, or null (no memory). */
                BoxLayout *master() const { return _master; }

                /** @brief Returns the column to make the page in (after the bar), or null (no memory). */
                BoxLayout *detail() const { return _detail; }

                /**
                 * @brief Sets the list's width (side by side, as `setPosition()`, and the
                 *        drawer's) and the least each side keeps (as `setLeast()`): side by
                 *        side from @p masterWidth and @p detailLeast with the handle.
                 */
                void setSizes(uint16_t masterWidth, uint16_t masterLeast, uint16_t detailLeast);

                /** @brief Returns true if the list and the page are side by side. */
                bool isSplit() const { return _split; }

                /** @brief Returns true if the list shows: side by side, or its drawer open (or opening). */
                bool isMasterShown() const { return _split || _open; }

                /** @brief Slides the drawer in over the page, where the page is alone. */
                void openMaster();

                /** @brief Slides the drawer out (the bar's button focused if the focus was in it). */
                void closeMaster();

                /** @brief Sets the bar's title (the page's, where the page is alone). */
                void setTitle(StringView text);

                /** @brief Has @p fn told of changes (`Changed`). */
                void setChanged(Changed fn, void *arg) {
                        _changed = fn;
                        _changedArg = arg;
                        return;
                }

                bool keyBeforeChild(const KeyEvent &event) override;

        protected:
                void resized() override;
                void styleChanged() override;

        private:
                class Layer;
                class MenuButton;

                static void menuClicked(void *arg, Button &button);
                static void slideTick(void *arg);
                void        arrange(); // side by side or not, the sides placed, told if changed
                void        slideTo(bool open);
                void        setShown(uint16_t shown); // the drawer's width showing
                uint16_t    drawerWidth() const;
                bool        holds(const Widget *widget, const Widget *in) const;
                void        tell();

                Layer      *_layer = nullptr; // the list's: the first side, or the drawer over the page
                BoxLayout  *_master = nullptr;
                BoxLayout  *_detail = nullptr;
                BoxLayout  *_bar = nullptr;
                MenuButton *_menu = nullptr;
                Changed     _changed = nullptr;
                void       *_changedArg = nullptr;
                uint64_t    _slideUs = 0; // the slide's last step
                int         _timer = -1;  // while it slides
                uint16_t    _masterWidth = 0;
                uint16_t    _detailLeast = 0;
                uint16_t    _shown = 0; // the drawer's width showing (0: closed)
                bool        _split = false;
                bool        _open = false; // the drawer open or opening
                bool        _arranged = false;
};

/**
 * @brief How far along something is: blocks in a sunken field, as Windows
 *        95's (`devplan/filebrowser.md` §4e).
 *
 * @par Thread Safety
 * As `Widget`.
 */
class ProgressBar : public Widget {
        public:
                explicit ProgressBar(Widget *parent);

                /** @brief Sets the maximum (0: nothing shown). */
                void setMaximum(uint64_t maximum);

                /** @brief Sets the value (redrawn only if a block changes). */
                void setValue(uint64_t value);

                /** @brief Returns the value. */
                uint64_t value() const { return _value; }

                GuiSize sizeHint() const override;
                void    paint(Painter &painter) override;

        private:
                uint16_t inner() const; // the blocks' room

                uint64_t _maximum = 100;
                uint64_t _value = 0;
};

BMDS_NAMESPACE_END
