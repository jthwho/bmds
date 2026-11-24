/**
 * @file      hostedlink.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * esp-hosted's SDIO transport, host side (devplan/network.md §38.1). The slave is Espressif's
 * SDIO slave: its SLCHOST registers at function 1 (the address's low 10 bits), its queued bytes
 * read with CMD53 ending at 0x1F800. Sequences from esp-hosted 1.4's host (sdio_wrapper.c,
 * sdio_drv.c), the version M5Stack's C6 firmware speaks.
 */

#include <cstring>
#include <driver/sdmmc_default_configs.h>
#include <driver/sd_host.h>
#include <driver/sdmmc_host.h>
#include <sd_protocol_defs.h>
#include <sdmmc_cmd.h>
#include <bmds/board.h>
#include <bmds/boardlines.h>
#include <bmds/log.h>
#include <bmds/memory.h>
#include <bmds/mutex.h>
#include <bmds/system.h>
#include <bmds/task.h>
#include "hostedlink.h"

extern "C" {
// ESP-IDF's legacy SDMMC host (sdmmc_internal.h, not installed): a slot's handle.
sd_host_slot_handle_t sdmmc_get_slot_handle(int slot_id);
}

BMDS_NAMESPACE_BEGIN

namespace {

        // The slave's registers (SLCHOST, function 1: the low 10 bits are the address).
        constexpr uint32_t SlcHost = 0x3FF55000;
        constexpr uint32_t RegIntRaw = SlcHost + 0x50;
        constexpr uint32_t RegIntClear = SlcHost + 0xD4;
        constexpr uint32_t RegPacketLength = SlcHost + 0x60;
        constexpr uint32_t RegToSlave = SlcHost + 0x8C; // scratch 7: the host's interrupts to the slave
        constexpr uint32_t AddressMask = 0x3FF;

        constexpr uint32_t IntNewPacket = 1u << 23;
        constexpr uint32_t IntThrottleOn = 1u << 7;
        constexpr uint32_t IntThrottleOff = 1u << 6;
        constexpr uint8_t  OpenDataPath = 1u << 0; // the host's interrupt 0 (ESP_OPEN_DATA_PATH)

        constexpr uint32_t StreamEnd = 0x1F800;  // a CMD53 transfer ends here
        constexpr uint32_t LengthMask = 0xFFFFF; // PACKET_LEN counts modulo 0x100000
        constexpr uint32_t LengthModulo = 0x100000;
        constexpr size_t   BlockBytes = 512;
        constexpr size_t   RxBufferBytes = 32 * 1024;  // the slave's queue (20 frames) read at once
        constexpr size_t   TxBufferBytes = 1536;       // one frame, as the slave's buffers are
        constexpr uint32_t RegTokens = SlcHost + 0x44; // bits 16-27: the slave's buffers handed out
        constexpr uint32_t TokenMask = 0xFFF;
        constexpr uint32_t TokenModulo = 0x1000;

        // CCCR registers (function 0).
        constexpr uint32_t CccrFnEnable = 0x02;
        constexpr uint32_t CccrFnReady = 0x03;
        constexpr uint32_t CccrIntEnable = 0x04;
        constexpr uint32_t CccrBlockSizeLow = 0x10;
        constexpr uint32_t FbrBytes = 0x100; // each function's FBR

        constexpr unsigned int ResetMs = 10;
        constexpr unsigned int Attempts = 5;  // the card and its function brought up again
        constexpr unsigned int BootMs = 1000; // its firmware starting (after reset)
        constexpr unsigned int CardRetryMs = 100;
        constexpr unsigned int LineTimeoutMs = 100;
        constexpr unsigned int FnReadyTries = 100; // 10 ms apart: its firmware readying function 1

        Error fromEsp(esp_err_t err) {
                return err == ESP_OK ? Error(Error::Ok) : Error::fromEspErr(err);
        }

        uint16_t checksumOf(const uint8_t *data, size_t bytes) {
                uint16_t sum = 0;
                for (size_t i = 0; i < bytes; ++i) sum = uint16_t(sum + data[i]);
                return sum;
        }

        uint16_t le16(const uint8_t *p) {
                return uint16_t(p[0] | p[1] << 8);
        }

} // namespace

