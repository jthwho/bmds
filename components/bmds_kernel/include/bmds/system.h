/**
 * @file      system.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <bmds/config.h>
#include <bmds/error.h>

BMDS_NAMESPACE_BEGIN

/** @brief Static facts about the running system. Strings live in flash. */
struct SystemInfo {
                const char *bmdsVersion;  ///< BMDS version, e.g. "0.1.0".
                const char    *buildVersion; ///< Application build version (`PROJECT_VER`: "0.1.0+72cba49a[-dirty]").
                const uint8_t *imageSha256;  ///< The running image's ELF SHA-256 (32 bytes): which build exactly.
                const char *idfVersion;   ///< ESP-IDF version.
                const char *boardName;    ///< Board name from the board definition.
                unsigned    chipRevMajor; ///< Chip revision, major.
                unsigned    chipRevMinor; ///< Chip revision, minor.
                unsigned    cores;        ///< Number of CPU cores.
                unsigned    cpuMhz;       ///< CPU clock in MHz.
};

/**
 * @brief System-wide queries and control.
 *
 * @par Thread Safety
 * Thread-safe. Not ISR-safe.
 */
class System {
        public:
                /** @brief Returns version, board and chip information. */
                static SystemInfo info();

                /** @brief The longest serial number, in bytes. */
                static constexpr size_t MaxSerialBytes = 31;

                /**
                 * @brief Returns the board's serial number, as its definition reads it
                 *        (`Board::serial`; this board's: the chip's factory MAC, 12 hex
                 *        digits; `devplan/notifications.md` §2), or "" if it has none. Read
                 *        once; thread-safe.
                 */
                static const char *serial();

                /** @brief Returns microseconds since reset. @nonblocking */
                static uint64_t uptimeUs();

                /**
                 * @brief Restarts the chip: the records kept across resets saved first
                 *        (`Kept::flush()`), then the restart hooks run. Flush consoles first.
                 */
                [[noreturn]] static void restart();

                /**
                 * @brief Leaves the system as `restart()` would, without restarting: the records
                 *        kept saved, the restart hooks run, then ESP-IDF's shutdown handlers (the
                 *        flash disk's writes, the clock, the seed). For a power-off
                 *        (devplan/power.md §2): the caller cuts the power next (or, if it can't,
                 *        restarts). Nothing should be written after it. Sync filesystems first.
                 */
                static void shutDown();

                /**
                 * @brief Run by `restart()` before the chip restarts (on its task, the others
                 *        still running): puts back hardware a restart leaves as it is (a
                 *        software restart resets the CPUs, not IO_MUX: `io/gpio`'s pins). It
                 *        must take no lock and not wait. Not run on a panic.
                 */
                using RestartHook = void (*)();

                /** @brief Restart hooks at most. */
                static constexpr size_t MaxRestartHooks = 8;

                /**
                 * @brief Adds @p hook, for the rest of the boot (ESP-IDF's own shutdown handlers are
                 *        five, and taken).
                 * @return `Ok`, or `Full` (`MaxRestartHooks`).
                 */
                static Error addRestartHook(RestartHook hook);

                /**
                 * @brief Panics with @p message: the panic's report on the console and in the
                 *        log (devplan/logging.md §9), then a reset counted as a crash. For tests.
                 */
                [[noreturn]] static void panic(const char *message);

                /** @brief Why the chip last reset: "power-on", "panic", "software (reboot)"... */
                static const char *resetReason();

                /** @brief Why the chip last reset, as a number (`resetReasonName()`; kept by `Boots`). */
                static int resetReasonCode();

                /** @brief Names reset reason @p code as `resetReason()` does ("unknown" if not one). */
                static const char *resetReasonName(int code);

                /** @brief A firmware in the flash (devplan/update.md §4). */
                enum class Firmware : uint8_t {
                        Main,     ///< The main firmware, in `ota_0`.
                        Recovery, ///< The recovery firmware, in `ota_1`: applies updates.
                };

                /** @brief Returns the firmware running. */
                static Firmware running();

                /**
                 * @brief Makes @p firmware the one the next reset starts (`otadata`), once its image
                 *        checks as the bootloader would check it (its hash, a few hundred ms).
                 * @return `Ok`; `NotExist` (no such partition); `CorruptData` (no good image there:
                 *         nothing changed); `IoError`.
                 */
                static Error setNextFirmware(Firmware firmware);
};

BMDS_NAMESPACE_END
