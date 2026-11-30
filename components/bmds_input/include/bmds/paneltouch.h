/**
 * @file      paneltouch.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstdint>
#include <bmds/config.h>
#include <bmds/error.h>
#include <bmds/io.h>
#include <bmds/semaphore.h>
#include <bmds/stats.h>
#include <bmds/task.h>

BMDS_NAMESPACE_BEGIN

class I2cDevice;
struct PointerEvent;

/**
 * @brief A touch screen as a pointer (`BoardTouch`, devplan/tab5.md §5, step 9): its first
 *        finger is the pointer, at the desktop's point under it (the panel's coordinates turned
 *        as the display turns its picture).
 *
 * A finger going down moves the pointer there; lifted where it went down, it clicks (left);
 * moved further than a few pixels, it drags with the left button down from where it went down;
 * held still for `LongPressMs`, it clicks the right button (a context menu) and does nothing more
 * until it is lifted. Its events are marked `PointerEvent::touch`: the arrow hides while touch is
 * the last input. Each finger is also told as a contact (`PointerEvent::contact`, devplan/tablet.md
 * §6): down, moves, up, with a number while it is down, for the windows that take touch.
 *
 * The controller's interrupt line wakes the driver's task (its reports, as they come); while a
 * finger is down a read every `HeldCheckMs` also finds a lift whose report was missed.
 *
 * @par Thread Safety
 * `init()` once, from the boot; the rest is its own task's.
 */
class PanelTouch {
        public:
                /** @brief Held still this long: the right button. */
                static constexpr uint32_t LongPressMs = 500;

                /** @brief While a finger is down, read at least this often. */
                static constexpr uint32_t HeldCheckMs = 250;

                /** @brief Boot stage: starts the board's touch screen driver, if it has one. */
                static Error init();

                PanelTouch();
                PanelTouch(const PanelTouch &) = delete;
                PanelTouch &operator=(const PanelTouch &) = delete;

        private:
                // The fingers' state (devplan/tablet.md §2).
                enum class Gesture : uint8_t {
                        None,         // no finger
                        Down,         // one down, not yet a drag or a long press
                        Dragging,     // moved: a finger's drag (it may scroll what is under it)
                        Held,         // held still: the right button if it lifts, a selection if it moves
                        Selecting,    // held, then moved: the left button's drag (selects)
                        Two,          // two down, still: the right button if they lift soon
                        TwoScrolling, // two moved: scrolling what is under them
                        TwoDone,      // a two-finger gesture over: nothing until every finger lifts
                };

                // A finger on the desktop.
                struct Point {
                                uint16_t x = 0, y = 0;
                                uint8_t  pressure = 0; // the report's intensity
                                uint8_t  area = 0;
                };

                /** @brief Contacts reported at once at most (the ST712x's ten). */
                static constexpr size_t MaxContacts = 10;

                // A contact being followed (devplan/tablet.md §6): the report has no ids, so each
                // report's points are matched to the last's by distance.
                struct Contact {
                                Point    at;
                                uint32_t order = 0; // when it went down (the gesture's fingers by age)
                                uint8_t  id = 0;
                                bool     down = false;
                                bool     lifting = false; // gone from the report: told up after the gesture
                };

                static void entry(void *arg);
                static void lineIsr(void *arg);
                static void readStats(void *arg, Span<int64_t> values);

                void  run();
                Error attach();
                Error read(Point (&points)[MaxContacts], size_t &count); // the fingers, on the desktop
                void  track(const Point (&points)[MaxContacts], size_t count, bool lifts);
                void  contact(PointerEvent::Contact action, const Contact &c);
                void  finger(const Point (&points)[2], size_t count, uint32_t nowMs);
                void  send(uint16_t x, uint16_t y, uint8_t buttons, bool touchDrag = false, int scrollX = 0,
                           int scrollY = 0);
                bool  toDesktop(uint32_t px, uint32_t py, uint16_t &x, uint16_t &y) const;

                Task       _task;
                Semaphore  _wake{8, 0};
                IoClaim    _claim;
                I2cDevice *_device = nullptr;
                uint16_t   _maxX = 0; // its coordinates' range (the panel's pixels, read at attach)
                uint16_t   _maxY = 0;
                Gesture    _gesture = Gesture::None;
                uint16_t   _downX = 0; // where the finger went down (the desktop's)
                uint16_t   _downY = 0;
                uint32_t   _downMs = 0;
                uint16_t   _lastX = 0; // where it was last seen (the desktop's; two: their midpoint)
                uint16_t   _lastY = 0;
                Contact    _contacts[MaxContacts];
                uint32_t   _order = 0;
                uint8_t    _nextId = 0;
                uint8_t    _down = 0; // contacts down
                uint32_t     _reports = 0; // reads with fingers in them (touch0.reports)
                uint64_t     _readUs = 0;  // reading every report, the empty ones too (touch0.read_us)
                uint32_t     _reads = 0;
                Stats::Group _stats;
};

BMDS_NAMESPACE_END