Error HostedLink::start() {
        const BoardWifi &w = board().wifi;
        if (w.chip != BoardWifiChip::Hosted) return Error::NotSupported;
        if (isStarted()) return Error::Ok;
        _rx = static_cast<uint8_t *>(Memory::alloc(MemSpace::PsramDma, RxBufferBytes));
        _scratch = static_cast<uint8_t *>(Memory::alloc(MemSpace::InternalDma, 64));
        _tx = static_cast<uint8_t *>(Memory::alloc(MemSpace::InternalDma, TxBufferBytes));
        auto *card = static_cast<sdmmc_card_t *>(Memory::alloc(MemSpace::Internal, sizeof(sdmmc_card_t)));
        if (_rx == nullptr || _scratch == nullptr || _tx == nullptr || card == nullptr) {
                Memory::free(card);
                stop();
                return Error::NoMem;
        }
        std::memset(card, 0, sizeof(sdmmc_card_t));
        // Powered, held in reset briefly, let go: its ROM, then esp-hosted's slave, starts.
        Error err = BoardLines::set(w.reset, true, LineTimeoutMs);
        if (err.isOk()) err = BoardLines::set(w.power, true, LineTimeoutMs);
        if (err.isOk()) Task::sleep(ResetMs);
        if (err.isOk()) err = BoardLines::set(w.reset, false, LineTimeoutMs);
        // Its SDIO hardware answers before its firmware runs, which resets the peripheral as it
        // starts: talked to only once that is done (esp-hosted's host waits too).
        if (err.isOk()) Task::sleep(BootMs);
        // Its slot only: the controller is shared with the card's (tab5.md §3.8).
        if (err.isOk()) err = fromEsp(sdmmc_host_init());
        if (err.isOk()) {
                sdmmc_slot_config_t slot = {};
                slot.clk = static_cast<gpio_num_t>(w.clk);
                slot.cmd = static_cast<gpio_num_t>(w.cmd);
                slot.d0 = static_cast<gpio_num_t>(w.d0);
                slot.d1 = static_cast<gpio_num_t>(w.d1);
                slot.d2 = static_cast<gpio_num_t>(w.d2);
                slot.d3 = static_cast<gpio_num_t>(w.d3);
                slot.d4 = slot.d5 = slot.d6 = slot.d7 = GPIO_NUM_NC;
                slot.cd = SDMMC_SLOT_NO_CD;
                slot.wp = SDMMC_SLOT_NO_WP;
                slot.width = w.busWidth;
                err = fromEsp(sdmmc_host_init_slot(w.slot, &slot));
                _slotUp = err.isOk();
        }
        if (err.isError()) {
                Memory::free(card);
                stop();
                return err;
        }
        sdmmc_host_t host = SDMMC_HOST_DEFAULT();
        host.slot = w.slot;
        host.max_freq_khz = int(w.maxKhz);
        host.flags =
                (w.busWidth == 4 ? SDMMC_HOST_FLAG_4BIT : SDMMC_HOST_FLAG_1BIT) | SDMMC_HOST_FLAG_ALLOC_ALIGNED_BUF;
        const char *step = "card init";
        for (unsigned int attempt = 0; attempt < Attempts; ++attempt) {
                if (attempt != 0) Task::sleep(CardRetryMs);
                std::memset(card, 0, sizeof(sdmmc_card_t));
                step = "card init";
                esp_err_t e = sdmmc_card_init(&host, card);
                _card = card;
                // Function 1 on, ready; its interrupt (and the master's) on; 512-byte blocks for both.
                uint8_t v = 0;
                if (e == ESP_OK) step = "function enable";
                if (e == ESP_OK) e = sdmmc_io_read_byte(card, 0, CccrFnEnable, &v);
                if (e == ESP_OK) e = sdmmc_io_write_byte(card, 0, CccrFnEnable, uint8_t(v | 0x02), nullptr);
                if (e == ESP_OK) step = "function ready";
                for (unsigned int i = 0; e == ESP_OK && i < FnReadyTries; ++i) {
                        e = sdmmc_io_read_byte(card, 0, CccrFnReady, &v);
                        if (e == ESP_OK && (v & 0x02) != 0) break;
                        Task::sleep(10);
                }
                if (e == ESP_OK && (v & 0x02) == 0) e = ESP_ERR_TIMEOUT;
                if (e == ESP_OK) step = "interrupt enable";
                if (e == ESP_OK) e = sdmmc_io_read_byte(card, 0, CccrIntEnable, &v);
                if (e == ESP_OK) e = sdmmc_io_write_byte(card, 0, CccrIntEnable, uint8_t(v | 0x03), nullptr);
                if (e == ESP_OK) step = "block size";
                for (uint32_t fn = 0; fn <= 1 && e == ESP_OK; ++fn) {
                        e = sdmmc_io_write_byte(card, 0, fn * FbrBytes + CccrBlockSizeLow, BlockBytes & 0xff, nullptr);
                        if (e == ESP_OK)
                                e = sdmmc_io_write_byte(card, 0, fn * FbrBytes + CccrBlockSizeLow + 1, BlockBytes >> 8,
                                                        nullptr);
                }
                _rxCount = 0;
                _txCount = 0;
                _txSequence = 0;
                _throttled = false;
                if (e == ESP_OK) {
                        step = "open data path";
                        err = writeRegister(RegToSlave, OpenDataPath, 1);
                } else {
                        err = Error::fromEspErr(e);
                }
                if (err.isOk()) break;
        }
        if (err.isError()) {
                bmdsWarn("wlan: the coprocessor's SDIO function didn't start (%s): %s", step, err.desc());
                stop();
                return err;
        }
        return Error::Ok;
}

