/**
 * @file      idle.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * Idle: the display dimmed, then off (devplan/power.md §2). Private to bmds_power.
 */

#pragma once

#include <bmds/config.h>
#include <bmds/error.h>

BMDS_NAMESPACE_BEGIN

namespace Idle {

        /** @brief Its settings declared, its timer armed (where there is a display). Every board. */
        Error init();

        /** @brief The power's source changed: the delays for the new one. */
        void sourceChanged();

} // namespace Idle

BMDS_NAMESPACE_END
