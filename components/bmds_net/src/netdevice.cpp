/**
 * @file      netdevice.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * The network devices' registry (devplan/tab5.md §3.7).
 */

#include <atomic>
#include <cstring>
#include <bmds/netdevice.h>

BMDS_NAMESPACE_BEGIN

namespace {

        // Filled by the drivers' boot stages, read after: a device is set before the count shows it.
        constinit NetDevice          *devices[NetDevice::MaxDevices] = {};
        constinit std::atomic<size_t> deviceCount{0};

} // namespace

Error NetDevice::add(NetDevice &device) {
        const size_t n = deviceCount.load(std::memory_order_acquire);
        if (n >= MaxDevices) return Error::Full;
        devices[n] = &device;
        deviceCount.store(n + 1, std::memory_order_release);
        return Error::Ok;
}

Result<NetDevice *> NetDevice::device(size_t index) {
        if (index >= deviceCount.load(std::memory_order_acquire)) return makeError<NetDevice *>(Error::NotExist);
        return makeResult(devices[index]);
}

size_t NetDevice::count() {
        return deviceCount.load(std::memory_order_acquire);
}

NetDevice *NetDevice::find(StringView name) {
        const size_t n = deviceCount.load(std::memory_order_acquire);
        for (size_t i = 0; i < n; ++i)
                if (StringView(devices[i]->name()) == name) return devices[i];
        return nullptr;
}

const char *NetDevice::securityName(Security security) {
        static constexpr const char *Names[] = {"open",      "WEP",  "WPA",        "WPA2",
                                                "WPA2/WPA3", "WPA3", "enterprise", "other"};
        const size_t                 i = size_t(security);
        return i < sizeof(Names) / sizeof(Names[0]) ? Names[i] : "other";
}

BMDS_NAMESPACE_END