void HostedLink::stop() {
        const BoardWifi &w = board().wifi;
        if (_slotUp) (void)sdmmc_host_deinit_slot(w.slot); // the last slot takes the controller
        _slotUp = false;
        Memory::free(_card);
        _card = nullptr;
        if (w.chip == BoardWifiChip::Hosted) {
                (void)BoardLines::set(w.reset, true, LineTimeoutMs);
                (void)BoardLines::set(w.power, false, LineTimeoutMs);
        }
        Memory::free(_rx);
        _rx = nullptr;
        Memory::free(_scratch);
        _scratch = nullptr;
        Memory::free(_tx);
        _tx = nullptr;
        return;
}

Error HostedLink::readRegister(uint32_t reg, uint32_t &value) {
        const esp_err_t e = sdmmc_io_read_bytes(_card, 1, reg & AddressMask, _scratch, 4);
        if (e != ESP_OK) return Error::fromEspErr(e);
        value = uint32_t(_scratch[0]) | uint32_t(_scratch[1]) << 8 | uint32_t(_scratch[2]) << 16 |
                uint32_t(_scratch[3]) << 24;
        return Error::Ok;
}

Error HostedLink::writeRegister(uint32_t reg, uint32_t value, size_t bytes) {
        if (bytes == 1) return fromEsp(sdmmc_io_write_byte(_card, 1, reg & AddressMask, uint8_t(value), nullptr));
        for (size_t i = 0; i < 4; ++i) _scratch[i] = uint8_t(value >> (8 * i));
        return fromEsp(sdmmc_io_write_bytes(_card, 1, reg & AddressMask, _scratch, bytes));
}

// @p bytes of the slave's queue, in whole blocks and then the rest, each transfer ending at
// StreamEnd (the address says how much is left).
Error HostedLink::readStream(uint8_t *to, size_t bytes) {
        size_t left = bytes;
        while (left > 0) {
                const size_t    chunk = left >= BlockBytes ? left / BlockBytes * BlockBytes : left;
                const esp_err_t e = chunk >= BlockBytes ? sdmmc_io_read_blocks(_card, 1, StreamEnd - left, to, chunk)
                                                        : sdmmc_io_read_bytes(_card, 1, StreamEnd - left, to, chunk);
                if (e != ESP_OK) return Error::fromEspErr(e);
                to += chunk;
                left -= chunk;
        }
        return Error::Ok;
}

Result<size_t> HostedLink::receive(unsigned int timeoutMs) {
        if (!isStarted()) return makeError<size_t>(Error::InvalidState);
        const TickType_t ticks = timeoutMs == WaitForever ? portMAX_DELAY : pdMS_TO_TICKS(timeoutMs);
        // The slot's own wait: the legacy one logs an error for every timeout.
        if (sd_host_slot_wait_io_int(sdmmc_get_slot_handle(board().wifi.slot), ticks) != ESP_OK)
                return makeResult<size_t>(0);
        Mutex::Locker bus(_bus, WaitForever); // its registers and queue, a sender's between
        uint32_t      interrupts = 0;
        Error         err = readRegister(RegIntRaw, interrupts);
        if (err.isOk() && interrupts != 0) err = writeRegister(RegIntClear, interrupts, 4);
        if (err.isError()) return makeError<size_t>(err);
        if ((interrupts & IntThrottleOn) != 0) _throttled = true;
        if ((interrupts & IntThrottleOff) != 0) _throttled = false;
        if ((interrupts & IntNewPacket) == 0) return makeResult<size_t>(0);
        uint32_t length = 0;
        err = readRegister(RegPacketLength, length);
        if (err.isError()) return makeError<size_t>(err);
        length &= LengthMask;
        const uint32_t bytes = (length + LengthModulo - _rxCount) % LengthModulo;
        if (bytes == 0) return makeResult<size_t>(0);
        if (bytes > RxBufferBytes) {
                bmdsWarn("wlan: %u bytes queued, more than the read buffer", unsigned(bytes));
                return makeError<size_t>(Error::Full);
        }
        err = readStream(_rx, bytes);
        if (err.isError()) return makeError<size_t>(err);
        _rxCount = (_rxCount + bytes) % LengthModulo;
        return makeResult<size_t>(bytes);
}

