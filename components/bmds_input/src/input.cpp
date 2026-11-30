/**
 * @file      input.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * Where keyboards' and mice's events go (devplan/input.md §4).
 */

#include <atomic>
#include <bmds/input.h>
#include <bmds/mutex.h>
#include <bmds/staticobject.h>
#include <bmds/stats.h>

BMDS_NAMESPACE_BEGIN

namespace {

        // Held while an event is delivered, so setSink() waits for it.
        constinit StaticObject<Mutex> lock;
        constinit Input::Sink         current;

        // The counters (devplan/sysmon.md §6): names are an interface once shipped.
        constinit std::atomic<uint32_t> keys{0};
        constinit std::atomic<uint32_t> pointers{0};
        constinit std::atomic<uint32_t> dropped{0};
        constinit std::atomic<uint32_t> pads{0};

        constexpr Stat::Desc InputStats[] = {
                {"keys", Stat::Unit::Count, Stat::Kind::Total, 0, {}, "", "Key events from keyboards"},
                {"pointer_events",
                 Stat::Unit::Count,
                 Stat::Kind::Total,
                 Stat::KeepHistory,
                 {},
                 "",
                 "Pointer events from mice"},
                {"dropped",
                 Stat::Unit::Count,
                 Stat::Kind::Total,
                 0,
                 {},
                 "",
                 "Events with nowhere to go (no window manager running)"},
                {"pad_events", Stat::Unit::Count, Stat::Kind::Total, 0, {}, "", "Gamepad events (standard pad)"},
        };

        void readInput(void *, Span<int64_t> v) {
                v[0] = keys.load(std::memory_order_relaxed);
                v[1] = pointers.load(std::memory_order_relaxed);
                v[2] = dropped.load(std::memory_order_relaxed);
                v[3] = pads.load(std::memory_order_relaxed);
                return;
        }

        constinit StaticObject<Stats::Group> counters;

        constinit std::atomic<Input::AttachKey> attachKeyHandler{nullptr};

        // The locks, every keyboard's (setLocks()), and who is told of them.
        struct LocksListener {
                        std::atomic<Input::LocksChanged> fn{nullptr};
                        void                            *arg = nullptr;
        };
        constinit std::atomic<uint8_t> systemLocks{0};
        constinit LocksListener        locksListeners[Input::MaxLocksListeners];
        constinit std::atomic<size_t>  locksListenerCount{0};

        // The keyboards attached (keyboardAttached()), and who is told of them.
        struct KeyboardsListener {
                        std::atomic<Input::KeyboardsChanged> fn{nullptr};
                        void                                *arg = nullptr;
        };
        constinit std::atomic<size_t> keyboardCount{0};
        constinit KeyboardsListener   keyboardsListeners[Input::MaxKeyboardsListeners];
        constinit std::atomic<size_t> keyboardsListenerCount{0};

        // The mice and touch screens attached, and who is told of any device (devplan/tablet-shell.md §4.1).
        struct DevicesListener {
                        std::atomic<Input::DevicesChanged> fn{nullptr};
                        void                              *arg = nullptr;
        };
        constinit std::atomic<size_t> mouseCount{0};
        constinit std::atomic<size_t> touchScreenCount{0};
        constinit DevicesListener     devicesListeners[Input::MaxDevicesListeners];
        constinit std::atomic<size_t> devicesListenerCount{0};

        // @p count up or down by one (never below 0); the count after.
        size_t step(std::atomic<size_t> &count, bool up) {
                if (up) return count.fetch_add(1, std::memory_order_acq_rel) + 1;
                size_t was = count.load(std::memory_order_acquire);
                while (was > 0 && !count.compare_exchange_weak(was, was - 1, std::memory_order_acq_rel)) {}
                return was > 0 ? was - 1 : 0;
        }

        void devicesChanged() {
                const size_t n = devicesListenerCount.load(std::memory_order_acquire);
                for (size_t i = 0; i < n && i < Input::MaxDevicesListeners; ++i) {
                        const Input::DevicesChanged fn = devicesListeners[i].fn.load(std::memory_order_acquire);
                        if (fn != nullptr) fn(devicesListeners[i].arg);
                }
                return;
        }

} // namespace

Error Input::init() {
        if (!lock.isCreated()) lock.create();
        if (!counters.isCreated()) {
                counters.create(InputStats, sizeof(InputStats) / sizeof(InputStats[0]), readInput, nullptr);
                counters->setName("input");
                (void)Stats::add(*counters);
        }
        return Error::Ok;
}

