/**
 * @file      update.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstdint>
#include <bmds/config.h>
#include <bmds/error.h>
#include <bmds/string.h>
#include <bmds/stringview.h>
#include <bmds/updatepackage.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief Updates (devplan/update.md): checking a package (`.bmup`) on the card and applying it.
 *
 * The main firmware checks a package, writes its recovery firmware to `ota_1` if that differs,
 * leaves the intent on /flash and starts recovery; the recovery firmware writes `ota_0` and `rom`,
 * checks what it wrote, leaves the result on /flash and starts the main firmware again. A reset at
 * any point leaves the intent, and recovery starts over (sections already written match, and are
 * skipped).
 *
 * Flash is erased and written on a thread of its own with an internal stack
 * (`Thread::runOnInternalStack()`), so these may be called from any task.
 *
 * @par Thread Safety
 * One check or apply at a time (a second waits for the first).
 */
namespace Update {

        /** @brief Where the intent and the result are kept. */
        inline constexpr const char *IntentPath = "/flash/update/intent";
        inline constexpr const char *ResultPath = "/flash/update/result"; ///< See `IntentPath`.

        /**
         * @brief Left by a power-off just before the power is cut (devplan/power.md §2): the next
         *        start isn't a crash, whatever its reset says (a cut on USB power comes back as a
         *        watchdog reset with the RTC's count lost). `watch()` removes it.
         */
        inline constexpr const char *PowerOffPath = "/flash/update/poweroff";

        /** @brief `Observer::finished`'s failure when recovery runs because the main firmware didn't start. */
        inline constexpr const char *SystemDidntStart = "the system didn't start";
        /** @brief As `SystemDidntStart`, when the main firmware started recovery after crashing again and again. */
        inline constexpr const char *SystemKeptRestarting = "the system kept restarting";

        /** @brief Crashes in a row (resets by a panic or a watchdog) before the main firmware starts recovery. */
        inline constexpr uint32_t RestartLimit = 3;

        /** @brief What a section's bytes are, against what is in its partition. */
        enum class Flashed : uint8_t {
                Unknown, ///< Not compared (not a type this firmware writes, or the check stopped first).
                Same,    ///< Its partition holds these bytes already: it isn't written.
                Differs, ///< It would be written.
        };

        /** @brief What an update is doing, for progress. */
        enum class Stage : uint8_t {
                Checking,        ///< Reading the package and hashing it, and what is flashed.
                WritingRecovery, ///< Writing `ota_1` (the main firmware does this).
                WritingFirmware, ///< Writing `ota_0` (recovery).
                WritingRom,      ///< Writing `rom` (recovery).
                WritingBootloader, ///< Writing the bootloader (recovery; only when confirmed).
                WritingCoprocessor, ///< Writing the Wi-Fi coprocessor's firmware (the main firmware).
        };

        /** @brief Returns the stage in English ("Writing the system"). */
        const char *stageText(Stage stage);

        /** @brief Called as work goes on: @p done of @p total bytes of @p stage. */
        using Progress = void (*)(void *arg, Stage stage, uint64_t done, uint64_t total);

        /** @brief What a check found. */
        struct Report {
                        UpdatePackage::Package package;
                        /** The first problem, in English, or null when the package is good. */
                        const char *problem = nullptr;
                        bool        devKey = false; ///< Signed by the dev key (not a trusted key).
                        /** The package's version against the main firmware's in `ota_0`. */
                        int order = 0;
                        /** `ota_0`'s version text (its app description), "" if none. */
                        char    mainVersion[33] = {};
                        Flashed flashed[UpdatePackage::MaxSections] = {};
                        uint8_t headHash[32] = {}; ///< BLAKE2s of the signed head: what the intent names.

                        /** @brief The package carries a bootloader that differs from the flashed one. */
                        bool hasNewBootloader() const;
        };

        /**
         * @brief Checks the package at @p path (devplan/update.md §2): its signature against the
         *        accepted keys, its board and chip revision, each section's size and hash and
         *        what its image starts with, and how each compares with what is flashed.
         * @return `Ok` with a good package; `CorruptData` with one that isn't (`out.problem` says
         *         why); or why it couldn't be read (`NotExist`, `IoError`, `NoMem`...).
         * @blocking
         */
        Error check(StringView path, Report &out, Progress progress, void *arg);

        /**
         * @brief Checks a package's head alone (`update fetch --check`, devplan/update.md §17): @p head
         *        holds its first bytes (at least its head), @p fileBytes its size. The signature, the
         *        board, the chip revision and the version against the main firmware's; not the
         *        sections, which aren't there.
         * @return As `check()`.
         * @blocking
         */
        Error checkHead(Span<const uint8_t> head, uint64_t fileBytes, Report &out);

