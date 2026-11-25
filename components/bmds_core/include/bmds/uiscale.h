/**
 * @file      uiscale.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <bmds/config.h>
#include <bmds/error.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief The UI scale (`devplan/uiscale.md`): one factor every size the system draws goes
 *        through, so a dense display (the Tab5's ~294 PPI panel) shows things at a size the eye
 *        can read. Sizes in code are **logical pixels** (the look at 100 %); `px()` turns them
 *        into the display's.
 *
 * The display owns the policy (`display/scale`, `auto` from its density: `Display`) and sets
 * the value here; everything else reads it, and listeners re-lay themselves out when it changes.
 * Percent from `MinPercent` to `MaxPercent` in `StepPercent` steps (fractional ones allowed:
 * the user's decision, uiscale.md §8).
 *
 * @par Thread Safety
 * Any task. `set()` calls the listeners on its own task, one change at a time.
 */
namespace UiScale {

        inline constexpr uint16_t MinPercent = 100;
        inline constexpr uint16_t MaxPercent = 300;
        inline constexpr uint16_t StepPercent = 25;

        /** @brief Listeners `addListener()` takes. */
        inline constexpr size_t MaxListeners = 8;

        /** @brief Told the scale changed (the new percent): re-lay out. Mustn't block for long. */
        using Changed = void (*)(void *arg, uint16_t percent);

        /** @brief Returns the scale in percent (100 until a display sets it). @nonblocking */
        uint16_t percent();

        /**
         * @brief Sets the scale (clamped to the range and rounded to a step), telling the listeners
         *        if it changed.
         */
        void set(uint16_t percent);

        /**
         * @brief Adds a listener.
         * @return `Ok`, or `Full`.
         */
        Error addListener(Changed listener, void *arg);

        /** @brief Logical pixels @p n at @p percent, in device pixels (rounded; at least 1 for n > 0). */
        constexpr int px(int n, uint16_t percent) {
                if (n == 0) return 0;
                const int v = (n * int(percent) + (n > 0 ? 50 : -50)) / 100;
                return n > 0 && v < 1 ? 1 : v;
        }

        /** @brief As `px()`, a multiple of 4 (a width or x on the 4-pixel columns blits need). */
        constexpr int pxColumn(int n, uint16_t percent) {
                const int v = px(n, percent);
                return n > 0 && v < 4 ? 4 : (v + 2) / 4 * 4;
        }

        /** @brief The whole factor a bitmap picture is drawn at: the most not above the scale, ≥ 1. */
        constexpr int whole(uint16_t percent) {
                const int f = percent / 100;
                return f < 1 ? 1 : f;
        }

        /**
         * @brief The whole factor bitmap text is drawn at: the nearest to the scale, ties down
         *        (a terminal font a little big reads better than one too small: 175 % draws 2×).
         */
        constexpr int textWhole(uint16_t percent) {
                const int f = (percent + 49) / 100;
                return f < 1 ? 1 : f;
        }

        /** @brief The sides the system's icons come in (the ROM's pack: tools/mkrom.py's ICON_SIDES). */
        inline constexpr uint16_t IconSides[] = {16, 24, 32, 48};

        /**
         * @brief The icon side for a logical @p n (16, 32) at @p percent: of `IconSides`, the one
         *        nearest `px(n)`, ties to the larger (icons are drawn as they come, never scaled).
         */
        constexpr uint16_t iconSide(uint16_t n, uint16_t percent) {
                const int want = px(n, percent);
                uint16_t  best = IconSides[0];
                for (const uint16_t s : IconSides) {
                        const int d = want > s ? want - s : s - want, b = want > best ? want - best : best - want;
                        if (d <= b) best = s;
                }
                return best;
        }

        /** @brief The step nearest @p percent, in the range. */
        constexpr uint16_t round(uint32_t percent) {
                const uint32_t r = (percent + StepPercent / 2) / StepPercent * StepPercent;
                return uint16_t(r < MinPercent ? MinPercent : (r > MaxPercent ? MaxPercent : r));
        }

