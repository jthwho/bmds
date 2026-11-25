/**
 * @file      displaylink.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstdint>
#include <bmds/config.h>
#include <bmds/error.h>
#include <bmds/videomodes.h>

BMDS_NAMESPACE_BEGIN

class I2cBus;
class Scanout;

/**
 * @brief What a display's MIPI-DSI link drives (devplan/tab5.md §3.4): an
 *        HDMI bridge chip (the LT8912B) or a panel. The board says which
 *        (`BoardDisplay::link`); `Display` runs the scan and asks this the rest.
 *
 * The order a picture starts in: `prepare()` (the DSI video not yet
 * running), the link up (`linkUp()`: a panel's commands), the video started,
 * `started()`. The scanout's rebuilds repeat the last three (`linkUp()` told
 * so), then `prepare()` and `started()` again. `setOutput()` turns what the
 * viewer sees on or off with the scan running (a bridge's HDMI output, a
 * panel's backlight); `stopped()` follows the scan's end.
 *
 * @par Thread Safety
 * Not thread-safe; owned by its `Display`, which serializes calls.
 */
class DisplayLink {
        public:
                /** @brief Kinds of link. */
                enum class Kind : uint8_t {
                        HdmiBridge, ///< A DSI to HDMI bridge: modes, a monitor and its EDID.
                        Panel,      ///< A DSI panel: its own timing, a backlight.
                };

                DisplayLink() = default;
                DisplayLink(const DisplayLink &) = delete;
                DisplayLink &operator=(const DisplayLink &) = delete;

                /** @brief Returns the chip's name, e.g. `"LT8912B"`. */
                virtual const char *name() const = 0;

                /** @brief Returns the kind of link. */
                virtual Kind kind() const = 0;

                /**
                 * @brief Finds the chip (tried again by `Display::display()` until it answers).
                 * @return `Ok`, or the bus's error.
                 * @blocking
                 */
                virtual Error attach() = 0;

                /**
                 * @brief Sets the chip up for @p timing over @p lanes DSI data lanes, before the
                 *        DSI video starts.
                 * @return `Ok`, or the chip's or bus's error.
                 * @blocking
                 */
                virtual Error prepare(const VideoTiming &timing, uint8_t lanes) = 0;

                /**
                 * @brief The DSI video is running: the chip locks onto it.
                 * @blocking
                 */
                virtual Error started() = 0;

                /**
                 * @brief Turns the picture the viewer sees on or off, the scan running.
                 * @blocking
                 */
                virtual Error setOutput(bool on) = 0;

                /**
                 * @brief Dims the picture (idle, devplan/power.md §2), or brings it back, where the
                 *        link can (a panel's backlight).
                 * @return `Ok`, or `NotSupported` (a monitor: it can only go off).
                 * @nonblocking
                 */
                virtual Error setDimmed(bool dimmed) {
                        (void)dimmed;
                        return Error::NotSupported;
                }

                /** @brief Returns the bus a monitor's EDID is read on, or null (none). */
                virtual I2cBus *ddcBus() { return nullptr; }

                /**
                 * @brief The DSI link is up and the video not started: a panel's commands
                 *        (`Scanout::dcsWrite()`), at a start and after every rebuild (@p rebuilt).
                 * @return `Ok`, or the commands' error (the start fails).
                 * @blocking
                 */
                virtual Error linkUp(Scanout &scanout, bool rebuilt) {
                        (void)scanout;
                        (void)rebuilt;
                        return Error::Ok;
                }

                /** @brief The scan has stopped (the link is down). */
                virtual void stopped() { return; }

                /** @brief Returns the only timing the link takes (a panel's), or null (any mode). */
                virtual const VideoTiming *fixedTiming() const { return nullptr; }

        protected:
                ~DisplayLink() = default;
};

BMDS_NAMESPACE_END
