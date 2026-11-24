/**
 * @file      m5tab5keyboard.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <atomic>
#include <cstdint>
#include <bmds/config.h>
#include <bmds/error.h>
#include <bmds/io.h>
#include <bmds/keyboarddecoder.h>
#include <bmds/semaphore.h>
#include <bmds/task.h>

BMDS_NAMESPACE_BEGIN

class I2cDevice;

/**
 * @brief M5Stack's Tab5 Keyboard (A164) on the board's I²C bus
 *        (`BoardKeyboardChip::M5Tab5Keyboard`, devplan/tab5.md step 7): a
 *        keyboard like a USB one, its keys turned into boot reports for a
 *        `KeyboardDecoder` (repeat, the locks) and delivered through `Input`.
 *
 * The keyboard is read in its normal mode (each key's press and release, by
 * row and column) and keyed here: "Aa" is Shift while held, a tap makes the
 * next key shifted, a double tap is Caps Lock; "sym" gives each key its
 * second legend and is a Fn layer (F1-F12 on the number row, Home, End,
 * Page Up and Down on the arrows, Insert on del). Its LEDs show Caps Lock (and
 * a shift waiting) and sym held.
 *
 * Its interrupt line wakes the driver's task: no polling. The line is low
 * while events wait and, with the GPIO's pull-down, while the keyboard is
 * away: a rising edge is the keyboard coming (or its events read), a
 * failed read its going.
 *
 * @par Thread Safety
 * `init()` once, from the boot; the rest is its own task's.
 */
class M5Tab5Keyboard {
        public:
                /** @brief Boot stage: starts the board's Tab5 Keyboard driver, if it has one. */
                static Error init();

                M5Tab5Keyboard() = default;
                M5Tab5Keyboard(const M5Tab5Keyboard &) = delete;
                M5Tab5Keyboard &operator=(const M5Tab5Keyboard &) = delete;

        private:
                static void entry(void *arg);
                static void lineIsr(void *arg);
                static void locksChanged(void *arg, uint8_t locks);
                static void emit(void *arg, const KeyEvent &event);

                void  run();
                Error attach();
                void  detach();
                Error drain(); // the events waiting, read and keyed
                void  key(uint8_t row, uint8_t col, bool pressed);
                void  send();                 // the keys down as a boot report
                void  tapLock(uint8_t usage); // a lock key pressed and let go
                void  showLeds();
                bool  isLineAsserted() const;

                // A key down: its usage and whether it is typed shifted, chosen as it went down.
                struct Down {
                                uint8_t row = 0xff;
                                uint8_t col = 0xff;
                                uint8_t usage = 0;
                                bool    shift = false;
                };
                static constexpr size_t MaxDown = 6; // a boot report's keys

                Task                 _task;
                Semaphore            _wake{8, 0};
                IoClaim              _claim;
                I2cDevice           *_device = nullptr;
                KeyboardDecoder      _decoder;
                Down                 _down[MaxDown];
                std::atomic<uint8_t> _locks{0}; // Input's, for the task (locksChanged())
                std::atomic<bool>    _locksChanged{false};
                uint8_t              _ledsShown = 0xff; // the LED state written (0xff: none yet)
                uint32_t             _aaDownMs = 0;     // when Aa went down
                uint32_t             _aaTapMs = 0;      // when the last tap began (a double tap's)
                uint32_t             _attachedMs = 0;   // when it attached (keys then: Input::attachKey())
                bool                 _attached = false;
                bool                 _ctrl = false;
                bool                 _alt = false;
                bool                 _aa = false;      // Aa held
                bool                 _aaUsed = false;  // a key went down while it was held
                bool                 _oneShot = false; // Aa tapped: the next key shifted
                bool                 _sym = false;     // sym held
};

BMDS_NAMESPACE_END
