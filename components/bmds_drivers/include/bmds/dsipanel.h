/**
 * @file      dsipanel.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <bmds/board.h>
#include <bmds/config.h>
#include <bmds/displaylink.h>
#include <bmds/edid.h>
#include <bmds/error.h>

BMDS_NAMESPACE_BEGIN

class I2cBus;

/**
 * @brief A MIPI-DSI panel model: its timing and the commands that set it up
 *        (the vendors' sequences, devplan/tab5.md §3.4).
 *
 * `init` is a byte stream of commands, each `count, command, count
 * parameters`, sent as DCS writes in low power before the video starts;
 * `count` = `Pause` is instead a pause of the next byte × 10 ms.
 */
struct DsiPanelModel {
                /** @brief `count` meaning a pause (no command has 255 parameters). */
                static constexpr uint8_t Pause = 0xff;

                const char    *name = "";      ///< The controller's name, `"ST7121"`.
                VideoTiming    timing;         ///< Its only timing (portrait as the glass is).
                const uint8_t *init = nullptr; ///< The command stream.
                size_t         initBytes = 0;  ///< Its length.
                uint8_t        gapMs = 0;      ///< A pause after every command (the vendor's).
                bool           tested = false; ///< Seen working on a board.
                uint16_t       widthMm = 0;    ///< Its active area's width, as `timing` stands (0: unknown).
                uint16_t       heightMm = 0;   ///< And height: with the pixels, the density (`devplan/uiscale.md`).

                /** @brief Returns the model of @p panel. */
                static const DsiPanelModel &of(BoardPanel panel);
};

/**
 * @brief The board's DSI panel as a `DisplayLink` (`BoardDisplayLink::Panel`):
 *        which of the board's panels is fitted (`BoardDisplay::panels`, probed
 *        on its bus at `attach()`), its commands with the link up, and its
 *        backlight: PWM on the board's channel (`display/brightness`), or on
 *        and off.
 *
 * Its commands go once a start (the panel's software reset first, so a
 * restart finds it as at power-on); a rebuilt link finds the panel as it
 * was. The backlight lights when the video runs and the output is on.
 *
 * @par Thread Safety
 * Not thread-safe; owned by its `Display`, which serializes calls. The
 * brightness setting's watcher only changes the PWM's duty.
 */
class DsiPanel final : public DisplayLink {
        public:
                /** @brief A panel whose probes run on @p bus. */
                explicit DsiPanel(I2cBus &bus) : _bus(bus) {}

                const char *name() const override { return _model != nullptr ? _model->name : "DSI panel"; }
                Kind        kind() const override { return Kind::Panel; }

                /**
                 * @brief Tells which of the board's panels is fitted (the first whose probe matches).
                 * @return `Ok`, `NotFound` (none matched), or the bus's error.
                 * @blocking
                 */
                Error attach() override;

                /** @brief Nothing to do before the link: the panel is set up with it (`linkUp()`). */
                Error prepare(const VideoTiming &timing, uint8_t lanes) override;

                /** @brief Sends the panel's commands, unless @p rebuilt. @blocking */
                Error linkUp(Scanout &scanout, bool rebuilt) override;

                /** @brief The backlight lit (if the output is on). @blocking */
                Error started() override;

                /** @brief The backlight on (at `display/brightness`) or off. @blocking */
                Error setOutput(bool on) override;

                /** @brief The backlight off; the next start sets the panel up again. */
                void stopped() override;

                /** @brief The panel's timing (after `attach()`). */
                const VideoTiming *fixedTiming() const override {
                        return _model != nullptr ? &_model->timing : nullptr;
                }

                /** @brief Returns the panel's model, or null before `attach()` found it. */
                const DsiPanelModel *model() const { return _model; }

                /** @brief Returns the backlight's brightness in percent (`display/brightness`). */
                static uint8_t brightness();

                /** @brief Applies `display/brightness` (its watcher's). */
                void applyBrightness();

                /** @brief The backlight at a fifth of its brightness (never under the board's least), or back. */
                Error setDimmed(bool dimmed) override;

                /**
                 * @brief Runs the backlight's PWM at @p hz (0: the board's) and, if @p permille
                 *        isn't 0, that share of each period instead of `display/brightness`'s
                 *        (a test aid: `display backlight`). Kept until the next call.
                 * @blocking
                 */
                Error testBacklight(uint32_t hz, uint16_t permille);

                /** @brief Returns the backlight's PWM frequency (0: none, on or off only). */
                uint32_t backlightHz() const;

                /** @brief Returns the backlight's share of each period now, in per mille. */
                uint16_t backlightPermille() const;

        private:
                Error probe(const BoardPanelProbe &probe, bool &matched);
                Error light(bool on);

                I2cBus              &_bus;
                const DsiPanelModel *_model = nullptr;
                bool                 _set = false;      // its commands sent since the scan started
                bool                 _lit = false;      // the backlight on
                bool                 _pwm = false;      // the backlight's PWM channel held
                uint32_t             _hz = 0;           // testBacklight()'s frequency (0: the board's)
                uint16_t             _testPermille = 0; // and its share (0: display/brightness's)
                bool                 _wantOn = true;    // the output on (setOutput())
                bool                 _dimmed = false;   // setDimmed()
};

BMDS_NAMESPACE_END
