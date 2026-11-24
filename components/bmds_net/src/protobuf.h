/**
 * @file      protobuf.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * Protocol buffers' wire format, as much as esp-hosted's RPCs use (devplan/network.md §38.1):
 * varints and length-delimited fields, written into and read from a caller's bytes. Private to
 * bmds_net.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <bmds/config.h>
#include <bmds/span.h>

BMDS_NAMESPACE_BEGIN

namespace Protobuf {

        /**
         * @brief Writes fields into @p out, in order. A message nested in another is written by
         *        `begin()` (its length's room kept) and `end()` (the length filled in).
         *
         * @par Thread Safety
         * A value its user owns.
         */
        class Writer {
                public:
                        /** @brief The most nested messages open at once. */
                        static constexpr size_t MaxDepth = 4;

                        explicit Writer(Span<uint8_t> out) : _out(out) {}

                        /** @brief Returns true unless a field didn't fit (or nesting went wrong). */
                        bool ok() const { return _ok; }

                        /** @brief Returns the bytes written. */
                        Span<const uint8_t> written() const { return Span<const uint8_t>(_out.data(), _at); }

                        void varint(uint32_t field, uint64_t value) {
                                key(field, 0);
                                raw(value);
                                return;
                        }

                        /** @brief A signed 32-bit field (`int32`: negatives as ten bytes, as protobuf does). */
                        void int32(uint32_t field, int32_t value) {
                                varint(field, uint64_t(int64_t(value)));
                                return;
                        }

                        void bytes(uint32_t field, Span<const uint8_t> value) {
                                key(field, 2);
                                raw(value.size());
                                put(value.data(), value.size());
                                return;
                        }

                        /** @brief Opens a nested message as field @p field (its length 2 bytes' room: < 16 KB). */
                        void begin(uint32_t field) {
                                key(field, 2);
                                if (_depth == MaxDepth || _at + 2 > _out.size()) {
                                        _ok = false;
                                        return;
                                }
                                _open[_depth++] = _at;
                                _at += 2;
                                return;
                        }

                        /** @brief Closes the innermost nested message: its length as a two-byte varint. */
                        void end() {
                                if (_depth == 0) {
                                        _ok = false;
                                        return;
                                }
                                const size_t at = _open[--_depth];
                                const size_t n = _at - at - 2;
                                if (n >= 0x4000) {
                                        _ok = false;
                                        return;
                                }
                                _out[at] = uint8_t(0x80 | (n & 0x7f)); // two bytes always: no move
                                _out[at + 1] = uint8_t(n >> 7);
                                return;
                        }

                private:
                        void key(uint32_t field, uint32_t wire) {
                                raw(uint64_t(field) << 3 | wire);
                                return;
                        }
                        void raw(uint64_t v) {
                                do {
                                        uint8_t b = uint8_t(v & 0x7f);
                                        v >>= 7;
                                        if (v != 0) b |= 0x80;
                                        put(&b, 1);
                                } while (v != 0);
                                return;
                        }
                        void put(const uint8_t *p, size_t n) {
                                if (_at + n > _out.size()) {
                                        _ok = false;
                                        return;
                                }
                                if (n != 0) std::memcpy(_out.data() + _at, p, n);
                                _at += n;
                                return;
                        }

                        Span<uint8_t> _out;
                        size_t        _at = 0;
                        size_t        _open[MaxDepth] = {};
                        size_t        _depth = 0;
                        bool          _ok = true;
        };

        /**
         * @brief Reads a message's fields one by one (`next()`), or finds one (`find()`).
         *
         * @par Thread Safety
         * A value its user owns.
         */
        class Reader {
                public:
                        /** @brief A field as read: a varint's value, or a length-delimited one's bytes. */
                        struct Field {
                                        uint32_t            number = 0;
                                        uint8_t             wire = 0; ///< 0 varint, 2 bytes (others skipped)
                                        uint64_t            value = 0;
                                        Span<const uint8_t> bytes;
                        };

                        explicit Reader(Span<const uint8_t> in) : _in(in) {}

                        /** @brief The next field; false at the end or on a malformed one. */
                        bool next(Field &f) {
                                while (_at < _in.size()) {
                                        uint64_t key = 0;
                                        if (!raw(key)) return false;
                                        f.number = uint32_t(key >> 3);
                                        f.wire = uint8_t(key & 7);
                                        f.bytes = Span<const uint8_t>();
                                        f.value = 0;
                                        switch (f.wire) {
                                                case 0:
                                                        if (!raw(f.value)) return false;
                                                        return true;
                                                case 2: {
                                                        uint64_t n = 0;
                                                        if (!raw(n) || _at + n > _in.size()) return false;
                                                        f.bytes = _in.mid(_at, size_t(n));
                                                        _at += size_t(n);
                                                        return true;
                                                }
                                                case 1: _at += 8; break; // 64-bit: skipped
                                                case 5: _at += 4; break; // 32-bit: skipped
                                                default: return false;
                                        }
                                }
                                return false;
                        }

                        /** @brief Field @p number of @p in (the first), or false. */
                        static bool find(Span<const uint8_t> in, uint32_t number, Field &out) {
                                Reader r(in);
                                while (r.next(out))
                                        if (out.number == number) return true;
                                return false;
                        }

                        /** @brief A varint field's value (@p fallback if absent). */
                        static uint64_t value(Span<const uint8_t> in, uint32_t number, uint64_t fallback = 0) {
                                Field f;
                                return find(in, number, f) && f.wire == 0 ? f.value : fallback;
                        }

                        /** @brief A length-delimited field's bytes (empty if absent). */
                        static Span<const uint8_t> bytes(Span<const uint8_t> in, uint32_t number) {
                                Field f;
                                return find(in, number, f) && f.wire == 2 ? f.bytes : Span<const uint8_t>();
                        }

                private:
                        bool raw(uint64_t &out) {
                                out = 0;
                                for (unsigned int shift = 0; _at < _in.size() && shift < 64; shift += 7) {
                                        const uint8_t b = _in[_at++];
                                        out |= uint64_t(b & 0x7f) << shift;
                                        if ((b & 0x80) == 0) return true;
                                }
                                return false;
                        }

                        Span<const uint8_t> _in;
                        size_t              _at = 0;
        };

} // namespace Protobuf

BMDS_NAMESPACE_END