        /**
         * @brief Applies the package at @p path. In the main firmware: checks it, writes its recovery
         *        firmware to `ota_1` if that differs, leaves the intent on /flash and makes
         *        recovery the next firmware: the caller restarts. In recovery: applies it at once
         *        (the caller restarts). Unless @p force, a package that isn't newer than `ota_0`'s
         *        firmware is refused (`InvalidState`), except one of the same version whose only
         *        news is a bootloader @p bootloader confirms.
         *
         * A bootloader the package carries is written only with @p bootloader, the user's
         * confirmation (devplan/update.md §20): recovery writes it last, and if it doesn't read back
         * right, recovery stays rather than restarting into a board that wouldn't start.
         * @return `Ok`; `Exists` when it is all flashed already, or all but a bootloader not
         *         confirmed (nothing to do, no restart: `out.hasNewBootloader()` tells which);
         *         `InvalidState`; or as `check()`.
         * @blocking
         */
        Error apply(StringView path, bool force, bool bootloader, Report &out, Progress progress, void *arg);

        /**
         * @brief The update left on /flash: the intent's package (empty if none), and the last
         *        result's lines ("" if none).
         */
        struct Status {
                        String pending;
                        String result;
                        char   mainVersion[33] = {};     ///< `ota_0`'s firmware's version ("" if none).
                        char   recoveryVersion[33] = {}; ///< `ota_1`'s ("" if none).
        };

        /**
         * @brief Who watches recovery apply an update (recovery's screen): called from the
         *        update's job, so quickly and without blocking. Any may be null.
         */
        struct Observer {
                        /** The package checked good: writing starts (@p report's package is known). */
                        void (*started)(void *arg, const Report &report) = nullptr;
                        /** As `Progress`. */
                        void (*progress)(void *arg, Stage stage, uint64_t done, uint64_t total) = nullptr;
                        /**
                         * It ended: @p failure is null when it was applied, else why not; @p restarting
                         * is false when recovery stays (the main firmware doesn't check).
                         */
                        void (*finished)(void *arg, const Report &report, const char *failure,
                                         bool restarting) = nullptr;
                        void *arg = nullptr;
        };

        /** @brief Sets the observer (outliving its use; null: none). Once, at boot. */
        void setObserver(const Observer *observer);

        /** @brief Reads the intent and the result from /flash. @blocking */
        Error status(Status &out);

        /**
         * @brief Boot stage. The main firmware logs the result of an update just applied, and
         *        reports one recovery never ran (its intent still there: the new recovery didn't
         *        start, and the bootloader came back). Recovery confirms itself (`confirm()`), says
         *        so on its screen when it runs because the main firmware didn't start, and applies
         *        the intent, if any, on a thread of its own once the card is mounted, then restarts.
         */
        Error init();

        /**
         * @brief Boot stage, as early as /flash is there (devplan/update.md §17). The main firmware
         *        counts the crashes in a row (a panic's or a watchdog's reset; any other reset, or
         *        running a minute after `confirm()`, clears the count) and at `RestartLimit` starts
         *        recovery, which says "The system kept restarting"; and starts recovery when Esc is
         *        held as a keyboard is attached in the first 10 s after reset. Recovery: nothing.
         */
        Error watch();

        /**
         * @brief The running firmware is healthy: a firmware just switched to boots on probation
         *        (IDF's app rollback), and one that resets before this is abandoned for the other.
         *        The main firmware's last boot stage; recovery's `init()`.
         */
        Error confirm();

        /**
         * @brief Writes the Wi-Fi coprocessor's firmware from the package at @p path into the
         *        coprocessor (devplan/update.md §22): the package checked as `check()` does, then its
         *        coprocessor section streamed to `WifiDevice::updateFirmware()`, its hash checked as
         *        it goes (a mismatch stops it before the coprocessor switches to it).
         * @return `Ok`; `NotSupported` (no hosted Wi-Fi); `NotExist` (the package carries none:
         *         `out.problem`); or as `check()` and `WifiDevice::updateFirmware()`.
         * @blocking Tens of seconds.
         */
        Error installCoprocessor(StringView path, Report &out, Progress progress, void *arg);

        /**
         * @brief Boot stage after Wi-Fi's (main firmware): the coprocessor's firmware from the update
         *        just applied written into it (a thread), and a notification at each boot whose
         *        coprocessor runs a version other than the firmware's (`WifiDevice::expectedFirmware()`).
         */
        Error coprocessor();

} // namespace Update

BMDS_NAMESPACE_END
