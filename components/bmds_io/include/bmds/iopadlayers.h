/**
 * @file      iopadlayers.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <bmds/config.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief The saves of pads' registers, in the order made (devplan/io.md §10.1, §15.11): owners
 *        sharing a pad (`force`) each save it as they find it and put that back as they go,
 *        which is right only when they go in the reverse order. Each save is a layer here; one
 *        let go from the top is written back, one from under another isn't (the pad is still
 *        the upper one's), and the layer above it goes back to what it would have. The pad ends
 *        as it was before the first save, whatever the order.
 *
 * Pure: @p State is the chip's saved registers (`IoChipOps::Saved`). Not thread-safe: the
 * caller holds its lock round each call. Static storage, no allocation.
 *
 * @tparam State    The pad's saved registers, copyable.
 * @tparam Capacity The layers kept at once (all pads); a save past them isn't kept.
 */
template <typename State, size_t Capacity> class IoPadLayers {
        public:
                /** @brief No layer: a save not kept (put back as its own copy says). */
                static constexpr uint32_t NoLayer = 0;

                /**
                 * @brief Pad @p pad saved as @p state, the new top of its layers.
                 * @return Its layer, or `NoLayer` when every slot is taken.
                 * @nonblocking
                 */
                uint32_t push(uint8_t pad, const State &state) {
                        for (Slot &s : _slots) {
                                if (s.layer != NoLayer) continue;
                                if (++_next == NoLayer) ++_next;
                                s.layer = _next;
                                s.pad = pad;
                                s.state = state;
                                return s.layer;
                        }
                        return NoLayer;
                }

                /**
                 * @brief Layer @p layer of pad @p pad let go.
                 * @param[in,out] state In: the caller's copy (used for `NoLayer` or a layer not
                 *        kept). Out: what the pad goes back to, if true.
                 * @return True if the pad is to be written back as @p state (the top layer, or
                 *         one not kept); false if a layer above it stays (nothing written).
                 * @nonblocking
                 */
                bool pop(uint8_t pad, uint32_t layer, State &state) {
                        Slot *mine = find(pad, layer);
                        if (mine == nullptr) return true;
                        // The next layer up on this pad (made later), if any.
                        Slot *above = nullptr;
                        for (Slot &s : _slots)
                                if (s.layer != NoLayer && s.pad == pad && later(s.layer, layer) &&
                                    (above == nullptr || later(above->layer, s.layer)))
                                        above = &s;
                        mine->layer = NoLayer;
                        if (above != nullptr) {
                                above->state = mine->state; // it goes back to what this one would have
                                return false;
                        }
                        state = mine->state;
                        return true;
                }

                /** @brief The layers kept for pad @p pad. @nonblocking */
                size_t depth(uint8_t pad) const {
                        size_t n = 0;
                        for (const Slot &s : _slots)
                                if (s.layer != NoLayer && s.pad == pad) ++n;
                        return n;
                }

        private:
                struct Slot {
                                uint32_t layer = NoLayer;
                                uint8_t  pad = 0;
                                State    state{};
                };

                // Layer numbers grow (wrapping past NoLayer): @p a made after @p b.
                static bool later(uint32_t a, uint32_t b) { return int32_t(a - b) > 0; }

                Slot *find(uint8_t pad, uint32_t layer) {
                        if (layer == NoLayer) return nullptr;
                        for (Slot &s : _slots)
                                if (s.layer == layer && s.pad == pad) return &s;
                        return nullptr;
                }

                Slot     _slots[Capacity];
                uint32_t _next = NoLayer;
};

BMDS_NAMESPACE_END
