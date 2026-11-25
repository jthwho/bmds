/**
 * @file      uiscale.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#include <atomic>
#include <bmds/uiscale.h>

BMDS_NAMESPACE_BEGIN

namespace {

        struct Listener {
                        std::atomic<UiScale::Changed> fn{nullptr};
                        void                         *arg = nullptr;
        };

        constinit std::atomic<uint16_t> current{UiScale::MinPercent};
        constinit Listener              listeners[UiScale::MaxListeners];
        constinit std::atomic<size_t>   listenerCount{0};
        constinit std::atomic<bool>     touchOn{false};
        constinit std::atomic<uint8_t>  policy{0}; // TouchMode::Auto

        void notify(uint16_t value) {
                const size_t n = listenerCount.load(std::memory_order_acquire);
                for (size_t i = 0; i < n && i < UiScale::MaxListeners; ++i) {
                        const UiScale::Changed fn = listeners[i].fn.load(std::memory_order_acquire);
                        if (fn != nullptr) fn(listeners[i].arg, value);
                }
                return;
        }

} // namespace

uint16_t UiScale::percent() {
        return current.load(std::memory_order_acquire);
}

void UiScale::set(uint16_t percent) {
        const uint16_t value = round(percent);
        if (current.exchange(value, std::memory_order_acq_rel) == value) return;
        notify(value);
        return;
}

bool UiScale::touch() {
        return touchOn.load(std::memory_order_acquire);
}

void UiScale::setTouch(bool on) {
        if (touchOn.exchange(on, std::memory_order_acq_rel) == on) return;
        notify(percent());
        return;
}

void UiScale::setTouchMode(TouchMode mode) {
        policy.store(uint8_t(mode), std::memory_order_release);
        if (mode == TouchMode::On) setTouch(true);
        if (mode == TouchMode::Off) setTouch(false);
        return;
}

UiScale::TouchMode UiScale::touchMode() {
        return TouchMode(policy.load(std::memory_order_acquire));
}

Error UiScale::addListener(Changed listener, void *arg) {
        const size_t i = listenerCount.fetch_add(1, std::memory_order_acq_rel);
        if (i >= MaxListeners) {
                listenerCount.fetch_sub(1, std::memory_order_acq_rel);
                return Error::Full;
        }
        listeners[i].arg = arg;
        listeners[i].fn.store(listener, std::memory_order_release); // read only once it is set
        return Error::Ok;
}

BMDS_NAMESPACE_END
