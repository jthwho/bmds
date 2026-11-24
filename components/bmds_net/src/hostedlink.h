/**
 * @file      hostedlink.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * Espressif's esp-hosted protocol's transport over SDIO, host side (devplan/network.md §38.1):
 * the coprocessor powered and reset, its SDIO function brought up, frames read and split.
 * Private to bmds_net.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <bmds/config.h>
#include <bmds/error.h>
#include <bmds/mutex.h>
#include <bmds/result.h>
#include <bmds/span.h>

#include <sd_protocol_types.h> // sdmmc_card_t

BMDS_NAMESPACE_BEGIN

/**
 * @brief The link to a hosted coprocessor (`BoardWifi`, `BoardWifiChip::Hosted`) on the SDMMC
 *        host's slot: power, reset, the SDIO card's function 1, the slave's registers, and its
 *        packets in and out (each with esp-hosted's 12-byte header).
 *
 * @par Thread Safety
 * `start()` and `stop()` by one task; `receive()` by one (the reader); `send()` by any. The bus
 * is locked for each transfer's commands (not for the interrupt's wait).
 */
class HostedLink {
        public:
                /** @brief esp-hosted's interfaces (a frame's `if_type`). */
                enum class Interface : uint8_t {
                        Station = 1,
                        AccessPoint = 2,
                        Serial = 3, ///< The RPCs.
                        Hci = 4,
                        Private = 5, ///< The start-up exchange.
                        Test = 6,
                };

                /** @brief A frame's header: 12 bytes, little-endian. */
                static constexpr size_t HeaderBytes = 12;

                /** @brief The most bytes a frame's payload has (a 1536-byte buffer less the header). */
                static constexpr size_t MaxPayload = 1536 - HeaderBytes;

                /** @brief A received frame, a view into the read buffer. */
                struct Frame {
                                Interface           interface = Interface::Private;
                                uint8_t             number = 0; ///< `if_num`.
                                uint8_t             flags = 0;  ///< Bit 0: more fragments follow.
                                uint8_t             type = 0;   ///< The packet type (a private frame's: event 0x33).
                                uint16_t            sequence = 0;
                                Span<const uint8_t> payload;
                };

                HostedLink() = default;
                ~HostedLink() { stop(); }
                HostedLink(const HostedLink &) = delete;
                HostedLink &operator=(const HostedLink &) = delete;

                /**
                 * @brief Powers the coprocessor, resets it, brings up its SDIO slot and function 1
                 *        (512-byte blocks, its interrupt), and opens the data path.
                 * @return `Ok`, `NotSupported` (no board Wi-Fi), `NoMem`, or the host's error.
                 * @blocking Its start (up to a second or so).
                 */
                Error start();

                /** @brief Closes the slot, holds the coprocessor in reset and powers it off. Idempotent. */
                void stop();

                /** @brief Returns true between `start()` and `stop()`. */
                bool isStarted() const { return _card != nullptr; }

                /**
                 * @brief Waits up to @p timeoutMs for the slave's interrupt, then reads what it has
                 *        queued (its frames, back to back) into the read buffer.
                 * @return The bytes read (0: an interrupt without packets, or none in time).
                 * @blocking
                 */
                Result<size_t> receive(unsigned int timeoutMs);

                /**
                 * @brief Splits the read buffer's first @p bytes into frames, each checked (its
                 *        length, offset and checksum), calling @p fn for each.
                 * @return The frames found; reading stops at the first bad one.
                 */
                template <typename Fn> size_t forEachFrame(size_t bytes, Fn fn) const {
                        size_t at = 0, n = 0;
                        Frame  f;
                        while (at + HeaderBytes <= bytes) {
                                const size_t used = parse(_rx + at, bytes - at, f);
                                if (used == 0) break;
                                fn(f);
                                at += used;
                                ++n;
                        }
                        return n;
                }

                /**
                 * @brief Sends @p payload on @p interface (`number`), copied after a header: waits
                 *        for the slave's buffer tokens up to @p timeoutMs.
                 * @return `Ok`, `Invalid` (too long), `Timeout` (no buffer at the slave), or the
                 *         host's error.
                 * @blocking
                 */
                Error send(Interface interface, uint8_t number, Span<const uint8_t> payload, unsigned int timeoutMs);

                /** @brief As `send()`, the payload gathered from @p pieces, in order (one copy). @blocking */
                Error send(Interface interface, uint8_t number, Span<const Span<const uint8_t>> pieces,
                           unsigned int timeoutMs);

                /** @brief Returns true while the slave asks the host to hold back sends (throttling). */
                bool isThrottled() const { return _throttled; }

                /** @brief Returns the card (its CIS, for `wifi probe`). */
                sdmmc_card_t *card() const { return _card; }

                /** @brief Returns the frames dropped for a bad checksum or length so far. */
                uint32_t badFrames() const { return _badFrames; }

        private:
                // Reads or writes slave register @p reg (its SLCHOST address).
                Error  readRegister(uint32_t reg, uint32_t &value);
                Error  writeRegister(uint32_t reg, uint32_t value, size_t bytes);
                Error  readStream(uint8_t *to, size_t bytes);
                size_t parse(const uint8_t *at, size_t bytes, Frame &out) const; // 0: not a frame

                sdmmc_card_t    *_card = nullptr;
                uint8_t         *_rx = nullptr;      // the read buffer, DMA memory
                uint8_t         *_scratch = nullptr; // a register's 4 bytes, DMA memory
                uint8_t         *_tx = nullptr;      // a frame being sent, DMA memory
                uint32_t         _txCount = 0;       // the slave's buffers used so far, modulo 0x1000
                uint16_t         _txSequence = 0;
                Mutex            _bus;
                uint32_t         _rxCount = 0; // bytes read so far, modulo 0x100000 (PACKET_LEN's)
                bool             _throttled = false;
                bool             _slotUp = false;
                mutable uint32_t _badFrames = 0;
};

BMDS_NAMESPACE_END