Error HostedLink::send(Interface interface, uint8_t number, Span<const uint8_t> payload, unsigned int timeoutMs) {
        return send(interface, number, Span<const Span<const uint8_t>>(&payload, 1), timeoutMs);
}

Error HostedLink::send(Interface interface, uint8_t number, Span<const Span<const uint8_t>> pieces,
                       unsigned int timeoutMs) {
        if (!isStarted()) return Error::InvalidState;
        size_t length = 0;
        for (const Span<const uint8_t> &p : pieces) length += p.size();
        const size_t total = HeaderBytes + length;
        if (length == 0 || total > TxBufferBytes) return Error::Invalid;
        Mutex::Locker bus(_bus, WaitForever); // the transmit buffer and the slave's tokens
        // The header, then the payload; the checksum over both (its field 0 as it is summed).
        uint8_t *h = _tx;
        std::memset(h, 0, HeaderBytes);
        h[0] = uint8_t(uint8_t(interface) | number << 4);
        h[2] = uint8_t(length);
        h[3] = uint8_t(length >> 8);
        h[4] = HeaderBytes;
        h[8] = uint8_t(_txSequence);
        h[9] = uint8_t(_txSequence >> 8);
        size_t at = HeaderBytes;
        for (const Span<const uint8_t> &p : pieces) {
                if (p.size() != 0) std::memcpy(h + at, p.data(), p.size());
                at += p.size();
        }
        const uint16_t sum = checksumOf(h, total);
        h[6] = uint8_t(sum);
        h[7] = uint8_t(sum >> 8);
        // A buffer at the slave: the tokens it has handed out, less those used.
        const uint32_t needed = uint32_t((total + TxBufferBytes - 1) / TxBufferBytes);
        const int64_t  until = int64_t(System::uptimeUs()) + int64_t(timeoutMs) * 1000;
        for (;;) {
                uint32_t    tokens = 0;
                const Error err = readRegister(RegTokens, tokens);
                if (err.isError()) return err;
                const uint32_t free = ((tokens >> 16 & TokenMask) + TokenModulo - _txCount) % TokenModulo;
                if (free >= needed) break;
                if (int64_t(System::uptimeUs()) >= until) return Error::Timeout;
                Task::sleep(1);
        }
        // Whole blocks, then the rest, each transfer ending at StreamEnd.
        size_t         left = total;
        const uint8_t *from = h;
        while (left > 0) {
                const size_t    chunk = left >= BlockBytes ? left / BlockBytes * BlockBytes : left;
                const esp_err_t e = chunk >= BlockBytes ? sdmmc_io_write_blocks(_card, 1, StreamEnd - left, from, chunk)
                                                        : sdmmc_io_write_bytes(_card, 1, StreamEnd - left, from, chunk);
                if (e != ESP_OK) return Error::fromEspErr(e);
                from += chunk;
                left -= chunk;
        }
        _txCount = (_txCount + needed) % TokenModulo;
        ++_txSequence;
        return Error::Ok;
}

size_t HostedLink::parse(const uint8_t *at, size_t bytes, Frame &out) const {
        if (bytes < HeaderBytes) return 0;
        const uint16_t length = le16(at + 2), offset = le16(at + 4), checksum = le16(at + 6);
        if (length == 0 || length > MaxPayload || offset != HeaderBytes || size_t(offset) + length > bytes) {
                ++_badFrames;
                return 0;
        }
        // The checksum: every byte of header and payload, its own field counted as 0; 0 itself is a
        // slave built without them (the vendors' setting).
        const uint16_t sum = uint16_t(checksumOf(at, size_t(offset) + length) - at[6] - at[7]);
        if (checksum != 0 && sum != checksum) {
                ++_badFrames;
                return 0;
        }
        out.interface = static_cast<Interface>(at[0] & 0x0f);
        out.number = uint8_t(at[0] >> 4);
        out.flags = at[1];
        out.sequence = le16(at + 8);
        out.type = at[11];
        out.payload = Span<const uint8_t>(at + offset, length);
        return size_t(offset) + length;
}

BMDS_NAMESPACE_END
