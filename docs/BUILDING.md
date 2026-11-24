# Building BMDS

## Prerequisites

- **ESP-IDF v6.1** (currently developed against a v6.1-dev checkout at `~/esp/esp-idf`). Releases
  are built with commit `827cc6229fb01c6ecf6362b4840ef27d62d2138e` (`v6.1-dev-9279-g827cc6229fb`), unmodified:
  `git -C ~/esp/esp-idf checkout 827cc6229fb0 && git -C ~/esp/esp-idf submodule update --init --recursive
  && ~/esp/esp-idf/install.sh esp32p4` (its toolchain is GCC 16.1, `esp-16.1.0_20260609`).
- A host C++20 compiler and CMake ≥ 3.22 for host-side unit tests.
- An Olimex ESP32-P4-PC connected over its USB-C port.

## Environment Setup

In an interactive shell:

```bash
esp-env        # sources ~/esp/esp-idf/export.sh plus local helpers
esp-select     # picks a board from /dev/esp-* and sets ESPPORT
```

In a non-interactive shell (scripts, CI, tools) where the `esp-env` shell function is not defined:

```bash
. ~/esp/esp-idf/export.sh
```

## Firmware

```bash
idf.py set-target esp32p4      # first time only
idf.py build
idf.py -p "$ESPPORT" flash monitor
```

Exit the monitor with `Ctrl-]`.

### Boards

A build is for one board (`docs/boards/`), chosen when it is configured by `BMDS_BOARD`: its
directory under `components/bmds_board/boards/`. The default is the Olimex ESP32-P4-PC
(`olimex_esp32p4_pc`), built in `build/` as above. Configure another board in its own build
folder, which then keeps its own `sdkconfig`:

```bash
idf.py -B build-recovery-m5stack_tab5 -C recovery -DBMDS_BOARD=m5stack_tab5 build
idf.py -B build-tab5 -DBMDS_BOARD=m5stack_tab5 build
```