void Input::setSink(const Sink *sink) {
        Mutex::Locker locker(*lock, WaitForever);
        current = sink != nullptr ? *sink : Sink();
        return;
}

void Input::key(const KeyEvent &event) {
        keys.fetch_add(1, std::memory_order_relaxed);
        Mutex::Locker locker(*lock, WaitForever);
        if (current.key != nullptr)
                current.key(current.arg, event);
        else
                dropped.fetch_add(1, std::memory_order_relaxed);
        return;
}

void Input::pointer(const PointerEvent &event) {
        pointers.fetch_add(1, std::memory_order_relaxed);
        Mutex::Locker locker(*lock, WaitForever);
        if (current.pointer != nullptr)
                current.pointer(current.arg, event);
        else
                dropped.fetch_add(1, std::memory_order_relaxed);
        return;
}

void Input::pad(const PadEvent &event) {
        pads.fetch_add(1, std::memory_order_relaxed);
        Mutex::Locker locker(*lock, WaitForever);
        if (current.pad != nullptr)
                current.pad(current.arg, event);
        else
                dropped.fetch_add(1, std::memory_order_relaxed);
        return;
}

void Input::setAttachKeyHandler(AttachKey handler) {
        attachKeyHandler.store(handler, std::memory_order_release);
        return;
}

void Input::attachKey(uint8_t usage) {
        const AttachKey handler = attachKeyHandler.load(std::memory_order_acquire);
        if (handler != nullptr) handler(usage);
        return;
}

uint8_t Input::locks() {
        return systemLocks.load(std::memory_order_acquire);
}

Error Input::addLocksListener(LocksChanged listener, void *arg) {
        const size_t i = locksListenerCount.fetch_add(1, std::memory_order_acq_rel);
        if (i >= MaxLocksListeners) {
                locksListenerCount.fetch_sub(1, std::memory_order_acq_rel);
                return Error::Full;
        }
        locksListeners[i].arg = arg;
        locksListeners[i].fn.store(listener, std::memory_order_release); // read only once it is set
        return Error::Ok;
}

void Input::setLocks(uint8_t locks) {
        systemLocks.store(locks, std::memory_order_release);
        const size_t n = locksListenerCount.load(std::memory_order_acquire);
        for (size_t i = 0; i < n && i < MaxLocksListeners; ++i) {
                const LocksChanged fn = locksListeners[i].fn.load(std::memory_order_acquire);
                if (fn != nullptr) fn(locksListeners[i].arg, locks);
        }
        return;
}

size_t Input::keyboards() {
        return keyboardCount.load(std::memory_order_acquire);
}

Error Input::addKeyboardsListener(KeyboardsChanged listener, void *arg) {
        const size_t i = keyboardsListenerCount.fetch_add(1, std::memory_order_acq_rel);
        if (i >= MaxKeyboardsListeners) {
                keyboardsListenerCount.fetch_sub(1, std::memory_order_acq_rel);
                return Error::Full;
        }
        keyboardsListeners[i].arg = arg;
        keyboardsListeners[i].fn.store(listener, std::memory_order_release); // read only once it is set
        return Error::Ok;
}

void Input::keyboardAttached(bool attached) {
        const size_t count = step(keyboardCount, attached);
        const size_t n = keyboardsListenerCount.load(std::memory_order_acquire);
        for (size_t i = 0; i < n && i < MaxKeyboardsListeners; ++i) {
                const KeyboardsChanged fn = keyboardsListeners[i].fn.load(std::memory_order_acquire);
                if (fn != nullptr) fn(keyboardsListeners[i].arg, count);
        }
        devicesChanged();
        return;
}

size_t Input::mice() {
        return mouseCount.load(std::memory_order_acquire);
}

void Input::mouseAttached(bool attached) {
        (void)step(mouseCount, attached);
        devicesChanged();
        return;
}

size_t Input::touchScreens() {
        return touchScreenCount.load(std::memory_order_acquire);
}

void Input::touchScreenAttached(bool attached) {
        (void)step(touchScreenCount, attached);
        devicesChanged();
        return;
}

Error Input::addDevicesListener(DevicesChanged listener, void *arg) {
        const size_t i = devicesListenerCount.fetch_add(1, std::memory_order_acq_rel);
        if (i >= MaxDevicesListeners) {
                devicesListenerCount.fetch_sub(1, std::memory_order_acq_rel);
                return Error::Full;
        }
        devicesListeners[i].arg = arg;
        devicesListeners[i].fn.store(listener, std::memory_order_release); // read only once it is set
        return Error::Ok;
}

BMDS_NAMESPACE_END
