/**
 * @file      shadewindow.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstdint>
#include <bmds/config.h>
#include <bmds/error.h>
#include <bmds/guiwindow.h>
#include <bmds/slider.h>
#include <bmds/widget.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief Tablet mode's status bar title (devplan/tablet-shell.md §4.4): the focused window's
 *        title, and where the shade is pulled from: a tap, or a drag down, asks for it.
 *
 * @par Thread Safety
 * The application's lock.
 */
class ShadeHandle final : public Label {
        public:
                /** @brief Told the shade was asked for. */
                using Pulled = void (*)(void *arg);

                /** @brief A drag down this far asks for the shade (here, or anywhere on the bar by a finger). */
                static constexpr UiScale::Px PullDistance{12};

                ShadeHandle(Widget *parent, Pulled fn, void *arg)
                    : Label(parent, StringView()), _pulled(fn), _arg(arg) {
                        setTouchTarget(true);
                }

                void mousePressed(const WindowManager::MouseEvent &event) override;
                void mouseMoved(const WindowManager::MouseEvent &event) override;
                void mouseReleased(const WindowManager::MouseEvent &event) override;

        private:
                Pulled _pulled;
                void  *_arg;
                int    _pressY = 0;
                bool   _down = false; // pressed, the shade not asked yet
};

/**
 * @brief Tablet mode's pull-down shade (devplan/tablet-shell.md §4.4): the date and the time,
 *        the battery; tiles for Wi-Fi, auto-rotate, Do Not Disturb and the tablet layout, and a
 *        screenshot; brightness and volume; the notifications, Settings and Shut Down. Over the
 *        applications, under the status bar, the rest of the work area darkened; a tap there,
 *        Esc, or the bar again closes it. The tiles and sliders change the settings the tray's
 *        items and Settings change (no state of its own).
 *
 * @par Thread Safety
 * The application's lock.
 */
class ShadeWindow final : public GuiWindow {
        public:
                /** @brief What it asks the panel to do, each told with the shade closed. */
                struct Actions {
                                void (*openSettings)(void *arg) = nullptr;
                                void (*shutDown)(void *arg) = nullptr;
                                void (*screenshot)(void *arg) = nullptr;
                                void (*notifications)(void *arg) = nullptr;
                                void *arg = nullptr;
                };

                ShadeWindow(GuiApplication &app, const Actions &actions);
                ~ShadeWindow() override;

                static constexpr uint32_t SlideMs = 200; ///< Its whole height, slid in or out.

                /**
                 * @brief Shows it over @p area (the work area: under the bar), its contents read
                 *        again, sliding down from the bar.
                 */
                Error open(const Rect &area);

                /**
                 * @brief A finger pulling it down (devplan/tablet-shell.md §4.4): shown over @p area
                 *        (as `open()`) at the first, its contents' bottom @p reach pixels below the
                 *        area's top, as far as they go.
                 */
                Error follow(const Rect &area, int reach);

                /** @brief The finger let go: it slides on open past a third of the way, else back and closes. */
                void release();

                /** @brief Closes it, at once. */
                void dismiss();

                bool  keyPressed(const KeyEvent &event) override;
                void  mousePressed(const WindowManager::MouseEvent &event) override;
                bool  ownsTouchAt(int x, int y) const override;
                void  paint(Painter &painter) override;
                Point childOffset(const Widget &child) const override;
                bool  childClip(const Widget &child, Rect &clip) const override;

        protected:
                void resized() override;

        private:
                enum Tile : uint8_t {
                        Wifi,
                        Rotate,
                        Quiet,
                        Tablet,
                        Screenshot,
                        TileCount
                };

                static void tileClicked(void *arg, Button &button);
                static void buttonClicked(void *arg, Button &button);
                static void sliderChanged(void *arg, Slider &slider, int32_t value);
                static void sliderReleased(void *arg, Slider &slider, int32_t value);
                static void tick(void *arg);      // the clock and the battery, while it shows
                static void slideTick(void *arg); // a step of the slide, by the time since the last
                void        refresh();            // everything from the settings and the system
                void        act(void (*fn)(void *arg));
                uint16_t    contentHeight() const;
                Error       showAt(const Rect &area); // shown (if not), its contents above the area
                void        setShown(uint16_t shown); // its contents' height showing, the pixels moved
                void        slideTo(bool open);

                Actions    _actions;
                BoxLayout *_column = nullptr;
                Label     *_when = nullptr;
                Label     *_battery = nullptr;
                Button    *_tiles[TileCount] = {};
                Slider    *_brightness = nullptr;
                Slider    *_volume = nullptr;
                Button    *_notifications = nullptr;
                Button    *_settings = nullptr;
                Button    *_shutDown = nullptr;
                int        _timer = -1;
                int        _slideTimer = -1;
                uint64_t   _slideUs = 0;
                uint16_t   _shown = 0;       // the contents' height showing (the rest: the darkened work area)
                uint16_t   _contentH = 0;    // contentHeight(), as last laid out
                bool       _opening = false; // the slide's way
};

BMDS_NAMESPACE_END