Its recovery is built in `build-recovery-<board>` (the default board's in `build-recovery`): the
main build's flash and update package take the recovery image from there (`BMDS_RECOVERY_BIN`),
so build recovery first.

The board's `sdkconfig.defaults` is layered over the repository's (then recovery's own), by
`cmake/board.cmake`; a folder configured for one board refuses another's `BMDS_BOARD`.

## Recovery Firmware and Update Packages

The recovery firmware (`recovery/`, devplan/update.md §4) is a second IDF project over the same
components, run from `ota_1`, that applies updates. Build it in `build-recovery/`:

```bash
idf.py -B build-recovery -C recovery set-target esp32p4   # first time only
cd build-recovery && build
```

The main project's `idf.py flash` writes it to `ota_1` when `build-recovery/bmds_recovery.bin`
exists (looked for at configure time: reconfigure the main build after building recovery the
first time). `reboot recovery` starts it; its plain `reboot` goes back.

`build update` (in `build/`) makes `build/bmds.bmup`, a signed update package (devplan/update.md
§2) of the firmware, the ROM and (when built) the recovery firmware. It is signed with the dev key
(`keys/dev.key`) unless `-DBMDS_UPDATE_KEY=FILE` names another, and refused if the acceptance mode
(`CONFIG_BMDS_UPDATE_KEYS_*`, keys/README.md) wouldn't take that key. To install it on a board:

```bash
tools/bmds-update root@bmds0 build/bmds.bmup           # copy, check, apply, wait, show the result
tools/bmds-update --check root@bmds0 build/bmds.bmup   # copy and check only
```

`--force` installs a package that isn't newer than what is installed (`bmds/version.h`'s number).

**A board flashed before 2026-10-14** has an older layout: a package can't change the partition
table, so flash it over USB once. To keep its settings and keys:

1. **If its partition table puts `/boot` at 0x620000**, copy it to its new place first
   (devplan/update.md §19):

   ```bash
   esptool.py -p /dev/ttyACM0 --after no_reset read_flash 0x620000 0x80000 boot.img
   esptool.py -p /dev/ttyACM0 --after no_reset write_flash 0x580000 boot.img
   ```

2. **`/boot` is now `/flash`, and the configuration lives in `/cfg`** (devplan/cfg.md): the card's
   `cfg/` when a card is in at boot, else `/flash/cfg`. Before flashing, on the board, move the
   configuration into `cfg/` and replace the two default scripts (they name `/boot`):

   ```sh
   mkdir /boot/cfg
   mv /boot/sysconf /boot/config /boot/applications /boot/ssh /boot/random-seed /boot/cfg/
   rm /boot/autoexec.sh /boot/profile     # then copy flash/cfg/autoexec.sh and profile there
   sync
   ```

   (`/boot/.defaults` lists what was installed: the `cfg/` entries go to `/boot/cfg/.defaults`,
   without the prefix; `home/...` stays.) Moving `/boot/ssh` stops new SSH logins until the
   restart; `sysconf set net/ssh/host-keys /boot/cfg/ssh` brings them back meanwhile.

3. `idf.py -B build -p /dev/ttyACM0 flash`. With a card in, the first boot copies `/flash/cfg` to
   the card's `cfg/`; after that the two are independent (`cfg` says which is in use).

## Host Unit Tests

Hardware-independent code (`bmds_core` and other pure logic) is tested on the host with doctest (vendored in `thirdparty/doctest/`, so no network access is needed). Use the `build` wrapper rather than a raw parallel build:

```bash
cmake -S tests/host -B build-host -G Ninja
cd build-host && build && ctest --output-on-failure
```

When Espressif's `riscv32-esp-elf-gcc` is found (on `PATH` after `export.sh`, or in `~/.espressif`), the host build also cross-compiles the SDK examples (`build-host/sdk-examples/`) and tests them with the loader's checks; it builds `build-host/bmds-elfcheck` either way.

## Programs (SDK)

Programs for BMDS are built with the SDK in `sdk/` (headers, startup code, linker script, CMake toolchain file); see [`sdk/README.md`](../sdk/README.md). `bmds-elfcheck program.elf` says whether the kernel will load a file, and why not.

## Configuration

`sdkconfig.defaults` is checked in, and so is each board's (`components/bmds_board/boards/<board>/sdkconfig.defaults`, layered over it); `sdkconfig` is generated and ignored. BMDS options are under **BMDS board**, **BMDS kernel**, **BMDS storage** (and others) in `idf.py menuconfig`:

- `BMDS_BOARD` selects the board definition (set by the board's defaults: choose the board with
  the `BMDS_BOARD` CMake variable above, not in menuconfig).
- `BMDS_ASSERT` and `BMDS_DEBUG_LOG` compile in asserts and `bmdsDebug()`.
- `BMDS_LOG_LINE_MAX` sets the maximum log line length.
- `BMDS_TIMEZONE` is the kernel time zone at boot, a POSIX `TZ` string (under **BMDS kernel**).
- `BMDS_SD_MAX_KHZ` caps the SD bus clock; `BMDS_SD_BOUNCE_BYTES` sizes the SD bounce buffer
  (under **BMDS storage**).
- `BMDS_UPDATE_KEYS_DEV` / `BMDS_UPDATE_KEYS_TRUSTED` choose which signing keys update packages
  are accepted with (keys/README.md); `BMDS_RECOVERY` is set by `recovery/sdkconfig.defaults`.

## Release Builds

Development builds keep diagnostics that a release build drops. There is no release
configuration yet; when there is, it sets:

- `CONFIG_COMPILER_OPTIMIZATION_CHECKS_SILENT=y`: drops the message strings of ESP-IDF's
  `ESP_RETURN_ON_*` checks (16 KB of a 320 KB image, measured in Phase 2). BMDS still logs its own
  error with the `esp_err_t`.

## Size Tracking

Resource usage is a first-class concern. Check the impact of changes with:

```bash
idf.py size
idf.py size-components
```

The baseline is recorded in `devplan/foundation.md`.

## Releases

`tools/release` makes every file a release carries, in `release/VERSION/`
(`devplan/release.md` §5): for each chip variant a flash zip (the images, `flash.json`, the
esptool command) and an update package, then the card's zip, the GPL sources and `SHA256SUMS`. It
builds in `build-release/`, from `sdkconfig.defaults` only, so a developer's own `sdkconfig` never
reaches a release.

```bash
. ~/esp/esp-idf/export.sh
tools/release --dev                     # any tree, to try it: release/0.1.0-0269544e-dirty/
tools/release                           # a clean tree at tag vX.Y.Z, with RELEASE_NOTES.md's section
tools/release --publish --repo OWNER/NAME   # and the GitHub release on the mirror (gh)
```

Packages are signed with the dev key, so anyone can make their own (`keys/README.md`).
`tools/mkinstaller local` makes the web installer for trying a build (`installer/README.md`).
