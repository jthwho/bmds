/**
 * @file      power.h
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
 * @brief The board's power (devplan/power.md): its battery read every few seconds through its
 *        gauge (`BoardPower`), where the power comes from, whether it charges, the charge
 *        estimated; the charger's settings (`power/charge`, `power/charge-current`) applied.
 *
 * A task (`power`) reads the gauge every `ReadMs`, or at once when asked (`refresh()`), and keeps
 * the state; a board without a gauge has none and says so (`hasBattery()`).
 *
 * @par Thread Safety
 * Thread-safe in tasks.
 */
namespace Power {

        /** @brief How often the gauge is read. */
        constexpr unsigned int ReadMs = 5000;

        /** @brief Where the power comes from. */
        enum class Source : uint8_t {
                Unknown,  ///< Not read yet (or no gauge).
                Battery,  ///< The battery supplies the board.
                External, ///< External power (USB-C): the battery charges or rests.
        };

        /** @brief The state at the last reading. */
        struct State {
                        bool     battery = false; ///< The board has a battery and it reads.
                        Source   source = Source::Unknown;
                        bool     charging = false;      ///< Current flows into the battery.
                        uint8_t  percent = 0;           ///< The charge estimated, smoothed (0-100).
                        int32_t  millivolts = 0;        ///< The pack's voltage.
                        int32_t  milliamps = 0;         ///< Out of the battery positive, into it negative.
                        bool     chargeEnabled = false; ///< `power/charge` as applied.
                        uint16_t chargeMa = 0;          ///< The charger's current as set.
                        int8_t   chargeStatus = -1;     ///< The charger's status line (-1: none).
                        uint32_t readings = 0;          ///< Readings since boot.
                        uint32_t changes = 0;           ///< Changes told since boot (source, charging, percent).
        };

        /** @brief Boot stage: the gauge set up, the settings declared, the task started (where there is one). */
        Error init();

        /** @brief Returns true if the board has a battery gauge. */
        bool hasBattery();

        /** @brief Returns the state at the last reading. */
        State state();

        /** @brief Has the gauge read now (the task's next pass), not waited for. */
        void refresh();

        /** @brief Returns a source in words ("on battery", "on external power"). */
        const char *sourceName(Source source);

        /**
         * @brief Returns the charge, in percent, of a pack of @p cells resting at @p millivolts
         *        (a Li-ion cell's curve, 3.0 V empty to 4.2 V full). Pure: host-tested.
         */
        uint8_t percentAt(uint32_t millivolts, uint8_t cells);

} // namespace Power

BMDS_NAMESPACE_END
