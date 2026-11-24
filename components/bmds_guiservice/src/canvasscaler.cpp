/**
 * @file      canvasscaler.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * A logical canvas's picture stretched by the PPA (devplan/uiscale.md §6).
 */

#include <bmds/mutex.h>
#include <bmds/rect.h>
#include <bmds/staticobject.h>
#include "canvasscaler.h"

BMDS_NAMESPACE_BEGIN

namespace {

        constexpr unsigned int JobTimeoutMs = 200;

        struct State {
                        Mutex lock;
                        Ppa   ppa;
        };

        constinit StaticObject<State> state;

} // namespace

void CanvasScaler::init() {
        if (!state.isCreated()) state.create();
        return;
}

Error CanvasScaler::stretch(const Ppa::Picture &from, uint16_t width, uint16_t height, const Ppa::Picture &to,
                            uint16_t scale16) {
        if (!state.isCreated()) return Error::InvalidState;
        Mutex::Locker locker(state->lock, WaitForever);
        if (!state->ppa.isStarted()) {
                const Error err = state->ppa.start();
                if (err.isError()) return err;
        }
        Error err = state->ppa.scale(from, Rect{0, 0, width, height}, to, 0, 0, scale16, scale16, JobTimeoutMs);
        if (err.isOk()) err = state->ppa.wait(JobTimeoutMs);
        return err;
}

BMDS_NAMESPACE_END
