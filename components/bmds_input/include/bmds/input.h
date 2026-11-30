/**
 * @file      input.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <bmds/config.h>
#include <bmds/error.h>
#include <bmds/inputevent.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief Where keyboards', mice's and pads' events go (`devplan/input.md` §4): one
 *        consumer, the desktop, sets itself as the sink.
 *
 * Without a sink, events are dropped.
 *
 * @par Thread Safety
 * All functions from any task. The sink's functions run on the task that
 * delivers the event (a USB host's), one event at a time; `setSink()` waits
 * for a delivery in progress, so after it returns the old sink is not called.
 */
namespace Input {

        /** @brief A consumer of events. Its functions must not block for long. */
        struct Sink {
                        void (*key)(void *arg, const KeyEvent &event) = nullptr;
                        void (*pointer)(void *arg, const PointerEvent &event) = nullptr;
                        void (*pad)(void *arg, const PadEvent &event) = nullptr; ///< May be null: dropped.
                        void *arg = nullptr;
        };

        /** @brief Boot stage: makes the sink's lock. Before anything delivers or sets a sink. */
        Error init();

        /** @brief Sets the consumer (copied); null: none. */
        void setSink(const Sink *sink);

        /** @brief Delivers a key event to the sink. */
        void key(const KeyEvent &event);

        /** @brief Delivers a pointer event to the sink. */
        void pointer(const PointerEvent &event);

        /** @brief Delivers a pad event to the sink. */
        void pad(const PadEvent &event);

        /** @brief Told of a key (its HID usage) down in a keyboard's first second attached. */
        using AttachKey = void (*)(uint8_t usage);

        /** @brief How long after a keyboard is attached its keys go to the `AttachKey` handler. */
        inline constexpr uint32_t AttachKeyMs = 1000;

        /**
         * @brief Sets who is told of the keys down in a keyboard's first second attached: a key held
         *        as it was plugged in, or as the system started (devplan/update.md §17: Esc starts
         *        recovery); null: none. Called on the keyboard's task, before the key's event.
         */
        void setAttachKeyHandler(AttachKey handler);

        /** @brief Tells the `AttachKey` handler, if any, of @p usage (the keyboard's driver). */
        void attachKey(uint8_t usage);

        /**
         * @brief Returns the lock keys' state (`KeyEvent::Lock` bits): the system's, not a
         *        keyboard's (caps lock pressed on one shows on every one's LEDs).
         * @nonblocking
         */
        uint8_t locks();

        /**
         * @brief Told the locks changed (a keyboard's driver, for its LEDs and decoder): on the
         *        task that changed them; mustn't block for long (move the work to its own task).
         */
        using LocksChanged = void (*)(void *arg, uint8_t locks);

        /** @brief Listeners `addLocksListener()` takes. */
        inline constexpr size_t MaxLocksListeners = 4;

        /**
         * @brief Adds a listener for the locks (each keyboard driver, once).
         * @return `Ok`, or `Full`.
         */
        Error addLocksListener(LocksChanged listener, void *arg);

        /** @brief Sets the locks (a keyboard's lock key changed them): every listener told. */
        void setLocks(uint8_t locks);

        /**
         * @brief Returns how many keyboards are attached (devplan/tablet.md §5): USB keyboards
         *        and the Tab5 Keyboard; not a remote one (`ScreenShare`'s injected keys). @nonblocking
         */
        size_t keyboards();

        /**
         * @brief Told the keyboards attached changed (@p count now): on the driver's task; mustn't
         *        block for long.
         */
        using KeyboardsChanged = void (*)(void *arg, size_t count);

        /** @brief Listeners `addKeyboardsListener()` takes. */
        inline constexpr size_t MaxKeyboardsListeners = 2;

        /**
         * @brief Adds a listener for the keyboards attached (the window manager, once).
         * @return `Ok`, or `Full`.
         */
        Error addKeyboardsListener(KeyboardsChanged listener, void *arg);

        /** @brief A keyboard's driver: one was attached (@p attached) or detached. Listeners told. */
        void keyboardAttached(bool attached);

        /**
         * @brief Returns how many mice are attached (devplan/tablet-shell.md §4.1): USB mice; not
         *        a remote one (`ScreenShare`'s injected pointer). @nonblocking
         */
        size_t mice();

        /** @brief A mouse's driver: one was attached (@p attached) or detached. Listeners told. */
        void mouseAttached(bool attached);

        /** @brief Returns how many touch screens answer (a board's, once its controller does). @nonblocking */
        size_t touchScreens();

        /** @brief A touch screen's driver: its controller answered (@p attached), or went. Listeners told. */
        void touchScreenAttached(bool attached);

        /**
         * @brief Told that the keyboards, mice or touch screens attached changed: on the driver's
         *        task; mustn't block for long.
         */
        using DevicesChanged = void (*)(void *arg);

        /** @brief Listeners `addDevicesListener()` takes. */
        inline constexpr size_t MaxDevicesListeners = 2;

        /**
         * @brief Adds a listener for the devices attached (the window manager's tablet mode, once).
         * @return `Ok`, or `Full`.
         */
        Error addDevicesListener(DevicesChanged listener, void *arg);

} // namespace Input

BMDS_NAMESPACE_END
