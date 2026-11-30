/**
 * @file      sdcard.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#include <cstring>
#include <new>
#include <utility>
#include <driver/gpio.h>
#include <driver/sdmmc_default_configs.h>
#include <driver/sdmmc_host.h>
#include <esp_memory_utils.h>
#include <sd_protocol_defs.h>
#include <sd_pwr_ctrl.h>
#include <sd_pwr_ctrl_by_on_chip_ldo.h>
#include <sdmmc_cmd.h>
#include <bmds/board.h>
#include <bmds/boardlines.h>
#include <bmds/io.h>
#include <bmds/log.h>
#include <bmds/memory.h>
#include <bmds/sdcard.h>
#include <bmds/staticobject.h>
#include <bmds/task.h>

#include "sdhostpatch.h"

extern "C" {
#include <esp_private/esp_gpio_reserve.h>
#include <esp_private/sdmmc_common.h>
}

BMDS_DEBUG(SdCard)

BMDS_NAMESPACE_BEGIN

namespace {

        static_assert(CONFIG_BMDS_SD_BOUNCE_BYTES % 512 == 0, "SD bounce buffer: a multiple of 512 bytes");

        // How long the card stays unpowered, so it really resets, and how long
        // its supply gets to come up before the first command.
        constexpr unsigned int PowerOffMs = 20;
        constexpr unsigned int PowerOnMs = 10;

        // SDHC cards stop at 32 GB; anything bigger is SDXC.
        constexpr uint64_t SdhcMaxSectors = 32ull * 1024 * 1024 * 1024 / 512;

        constinit StaticObject<SdCard> slot;

        // The slot's pads and host slot, held for good (devplan/io.md §3.2).
        constinit StaticObject<IoClaim> pins;

        Error claimPins() {
                const BoardSdCard &sd = board().sdCard;
                const IoUse        uses[] = {
                        {Io::pad(sd.clk), "SD CLK"},
                        {Io::pad(sd.cmd), "SD CMD"},
                        {Io::pad(sd.d0), "SD D0"},
                        {Io::pad(sd.d1), "SD D1"},
                        {Io::pad(sd.d2), "SD D2"},
                        {Io::pad(sd.d3), "SD D3"},
                        {Io::pad(sd.cardDetect.gpio), "card detect"},
                        {Io::pad(sd.powerOn.gpio), "card power"},
                        {Io::instance(IoKind::Sdmmc, sd.slot), "the card slot"},
                };
                IoResource blocked = NoIoResource;
                auto [claim, err] = Io::claim("sd0", uses, 0, &blocked);
                if (err.isError()) {
                        char why[96];
                        (void)Io::busyText(blocked, why, sizeof(why));
                        bmdsErr("SdCard: can't claim its pins: %s %s", err.desc(), why);
                        return err;
                }
                pins.create(std::move(claim));
                return Error();
        }

        // The ESP-IDF card state (including its copy of the host
        // configuration), in PSRAM: only tasks touch it, under the lock.
        sdmmc_card_t        *card = nullptr;
        sd_pwr_ctrl_handle_t ioSupply = nullptr;

        constexpr unsigned int LineTimeoutMs = 100; // an expander's line: its bus

        Error setPower(bool on) {
                const BoardLine &power = board().sdCard.powerOn;
                if (!power.isValid()) return Error::Ok;
                return BoardLines::set(power, on, LineTimeoutMs);
        }

        // A power cycle: it resets a card left in a failed attempt or any state but 1.8 V
        // signalling. A card left at 1.8 V (by a reset) stays there: its pull-ups on CMD and
        // D0-D3 are on the IO supply, and only about a second without power resets it, after which
        // its inrush at power-on browns the board out (devplan/storage.md §18).
        void powerCycle() {
                (void)setPower(false);
                Task::sleep(PowerOffMs);
                (void)setPower(true);
                Task::sleep(PowerOnMs);
                return;
        }

        // A UHS-I card still at 1.8 V from before a reset doesn't offer the voltage switch, yet takes
        // SDR50 (offered only at 1.8 V): the pads follow it to 1.8 V, then the timing is tuned, as
        // the switch would have done.
        esp_err_t adoptUhs() {
                if (ioSupply == nullptr) return ESP_ERR_NOT_SUPPORTED;
                esp_err_t err = sd_pwr_ctrl_set_io_voltage(ioSupply, 1800);
                if (err != ESP_OK) return err;
                card->host.io_voltage = 1.8f;
                (void)sdmmc_init_sd_driver_strength(card);
                (void)sdmmc_init_sd_current_limit(card);
                err = sdmmc_init_sd_timing_tuning(card);
                if (err == ESP_OK) card->is_uhs1 = 1;
                return err;
        }

        Error espError(esp_err_t err) {
                // Past the end of the card (a smaller card swapped in).
                if (err == ESP_ERR_INVALID_SIZE) return Error::OutOfRange;
                return Error::fromEspErr(err);
        }

        // The modes tried, fastest first (devplan/storage.md §18): UHS-I's clocks as configured,
        // then high speed (0: CONFIG_BMDS_SD_MAX_KHZ at 3.3 V).
        constexpr int Modes[] = {
#if CONFIG_BMDS_SD_UHS_SDR104
                SDMMC_FREQ_SDR104,
#endif
#if CONFIG_BMDS_SD_UHS_SDR104 || CONFIG_BMDS_SD_UHS_SDR50
                SDMMC_FREQ_SDR50,
#endif
                0,
        };

        sdmmc_host_t hostConfig(int uhsKhz) {
                const BoardSdCard &sd = board().sdCard;
                sdmmc_host_t       host = SDMMC_HOST_DEFAULT();
                host.slot = sd.slot;
                host.max_freq_khz = uhsKhz != 0 ? uhsKhz : CONFIG_BMDS_SD_MAX_KHZ;
                // DDR (DDR50) isn't used: SDR50 is faster on the same pads.
                host.flags &= ~SDMMC_HOST_FLAG_DDR;
                host.io_voltage = static_cast<float>(sd.ioLdoMv) / 1000.0f;
                host.pwr_ctrl_handle = ioSupply;
                return host;
        }

        // The SDMMC host and slot, brought up for each card and taken down
        // after it: once a card has been set up, IDF's slot keeps its bus
        // width (and the D3 handling that puts a new card into SD mode)
        // for good, so only a fresh slot can identify the next card. Only
        // the card's slot: the controller is shared with the other slot's
        // device (the Tab5's Wi-Fi, devplan/tab5.md §3.8). IDF counts the
        // slots: its host init finds a controller already made, and the
        // last slot removed deletes it.
        bool hostRunning = false;

        esp_err_t startHost(bool uhs) {
                const BoardSdCard &sd = board().sdCard;
                SdHostPatch::forget();
                esp_err_t err = sdmmc_host_init();
                if (err != ESP_OK) return err;
                sdmmc_slot_config_t config = {};
                config.clk = static_cast<gpio_num_t>(sd.clk);
                config.cmd = static_cast<gpio_num_t>(sd.cmd);
                config.d0 = static_cast<gpio_num_t>(sd.d0);
                config.d1 = static_cast<gpio_num_t>(sd.d1);
                config.d2 = static_cast<gpio_num_t>(sd.d2);
                config.d3 = static_cast<gpio_num_t>(sd.d3);
                config.d4 = config.d5 = config.d6 = config.d7 = GPIO_NUM_NC;
                // Card detect is ours (an interrupt); there is no write protect.
                config.cd = SDMMC_SLOT_NO_CD;
                config.wp = SDMMC_SLOT_NO_WP;
                config.width = sd.busWidth;
                if (uhs) config.flags |= SDMMC_SLOT_FLAG_UHS1;
                // Failed, the controller is left as it is (sdmmc_host_deinit() would take the other
                // slot down too); made for this slot alone, the next card's init uses it again.
                err = sdmmc_host_init_slot(sd.slot, &config);
                if (err != ESP_OK) return err;
                hostRunning = true;
                return ESP_OK;
        }

        void stopHost() {
                if (!hostRunning) return;
                // Removing the last slot deletes the controller too.
                (void)sdmmc_host_deinit_slot(board().sdCard.slot);
                // IDF's slot init reserves D3 (driven high for SD mode) and its removal leaves it
                // reserved: the next init warned of a conflict on it.
                if (board().sdCard.d3 != NoGpio) (void)esp_gpio_revoke(BIT64(board().sdCard.d3));
                SdHostPatch::forget();
                hostRunning = false;
                return;
        }

        Error initGpio(gpio_isr_t detectIsr, SdCard &c) {
                const BoardSdCard &sd = board().sdCard;
                // On, as the card is by default: the level is set before the line is driven, so it
                // stays on without a glitch.
                if (const Error err = setPower(true); err.isError()) return err;
                // The switch's interrupt: only an SoC GPIO has one (an expander's is read). Known at
                // compile time: a board without one doesn't build this.
                if constexpr (!board().sdCard.cardDetect.isGpio()) {
                        (void)detectIsr;
                        (void)c;
                        return Error();
                } else {
                        // The pull-up is on the board (powered by the IO supply).
                        gpio_config_t detect = {};
                        detect.pin_bit_mask = 1ull << sd.cardDetect.gpio;
                        detect.mode = GPIO_MODE_INPUT;
                        detect.intr_type = GPIO_INTR_ANYEDGE;
                        esp_err_t err = gpio_config(&detect);
                        // Shared with any other GPIO interrupt user; already there is fine.
                        if (err == ESP_OK) err = gpio_install_isr_service(0);
                        if (err == ESP_ERR_INVALID_STATE) err = ESP_OK;
                        if (err == ESP_OK)
                                err = gpio_isr_handler_add(static_cast<gpio_num_t>(sd.cardDetect.gpio), detectIsr, &c);
                        return Error::fromEspErr(err);
                }
        }

} // namespace

SdCard::SdCard(uint8_t *bounce) : _detect(1, 0), _bounce(bounce) {}

Error SdCard::init() {
        const BoardSdCard &sd = board().sdCard;
        if (sd.busWidth == 0) return Error::NotSupported;

        auto *bounce = static_cast<uint8_t *>(Memory::alloc(MemSpace::PsramDma, CONFIG_BMDS_SD_BOUNCE_BYTES));
        card = static_cast<sdmmc_card_t *>(Memory::alloc(MemSpace::Psram, sizeof(sdmmc_card_t)));
        if (bounce == nullptr || card == nullptr) {
                Memory::free(bounce);
                Memory::free(card);
                card = nullptr;
                return Error::NoMem;
        }
        std::memset(card, 0, sizeof(*card));
        SdCard &c = slot.create(bounce);
        if (Error err = claimPins(); err.isError()) return err;

        // The IO supply first: the card-detect pull-up hangs off it.
        if (sd.ioLdo != NoLdo) {
                const sd_pwr_ctrl_ldo_config_t ldo = {.ldo_chan_id = sd.ioLdo};
                const esp_err_t                err = sd_pwr_ctrl_new_on_chip_ldo(&ldo, &ioSupply);
                if (err != ESP_OK) {
                        bmdsErr("SdCard: IO supply (LDO %d) failed: %s", sd.ioLdo, Error::fromEspErr(err).desc());
                        return Error::fromEspErr(err);
                }
        }
        Error err = initGpio(detectIsr, c);
        if (err.isError()) {
                bmdsErr("SdCard: GPIO setup failed: %s", err.desc());
                return err;
        }
        err = SdHostPatch::init(sd.d0 == NoGpio ? -1 : static_cast<int>(sd.d0));
        if (err.isError()) bmdsWarn("SdCard: D0's interrupt failed (%s): waits for writes poll", err.desc());

        bmdsDebug("SdCard(%p): slot %u, %u-bit, card %s", &c, sd.slot, sd.busWidth,
                  c.isInserted() ? "inserted" : "not inserted");
        return Error();
}

SdCard &SdCard::instance() {
        return *slot;
}

void SdCard::detectIsr(void *arg) {
        static_cast<SdCard *>(arg)->_detect.releaseFromIsr();
        return;
}

bool SdCard::isInserted() const {
        const BoardLine &detect = board().sdCard.cardDetect;
        // No switch: a card until one fails to start or stops answering (`rescan()` looks again).
        if (!detect.isValid()) return !_gone.load(std::memory_order_acquire);
        auto [in, err] = BoardLines::isAsserted(detect, LineTimeoutMs);
        return err.isError() || in; // unreadable: as if there were a card
}

Error SdCard::waitForDetectChange(unsigned int timeoutMs) {
        return _detect.acquire(timeoutMs);
}

void SdCard::rescan() {
        _gone.store(false, std::memory_order_release);
        _detect.release(); // as a switch's edge: the storage service looks
        return;
}

// After a failed request on a board without a card-detect switch: a card that doesn't answer its
// status (CMD13) is taken as pulled out, and the storage service unmounts it. Under _lock.
bool SdCard::lostWithoutSwitch() {
        if (board().sdCard.cardDetect.isValid() || !isAttached()) return false;
        if (sdmmc_get_status(card) == ESP_OK) return false;
        _gone.store(true, std::memory_order_release);
        _detect.release();
        return true;
}

Error SdCard::attach() {
        Mutex::Locker lock(_lock, WaitForever);
        _attached.store(false, std::memory_order_release);
        if (!isInserted()) return Error::NoMedia;

        // The fastest mode the card takes. UHS-I needs an IO supply that switches. An attempt counts
        // only at its own clock: ESP-IDF settles for the default speed when a mode is refused.
        esp_err_t err = ESP_OK;
        for (const int khz : Modes) {
                if (khz != 0 && (board().sdCard.ioLdo == NoLdo || !board().sdCard.uhs)) continue;
                stopHost();
                powerCycle();
                err = startHost(khz != 0);
                if (err != ESP_OK) {
                        (void)setPower(false);
                        bmdsErr("SdCard: SDMMC host setup failed: %s", Error::fromEspErr(err).desc());
                        return Error::fromEspErr(err);
                }
                const sdmmc_host_t host = hostConfig(khz);
                err = sdmmc_card_init(&host, card);
                if (err == ESP_OK && khz != 0) {
                        if (card->max_freq_khz < khz) {
                                err = ESP_ERR_NOT_SUPPORTED; // not this mode (or no UHS-I at all)
                        } else if (!card->is_uhs1) {
                                err = adoptUhs(); // the mode without the switch: left at 1.8 V
                        }
                }
                if (err == ESP_OK) break;
                stopHost();
                (void)setPower(false);
                // Pulled out while it was being set up.
                if (!isInserted()) return Error::NoMedia;
                // No switch, and no answer at all: an empty slot as far as anyone can tell (sd
                // rescan looks again).
                if (!board().sdCard.cardDetect.isValid() && err == ESP_ERR_TIMEOUT && khz == 0) {
                        _gone.store(true, std::memory_order_release);
                        return Error::NoMedia;
                }
                bmdsDebug("SdCard: %d kHz: %s", khz != 0 ? khz : CONFIG_BMDS_SD_MAX_KHZ, Error::fromEspErr(err).desc());
        }
        if (err != ESP_OK) return Error::fromEspErr(err);
        _attached.store(true, std::memory_order_release);
        return Error();
}

void SdCard::cancelTransfer() {
        if (isAttached()) SdHostPatch::cancel(board().sdCard.slot);
        return;
}

void SdCard::detach() {
        Mutex::Locker lock(_lock, WaitForever);
        _attached.store(false, std::memory_order_release);
        stopHost();
        (void)setPower(false);
        // Back to 3.3 V from UHS-I's 1.8 V: the card detect's pull-up is on this supply.
        if (ioSupply != nullptr) (void)sd_pwr_ctrl_set_io_voltage(ioSupply, board().sdCard.ioLdoMv);
        return;
}

SdCard::Info SdCard::info() const {
        Mutex::Locker lock(_lock, WaitForever);
        Info          info;
        if (!isAttached()) return info;
        info.attached = true;
        if (card->is_mmc) {
                info.type = Type::Mmc;
        } else if (!card->is_mem) {
                info.type = Type::Other;
        } else if ((card->ocr & SD_OCR_SDHC_CAP) == 0) {
                info.type = Type::Sdsc;
        } else {
                info.type = static_cast<uint64_t>(card->csd.capacity) > SdhcMaxSectors ? Type::Sdxc : Type::Sdhc;
        }
        static_assert(sizeof(info.name) == sizeof(card->cid.name));
        std::memcpy(info.name, card->cid.name, sizeof(info.name));
        info.name[sizeof(info.name) - 1] = '\0';
        info.manufacturerId = static_cast<uint8_t>(card->cid.mfg_id);
        info.oemId = static_cast<uint16_t>(card->cid.oem_id);
        info.revision = static_cast<uint8_t>(card->cid.revision);
        info.serial = static_cast<uint32_t>(card->cid.serial);
        // SD: years since 2000 in the high bits, the month in the low four.
        info.year = static_cast<uint16_t>(2000 + (card->cid.date >> 4));
        info.month = static_cast<uint8_t>(card->cid.date & 0xf);
        info.sectorCount = static_cast<uint64_t>(card->csd.capacity);
        info.sectorSize = static_cast<uint32_t>(card->csd.sector_size);
        info.clockKhz = static_cast<uint32_t>(card->real_freq_khz);
        info.busWidth = static_cast<uint8_t>(1u << card->log_bus_width);
        info.uhs = card->is_uhs1 != 0;
        return info;
}

uint32_t SdCard::sectorSize() const {
        return 512; // The SD block length; also what sdmmc reports for every card it accepts.
}

uint64_t SdCard::sectorCount() const {
        if (!isAttached()) return 0;
        Mutex::Locker lock(_lock, WaitForever);
        return isAttached() ? static_cast<uint64_t>(card->csd.capacity) : 0;
}

uint32_t SdCard::eraseBlockSectors() const {
        Mutex::Locker lock(_lock, WaitForever);
        // The SD allocation unit (from the SD status register), in sectors.
        if (!isAttached() || card->ssr.alloc_unit_kb == 0) return 1;
        return card->ssr.alloc_unit_kb * 2;
}

bool SdCard::isPresent() const {
        return isAttached() && isInserted();
}

Error SdCard::checkAttached() const {
        return isAttached() && isInserted() ? Error() : Error::NoMedia;
}

Error SdCard::sync() {
        // Writes are on the card when they return: sdmmc waits for the card
        // to finish programming.
        Mutex::Locker lock(_lock, WaitForever);
        return checkAttached();
}

Error SdCard::trim(uint64_t first, uint64_t count) {
        Mutex::Locker lock(_lock, WaitForever);
        Error         err = checkAttached();
        if (err.isError()) return err;
        const uint64_t total = static_cast<uint64_t>(card->csd.capacity);
        if (count == 0 || first >= total || count > total - first) return Error::OutOfRange;
        // Only discard, which is quick; a full erase can take seconds.
        if (sdmmc_can_discard(card) != ESP_OK) return Error::NotSupported;
        err = espError(
                sdmmc_erase_sectors(card, static_cast<size_t>(first), static_cast<size_t>(count), SDMMC_DISCARD_ARG));
        if (err.isError() && (!isInserted() || lostWithoutSwitch())) return Error::NoMedia;
        return err;
}

Error SdCard::readSectors(uint64_t sector, WritableByteSpan buf) {
        return transfer(sector, buf.data(), buf.size(), false);
}

Error SdCard::writeSectors(uint64_t sector, ByteSpan data) {
        // sdmmc takes a const source; the shared path needs a mutable one.
        return transfer(sector, const_cast<uint8_t *>(data.data()), data.size(), true);
}

Error SdCard::transfer(uint64_t sector, uint8_t *buf, size_t bytes, bool write) {
        Mutex::Locker lock(_lock, WaitForever);
        Error         err = checkAttached();
        if (err.isError()) return err;
        const size_t sectorBytes = card->csd.sector_size;
        if (sector > SIZE_MAX) return Error::OutOfRange;
        const size_t first = static_cast<size_t>(sector);
        const size_t count = bytes / sectorBytes;

        esp_err_t espErr = ESP_OK;
        // Straight to DMA if the host can reach the buffer.
        // Window addresses (large blocks, programs' pages) aren't PSRAM to IDF, so its check asks
        // only internal RAM's alignment of them: the L2's line is asked here.
        const bool window = !esp_ptr_dma_capable(buf) && Memory::isExternal(buf, bytes) && !esp_ptr_external_ram(buf);
        const bool lineAligned = (reinterpret_cast<uintptr_t>(buf) | bytes) % Memory::DmaAlign == 0;
        if ((esp_ptr_dma_capable(buf) || Memory::isExternal(buf, bytes)) && (!window || lineAligned) &&
            card->host.check_buffer_alignment(card->host.slot, buf, bytes)) {
                espErr = write ? sdmmc_write_sectors(card, buf, first, count)
                               : sdmmc_read_sectors(card, buf, first, count);
        } else {
                const size_t chunkSectors = CONFIG_BMDS_SD_BOUNCE_BYTES / sectorBytes;
                for (size_t done = 0; done < count && espErr == ESP_OK;) {
                        if (done > 0 && !isInserted()) break; // pulled out part-way: NoMedia below
                        const size_t n = count - done < chunkSectors ? count - done : chunkSectors;
                        uint8_t     *at = buf + done * sectorBytes;
                        if (write) {
                                std::memcpy(_bounce, at, n * sectorBytes);
                                espErr = sdmmc_write_sectors(card, _bounce, first + done, n);
                        } else {
                                espErr = sdmmc_read_sectors(card, _bounce, first + done, n);
                                if (espErr == ESP_OK) std::memcpy(at, _bounce, n * sectorBytes);
                        }
                        done += n;
                }
        }
        if (espErr == ESP_OK) return Error();
        if (!isInserted() || lostWithoutSwitch()) return Error::NoMedia;
        bmdsDebug("SdCard(%p): %s %u+%u failed: %s", this, write ? "write" : "read", static_cast<unsigned>(first),
                  static_cast<unsigned>(count), espError(espErr).desc());
        return espError(espErr);
}

BMDS_NAMESPACE_END
