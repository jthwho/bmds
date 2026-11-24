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

/**
 * @brief What a display's MIPI-DSI link drives (devplan/tab5.md §3.4): an
 *        HDMI bridge chip (the LT8912B) or a panel. The board says which
 *        (`BoardDisplay::link`); `Display` runs the scan and asks this the rest.
 *
 * The order a picture starts in: `prepare()` (the DSI video not yet
 * running), the scan started, `started()`. The scanout's rebuild of a stuck
 * link repeats the three. `setOutput()` turns what the viewer sees on or off
 * with the scan running (a bridge's HDMI output, a panel's backlight).
 *
 * @par Thread Safety
 * Not thread-safe; owned by its `Display`, which serializes calls.
 */
class DisplayLink {
        public:
                /** @brief Kinds of link. */
                enum class Kind : uint8_t {
                        HdmiBridge, ///< A DSI to HDMI bridge: modes, a monitor and its EDID.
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

                /** @brief Returns the bus a monitor's EDID is read on, or null (none). */
                virtual I2cBus *ddcBus() { return nullptr; }

        protected:
                ~DisplayLink() = default;
};

BMDS_NAMESPACE_END
