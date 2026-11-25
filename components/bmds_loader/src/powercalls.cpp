/**
 * @file      powercalls.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * The board's power for programs (devplan/power.md §2): power_info, power_watch.
 */

#include <bmds/errno.h>
#include <bmds/power.h>
#include <bmds/process.h>
#include <bmds/sys.h>
#include "running.h"
#include "structcopy.h"

using bmds::Error;
using bmds::KernelCall;
namespace Power = bmds::Power;

extern "C" {

int32_t bmds_k_power_info(bmds_power_info_t *info) {
        KernelCall        call;
        bmds_power_info_t out;
        if (const int32_t r = bmds::detail::copyIn(info, out); r < 0) return r;
        const Power::State s = Power::state();
        out = bmds_power_info_t{};
        static_assert(BMDS_POWER_SOURCE_UNKNOWN == uint8_t(Power::Source::Unknown) &&
                              BMDS_POWER_SOURCE_BATTERY == uint8_t(Power::Source::Battery) &&
                              BMDS_POWER_SOURCE_EXTERNAL == uint8_t(Power::Source::External),
                      "the ABI's power sources");
        out.flags = (s.battery ? BMDS_POWER_BATTERY : 0) | (s.charging ? BMDS_POWER_CHARGING : 0) |
                    (s.chargeEnabled ? BMDS_POWER_CHARGE_ENABLED : 0);
        out.source = static_cast<uint8_t>(s.source);
        out.percent = s.percent;
        out.millivolts = s.millivolts;
        out.milliamps = s.milliamps;
        out.charge_ma = s.chargeMa;
        out.changes = s.changes;
        return bmds::detail::copyOut(out, info);
}

int32_t bmds_k_power_watch(uint32_t flags) {
        KernelCall call;
        if ((flags & ~BMDS_O_CLOEXEC) != 0) return -BMDS_EINVAL;
        auto [handle, err] = Power::openWatch();
        if (err == Error::InvalidState) return -BMDS_ENODEV;
        if (err.isError()) return -BMDS_ENOMEM;
        return call->addHandle(std::move(handle), flags);
}

} // extern "C"
