/**
 * @file      imu.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstdint>
#include <bmds/config.h>
#include <bmds/error.h>
#include <bmds/imumath.h>
#include <bmds/result.h>

BMDS_NAMESPACE_BEGIN

class ImuFile;

/**
 * @brief The board's inertial sensor (`devplan/imu.md`), where it has one (the Tab5's BMI270):
 *        acceleration and rotation in the display's frame, which edge is up, and waking the board
 *        from off when it is moved. Off unless someone acquires it.
 *
 * Thread safety: every call is serialized.
 */
namespace Imu {

        /** @brief What switched the board on, as the sensor's latched status said at boot. */
        enum class Wake : uint8_t {
                None,   ///< Not the sensor.
                Motion, ///< Its any-motion interrupt.
        };

        /** @brief Boot stage: the chip found, its wake status read, its interrupt line quieted. */
        Error init();

        /** @brief Returns true if the board has one and it answered at boot. */
        bool exists();

        /** @brief Returns what switched the board on this boot. */
        Wake bootWake();

        /**
         * @brief A user starts: the first loads its configuration if the chip lost it (8 KB, about
         *        0.3 s) and turns the accelerometer and gyroscope on (@p gyro false: the
         *        accelerometer alone at 25 Hz, unless another wants more: auto-rotate's).
         * @return `Ok`, `NotSupported` (none), or the chip's error.
         * @blocking
         */
        Error acquire(bool gyro = true);

        /** @brief A user is done (@p gyro as it acquired): the last turns them off. @blocking */
        void release(bool gyro = true);

        /** @brief A reading. */
        struct Sample {
                        ImuMath::Vector accel;       ///< g, the display's frame.
                        ImuMath::Vector gyro;        ///< Degrees a second, the display's frame.
                        float           celsius = 0; ///< The chip's temperature.
        };

        /** @brief Reads it (acquired). @blocking */
        Result<Sample> read();

        /**
         * @brief Before a power-off: the accelerometer alone, in low power, its any-motion feature
         *        latched on the wake line, so moving the board switches it on.
         * @return `Ok`, `NotSupported` (none, or it can't switch the board on), or the chip's error.
         * @blocking
         */
        Error wakeOnMotion();

        /**
         * @brief Any-motion armed as `wakeOnMotion()` arms it, its pin driven (@p pin) or not (a
         *        test while the board runs: `takeMotion()` reads it). Releases the sensor's users.
         * @blocking
         */
        Error armMotion(bool pin, uint16_t threshold, uint16_t samples, uint8_t accConf);

        /** @brief Returns true if any-motion fired since the last look (the look clears it). @blocking */
        Result<bool> takeMotion();

        /** @brief Any-motion unmapped, its pin off, the sensor off. @blocking */
        void disarmMotion();

        /**
         * @brief A program's stream fed from the FIFO from here, the chip set for it with the rest
         *        (the fastest rate, the widest ranges: `ImuFile::config()`).
         * @return `Ok`, `NotSupported`, `Busy` (four already), or the chip's error.
         * @blocking
         */
        Error addStream(ImuFile &file);

        /** @brief No longer fed (the chip set again for the rest; off with none). @blocking */
        void removeStream(ImuFile &file);

        /** @brief What the chip runs now (0 Hz: off). */
        struct Running {
                        uint32_t rateHz = 0, accelRangeG = 0, gyroRangeDps = 0;
        };

        Running running();

} // namespace Imu

BMDS_NAMESPACE_END
