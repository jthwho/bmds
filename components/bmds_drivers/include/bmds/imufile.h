/**
 * @file      imufile.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <bmds/bytering.h>
#include <bmds/config.h>
#include <bmds/error.h>
#include <bmds/mutex.h>
#include <bmds/result.h>
#include <bmds/stream.h>
#include <bmds/waitlist.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief `/dev/imuN`: a program's motion stream (`devplan/imu.md` §3): whole records, in SI
 *        units and the panel's frame, from the sensor's FIFO (the `Imu` service drains it).
 *
 * Thread safety: `push()` on the service's task, the rest on the reader's; the ring is under a
 * mutex.
 */
class ImuFile final : public Stream {
        public:
                /** @brief A record, as the ABI's `bmds_imu_sample_t` (checked equal where it crosses). */
                struct Record {
                                int64_t  ns = 0;
                                float    accel[3] = {}; ///< m/s².
                                float    gyro[3] = {};  ///< rad/s.
                                float    celsius = 0;
                                uint32_t flags = 0;
                };

                static constexpr uint32_t Accel = 0x1; ///< The ABI's `BMDS_IMU_ACCEL`.
                static constexpr uint32_t Gyro = 0x2;  ///< `BMDS_IMU_GYRO`.

                /** @brief What a stream asks (the ABI's `bmds_imu_config_t`, its 0s resolved). */
                struct Config {
                                uint32_t rateHz = 100;
                                uint32_t accelRangeG = 4;
                                uint32_t gyroRangeDps = 1000;
                                uint32_t ringRecords = 0;
                                uint32_t wakeRecords = 0;
                                uint32_t flags = Accel | Gyro;
                };

                /** @brief Its state (the ABI's `bmds_imu_status_t`). */
                struct Status {
                                uint32_t rateHz = 0, chipRateHz = 0, accelRangeG = 0, gyroRangeDps = 0;
                                uint32_t queued = 0, dropped = 0, rotationDegrees = 0, flags = 0;
                                uint64_t delivered = 0;
                };

                /** @brief Adds `/dev/imu0` and `/dev/imu` (boot: the `Imu` service's, where there is one). */
                static Error addFiles();

                /**
                 * @brief Rounds @p asked to what the sensor takes (`Invalid`: a flag it doesn't know).
                 */
                static Result<Config> resolve(const Config &asked);

                /**
                 * @brief Configures it: the ring made again, the counts from zero, the sensor told.
                 * @blocking
                 */
                Error configure(const Config &config);

                Config config();

                Status status();

                /**
                 * @brief The service's: @p n records the sensor made at @p chipRateHz, of which it
                 *        takes every Nth for its own rate (the rest skipped).
                 * @hotpath
                 */
                void push(const Record *records, size_t n, uint32_t chipRateHz);

                Result<size_t> read(WritableByteSpan buf, unsigned int timeoutMs) override;
                Result<size_t> write(ByteSpan data, unsigned int timeoutMs) override;
                using Stream::write;
                uint8_t   readiness() override;
                WaitList *readinessWaiters() override { return &_waiters; }
                ImuFile  *imuFile() override { return this; }
                void      handleClosed(uint8_t mode) override;

        private:
                ImuFile() = default;
                ~ImuFile();

                Error openRingLocked();

                Mutex                 _lock;
                Config                _config;
                uint8_t              *_storage = nullptr;
                ByteRing             *_ring = nullptr;
                uint32_t              _skip = 0; // samples to skip before the next taken
                std::atomic<uint32_t> _dropped{0};
                std::atomic<uint64_t> _delivered{0};
                WaitListOf<4>         _waiters;
};

BMDS_NAMESPACE_END
