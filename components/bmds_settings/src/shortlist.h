/**
 * @file      shortlist.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstdint>
#include <bmds/config.h>
#include <bmds/detailsview.h>
#include <bmds/uiscale.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief A list as tall as @p rows rows and its header: a settings page's row (the form asks its
 *        size hint). Settings' panels' (the Software page's sources and keys, the saved networks).
 *
 * @par Thread Safety
 * As `Widget`.
 */
class ShortList final : public DetailsView {
        public:
                ShortList(Widget *parent, uint16_t rows) : DetailsView(parent), _rows(rows) {}

                GuiSize sizeHint() const override {
                        return GuiSize{UiScale::PxColumn{200},
                                       uint16_t(headerHeight() + _rows * rowHeight() + UiScale::px(4))};
                }

        private:
                uint16_t _rows;
};

BMDS_NAMESPACE_END
