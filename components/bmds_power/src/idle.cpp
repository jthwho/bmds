/**
 * @file      idle.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * Idle (devplan/power.md §2): the display dimmed, then its output off, after a while without local
 * input, sooner on battery; any input brings it back (Display::wake()). One timer, armed for the
 * next of the two, armed again when it fires or the picture comes back: no ticking while idle.
 */

#include <freertos/FreeRTOS.h>
#include <freertos/timers.h>
#include <bmds/board.h>
#include <bmds/configtypes.h>
#include <bmds/display.h>
#include <bmds/log.h>
#include <bmds/power.h>
#include <bmds/staticobject.h>
#include <bmds/sysconf.h>
#include <bmds/system.h>

#include "idle.h"

BMDS_NAMESPACE_BEGIN

namespace {

        constexpr const char *KeyDim = "display/dim-after";
        constexpr const char *KeyOff = "display/off-after";
        constexpr const char *KeyDimBattery = "display/dim-after-battery";
        constexpr const char *KeyOffBattery = "display/off-after-battery";

        constinit Display                       *display = nullptr;
        constinit StaticTimer_t                  timerBuffer;
        constinit TimerHandle_t                  timer = nullptr;
        constinit uint32_t                       startedMs = 0; // idle's reference before any input
        constinit SysConf::Watcher              *watcher = nullptr;
        constinit StaticObject<SysConf::Watcher> watcherObject;

        uint32_t nowMs() {
                return uint32_t(System::uptimeUs() / 1000);
        }

        // A delay setting in ms (0: never).
        uint32_t delayMs(const char *key, uint32_t fallbackS) {
                const Result<int32_t> v = SysConf::getInt(StringView(key));
                const int32_t         s = v.isOk() ? v.value() : int32_t(fallbackS);
                return s > 0 ? uint32_t(s) * 1000 : 0;
        }

        // The delays for where the power comes from now: the battery's on battery.
        void delays(uint32_t &dim, uint32_t &off) {
                const bool battery = Power::hasBattery() && Power::state().source == Power::Source::Battery;
                dim = battery ? delayMs(KeyDimBattery, 60) : delayMs(KeyDim, 0);
                off = battery ? delayMs(KeyOffBattery, 180) : delayMs(KeyOff, 0);
                if (dim != 0 && off != 0 && dim >= off) dim = 0; // off first: no dimming before it
                return;
        }

        // Acts on what is due and arms the timer for the next (none: stopped until input).
        void evaluate() {
                if (display == nullptr || timer == nullptr) return;
                uint32_t dim = 0, off = 0;
                delays(dim, off);
                const uint32_t now = nowMs();
                const uint32_t last = display->lastInputMs() != 0 ? display->lastInputMs() : startedMs;
                const uint32_t idle = now - last;
                if (!display->isIdleOff()) {
                        if (off != 0 && idle >= off) {
                                if (display->idleOff())
                                        bmdsInfo("power: idle %u s: the display off", unsigned(idle / 1000));
                        } else if (dim != 0 && idle >= dim && !display->isDimmed()) {
                                display->setDimmed(true);
                        }
                }
                // The next moment something is due.
                uint32_t next = 0;
                if (!display->isIdleOff()) {
                        if (dim != 0 && !display->isDimmed() && idle < dim) next = dim - idle;
                        if (off != 0 && idle < off && (next == 0 || off - idle < next)) next = off - idle;
                }
                if (next == 0) {
                        (void)xTimerStop(timer, 0);
                        return;
                }
                (void)xTimerChangePeriod(timer, pdMS_TO_TICKS(next < 50 ? 50 : next), 0);
                return;
        }

        void fired(TimerHandle_t) {
                evaluate();
                return;
        }

        // The picture back from idle (the input's task), a setting changed: armed again.
        void again(void *) {
                evaluate();
                return;
        }

} // namespace

Error Idle::init() {
        auto [d, derr] = Display::display(0);
        if (derr.isError()) return Error::Ok; // no display: nothing to dim
        // The delays: the battery's only where there is one (seconds; 0 never).
        // A panel dims and goes dark by default; a monitor (HDMI) doesn't blank unless asked (it
        // can't dim, and is often watched without local input: a capture, a remote session).
        const bool    panel = d->isHandheld();
        Config::Param p[4];
        p[0] = Config::Param{KeyDim,
                             Config::Type::Int,
                             panel ? "300" : "0",
                             "Seconds without input before the display dims (0: never)",
                             0,
                             14400,
                             nullptr,
                             nullptr};
        p[1] = Config::Param{KeyOff,
                             Config::Type::Int,
                             panel ? "900" : "0",
                             "Seconds without input before the display turns off (0: never); any input brings it back",
                             0,
                             14400,
                             nullptr,
                             nullptr};
        p[2] = Config::Param{KeyDimBattery,
                             Config::Type::Int,
                             "60",
                             "On battery: seconds without input before the display dims (0: never)",
                             0,
                             14400,
                             nullptr,
                             nullptr};
        p[3] = Config::Param{KeyOffBattery,
                             Config::Type::Int,
                             "180",
                             "On battery: seconds without input before the display turns off (0: never)",
                             0,
                             14400,
                             nullptr,
                             nullptr};
        const size_t declared = Power::hasBattery() ? 4 : 2;
        for (size_t i = 0; i < declared; ++i)
                if (auto [id, err] = SysConf::declareKernel(p[i]); err.isError()) return err;
        display = d;
        startedMs = nowMs();
        timer = xTimerCreateStatic("idle", pdMS_TO_TICKS(1000), pdFALSE, nullptr, fired, &timerBuffer);
        if (timer == nullptr) return Error::NoMem;
        watcherObject.create();
        watcher = &*watcherObject;
        if (Error err = watcher->start(StringView("display"), again, nullptr); err.isError()) return err;
        display->setWoken(again, nullptr);
        evaluate();
        return Error::Ok;
}

void Idle::sourceChanged() {
        evaluate();
        return;
}

BMDS_NAMESPACE_END