        /**
         * @brief The scale `auto` picks for a display of @p ppi pixels an inch: its density against
         *        a reference (160 for a panel held ~35 cm away, 96 for a monitor at ~60), rounded
         *        to a step; 100 when the density isn't known (0).
         */
        constexpr uint16_t automatic(uint32_t ppi, bool handheld) {
                if (ppi == 0) return MinPercent;
                return round(ppi * 100 / (handheld ? 160u : 96u));
        }

        /** @brief As `px()` at the current scale. */
        /**
         * @brief Touch mode (devplan/tablet.md §2, phase 2): sizes made for fingers. Its
         *        listeners are the scale's: they lay out again as for a new scale.
         */
        bool touch();

        /** @brief Turns touch mode on or off (the listeners told if it changed). */
        void setTouch(bool on);

        /** @brief What decides touch mode (`display/touch-mode`). */
        enum class TouchMode : uint8_t {
                Auto, ///< On at a finger's touch, off when a mouse moves (the window manager's).
                On,
                Off,
        };

        /** @brief Sets the policy (On and Off applied at once; Auto left as it is). */
        void setTouchMode(TouchMode mode);

        /** @brief Returns the policy. */
        TouchMode touchMode();

        /** @brief @p n logical pixels, or @p touchN in touch mode (whichever larger), at @p percent. */
        constexpr int pxTouch(int n, int touchN, uint16_t percent, bool touch) {
                return px(touch && touchN > n ? touchN : n, percent);
        }

        inline int px(int n) {
                return px(n, percent());
        }

        /** @brief As `pxColumn()` at the current scale. */
        inline int pxColumn(int n) {
                return pxColumn(n, percent());
        }

        /** @brief As `textWhole()` at the current scale. */
        inline int textWhole() {
                return textWhole(percent());
        }

        /** @brief As `whole()` at the current scale. */
        inline int whole() {
                return whole(percent());
        }

        /**
         * @brief A size in logical pixels that reads as device pixels at the current scale: a
         *        layout's constant written `constexpr UiScale::Px Margin{12};` is used as a
         *        `uint16_t` as before (it converts where it is used), so a scale change is seen at
         *        the next layout.
         */
        struct Px {
                        uint16_t logical = 0;

                        operator uint16_t() const { return uint16_t(px(logical)); }
        };

        /**
         * @brief As `Px`, @p logical times the text's whole factor (`textWhole()`): a picture drawn
         *        from pixels (a bevel's rings, an arrow, a tick, a 16-pixel glyph) and the room around
         *        it, which stay in step with it.
         */
        struct PxText {
                        uint16_t logical = 0;

                        operator uint16_t() const { return uint16_t(logical * textWhole(percent())); }
        };

        /** @brief As `Px`, an icon's side (`iconSide()`): one the icons come in. */
        struct PxIcon {
                        uint16_t logical = 0;

                        operator uint16_t() const { return iconSide(logical, percent()); }
        };

        /** @brief As `Px`, on the 4-pixel columns: a horizontal offset text or a picture is drawn at. */
        /** @brief A size that grows in touch mode: `logical`, or `touchLogical` for fingers. */
        struct PxTouch {
                        uint16_t logical = 0;
                        uint16_t touchLogical = 0;
                        operator uint16_t() const {
                                return uint16_t(pxTouch(logical, touchLogical, percent(), touch()));
                        }
        };

        /** @brief As `PxTouch`, on the 4-pixel columns. */
        struct PxTouchColumn {
                        uint16_t logical = 0;
                        uint16_t touchLogical = 0;
                        operator uint16_t() const {
                                return uint16_t(pxColumn(touch() && touchLogical > logical ? touchLogical : logical));
                        }
        };

        struct PxColumn {
                        uint16_t logical = 0;

                        operator uint16_t() const { return uint16_t(pxColumn(logical)); }
        };

} // namespace UiScale

BMDS_NAMESPACE_END
