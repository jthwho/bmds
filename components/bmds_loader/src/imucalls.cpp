/**
 * @file      imucalls.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * The motion sensor's stream for programs (devplan/imu.md §3): imu_config, imu_status.
 */

#include <cstddef>
#include <bmds/errno.h>
#include <bmds/imufile.h>
#include <bmds/process.h>
#include <bmds/sys.h>
#include "running.h"
#include "structcopy.h"

using bmds::ImuFile;
using bmds::KernelCall;
using bmds::Process;

namespace {

        static_assert(sizeof(ImuFile::Record) == sizeof(bmds_imu_sample_t) &&
                              offsetof(ImuFile::Record, ns) == offsetof(bmds_imu_sample_t, ns) &&
                              offsetof(ImuFile::Record, accel) == offsetof(bmds_imu_sample_t, accel) &&
                              offsetof(ImuFile::Record, gyro) == offsetof(bmds_imu_sample_t, gyro) &&
                              offsetof(ImuFile::Record, celsius) == offsetof(bmds_imu_sample_t, celsius) &&
                              offsetof(ImuFile::Record, flags) == offsetof(bmds_imu_sample_t, flags),
                      "bmds_imu_sample_t is ImuFile::Record");
        static_assert(BMDS_IMU_ACCEL == ImuFile::Accel && BMDS_IMU_GYRO == ImuFile::Gyro, "the ABI's imu flags");

        int32_t imuFileOf(const bmds::FileHandle::Ptr &handle, ImuFile *&file) {
                if (!handle) return -BMDS_EBADF;
                file = handle->stream().imuFile();
                return file != nullptr ? 0 : -BMDS_ENOTTY;
        }

} // namespace

extern "C" {

int32_t bmds_k_imu_config(int32_t fd, const bmds_imu_config_t *set, bmds_imu_config_t *got) {
        KernelCall            call;
        bmds::FileHandle::Ptr handle = call->handle(fd);
        ImuFile              *file = nullptr;
        int32_t               r = imuFileOf(handle, file);
        if (r < 0) return r;
        if (set != nullptr) {
                bmds_imu_config_t c;
                r = bmds::detail::copyIn(set, c);
                if (r < 0) return r;
                ImuFile::Config k;
                k.rateHz = c.rate;
                k.accelRangeG = c.accel_range;
                k.gyroRangeDps = c.gyro_range;
                k.ringRecords = c.ring_records;
                k.wakeRecords = c.wake_records;
                k.flags = c.flags;
                r = Process::errnoFor(file->configure(k));
                if (r < 0) return r;
        }
        if (got == nullptr) return 0;
        const ImuFile::Config k = file->config();
        bmds_imu_config_t     c = {};
        c.rate = k.rateHz;
        c.accel_range = k.accelRangeG;
        c.gyro_range = k.gyroRangeDps;
        c.ring_records = k.ringRecords;
        c.wake_records = k.wakeRecords;
        c.flags = k.flags;
        return bmds::detail::copyOut(c, got);
}

int32_t bmds_k_imu_status(int32_t fd, bmds_imu_status_t *status) {
        KernelCall                  call;
        const bmds::FileHandle::Ptr handle = call->handle(fd);
        ImuFile                    *file = nullptr;
        const int32_t               r = imuFileOf(handle, file);
        if (r < 0) return r;
        if (status == nullptr) return -BMDS_EFAULT;
        const ImuFile::Status k = file->status();
        bmds_imu_status_t     s = {};
        s.chip = BMDS_IMU_CHIP_BMI270;
        s.rate = k.rateHz;
        s.chip_rate = k.chipRateHz;
        s.accel_range = k.accelRangeG;
        s.gyro_range = k.gyroRangeDps;
        s.queued = k.queued;
        s.dropped = k.dropped;
        s.delivered = k.delivered;
        s.rotation = k.rotationDegrees;
        s.flags = k.flags;
        return bmds::detail::copyOut(s, status);
}

} // extern "C"
