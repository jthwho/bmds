# Roadmap

Phases are ordered so that each one makes the next faster to build. Each phase gets its own devplan document(s) before implementation starts. Check items off as they land.

## Phase 0 — Foundation

Plan: [`foundation.md`](foundation.md). Complete; verified on hardware.

- [x] ESP-IDF project skeleton (`CMakeLists.txt`, `main/`, `sdkconfig.defaults`, `partitions.csv`), builds for `esp32p4`.
- [x] Compiler flags: C++20, `-fno-exceptions`, `-fno-rtti`, warnings-as-errors for BMDS components.
- [x] `bmds_core` skeleton: `config.h`, namespace macros, `Error`, `Result<T>`, `StringView`, `Span`.
- [x] Host test harness (doctest, plain CMake) running `bmds_core` tests.
- [x] `bmds_board`: Olimex ESP32-P4-PC board definition from the schematic; `MemSpace` mapping. Fill in `docs/boards/olimex-esp32p4-pc.md`.
- [x] Logging macros (`bmdsDebug/Info/Warn/Err`, per-module debug registration).
- [x] Boot sequence: `app_main()` → BMDS init stages, with boot timing and memory usage report.
- [x] Baseline size report recorded (RAM/IRAM/flash) for future comparison.

## Phase 1 — Serial Shell

Plan: [`shell.md`](shell.md). Complete; verified on hardware.

- [x] Console abstraction (a terminal endpoint: read/write bytes, size, capabilities).
- [x] Serial console on USB-Serial/JTAG.
- [x] Line editor: editing keys, history. (Completion is deferred to Phase 2, when there are paths to complete.)
- [x] Shell core: command registration (rodata table), argument parsing, exit codes.
- [x] Built-ins: `help`, `version`, `uptime`, `mem` (per-MemSpace usage; `mem mark` and `mem new`: the heap blocks in use now that weren't at the mark, with their sizes and first bytes, for finding leaks), `tasks`, `log` (levels/modules), `reboot`.
- [x] Log history (`log show`), since a USB serial port misses the boot messages.

## Phase 1b — Shell Language, Standard I/O, Terminal Model

Plans: [`shell-language.md`](shell-language.md), [`terminal.md`](terminal.md). Done.

- [x] `String`, `List<T>` and an arena allocator in `bmds_core`.
- [x] Standard I/O: `Stream`, refcounted fd tables, pipes, memory/null streams; Ctrl-C interrupts.
- [x] Commands use stdin/stdout/stderr; pipelines (concurrent stages, workers with PSRAM stacks); fd redirection.
- [x] Shell language (bash subset): lexer, parser, executor; variables, expansion, `$(…)`, `$((…))`, `if`/`while`/`until`/`for`/`case`, functions, language built-ins, `printf`/`read`/`type`/`command`, `set -x`, `PS1`/`PS2`, completion. (`source` and path completion need storage: Phase 2.)
- [x] Terminal model: 24-bit color, SGR with depth downgrade, VT parser, UTF-8, `term` built-in, colored prompt and log levels.

## Phase 2 — Storage

Plans: [`storage.md`](storage.md), [`time.md`](time.md). Complete; verified on hardware.

- [x] SD card driver (SDMMC host), card detect, hot-plug handling; `BlockDevice`; `sd` command.
- [x] System clock (Linux-style: software clock, set/slewed/disciplined by sources, survives resets), time zones, `date`, `clock`.
- [x] Filesystem (FatFs with exFAT, vendored) and VFS: numbered block devices and partitions (`/dev/sd0p0`), run-time mount table with automatic mounting (`/sd0/p0`), `mount`/`umount`, `/dev` nodes, files as streams; host tests on a RAM disk.
- [x] Shell: `ls`, `cd`, `pwd`, `cat`, `cp`, `mv`, `rm`, `mkdir`, `rmdir`, `touch`, `df`, `hexdump`, `mkfs`.
- [x] Shell: file redirection, globbing, tilde, file tests, `source`/`sh`, `/sd0/p0/autoexec.sh`, path completion.
- [x] File transfer over serial: YMODEM `rz`/`sz` (works with picocom/minicom/tio through `lrzsz`).

## Phase 3 — Programs

- [x] Design: syscall mechanism, executable format, memory layout (`docs/ABI.md` open questions resolved).
- [x] Userspace SDK: C headers, startup code, linker script, host build (CMake toolchain file; `bmds-cc` for other build systems).
- [x] Loader: load from SD, relocate, run, return exit code; clean up on exit.
- [x] Syscall table v1: fd-based I/O (stdin/stdout/stderr, `read/write/close/dup2/isatty`), terminal info/modes, file I/O, memory, time, exit, args, environment.
- [x] ABI lock tests.
- [x] Shell: run programs by name, `PATH`-like search; `#!` and `.sh` scripts launched by content; kill on a second Ctrl-C.
- [x] Push-and-run over serial (host tool sends a program, device runs it — no reflash): `tools/bmds-run`, into `/tmp` (a tmpfs since 2026-10-12, `storage.md` §15; the RAM disk `/ram0/p0` before); compatibility corpus `tests/compat/v1` (`tools/bmds-compat`).
- [x] The SDK on static musl (`devplan/programs.md` §12, step 7): vendored musl, the Linux system call layer, file identity, `ftruncate`; BusyBox builds and runs.
- [x] Emulated symbolic links on FAT/exFAT, Cygwin's format (`storage.md` §4: `symlink`, `readlink`, `lstat`); `ln -s`.
- [x] Terminal size learned from a serial terminal (`ESC [ 18 t`, the answer taken out of the input; `terminal.md`), `COLUMNS`/`LINES`, `TIOCGWINSZ`; `clear`, `reset`.
- [x] Distribution structure (`devplan/distribution.md`): `dist/` recipes, `tools/bmds-dist` build and install; BusyBox 1.37 (115 applets as links).
- [x] USB serial console: input bytes lost under two-way traffic. ESP-IDF's ESP32-P4 TX FIFO write is a read-modify-write that pops an RX byte (`shell.md`).
- [x] Storage: a sector cache for directories and the FAT under FatFs (`storage.md` §3): `ls -l` of BusyBox's `bin` 2.36 → 0.30 s.
- [x] POSIX completion (§12, step 8+): process creation (`vfork`/`posix_spawn`, `waitpid`, `pipe`), signals, `termios`, `poll`. Yardstick: BusyBox no-MMU (shells included) runs. A shared runtime only if measurements ask for it.
  - [x] 8a: processes, `vfork`/`exec`/`posix_spawn`, `waitpid`, `pipe`, close-on-exec (`programs.md` §13); `hush` runs programs and pipelines.
  - [x] 8b: `/bin/sh` (the shell as a process) and `#!` scripts in `exec`; `system`, `popen`.
  - [x] 8c: BusyBox with `xargs`, `find -exec`, `time`, `nohup` (116 applets as links).
  - [x] 9a: signals in the kernel (`programs.md` §15): `kill`, handlers and masks, Ctrl-C as `SIGINT`, `SIGPIPE`, `SIGCHLD`.
  - [x] 9b: `SIGWINCH`; BusyBox with `kill`, `timeout`, `watch` (119 applets as links).
  - [x] 10a: `poll` in the kernel (`programs.md` §16): stream readiness, `io_poll`; `poll`, `ppoll`, `select`, `pselect`.
  - [x] 10b: `termios`: `ECHO`, `ICRNL`, `VMIN`/`VTIME`, `O_NONBLOCK`; BusyBox `vi`, `less`, `hush` `read -t`/`-n`/`-s`.
- [x] Processes, threads and jobs (`processes.md`): a process is one or more threads; every shell and program is one; process groups, the console's foreground group; `&`, `jobs`, `fg`, `bg`, `wait`, Ctrl-Z; `ps`.
  - [x] 1: processes own threads; `ps`, `ps -T`, `kill` any pid.
  - [x] 2: process groups, sessions, the foreground group and the console's signals (Ctrl-C, Ctrl-\, `SIGWINCH`, hangup); shells are processes: pid 1 is the serial shell (`/bin/sh -l`), the terminal's shell is its child (`/bin/sh -i`).
  - [x] 3: `&` and the job table: `jobs`, `wait`, `kill %N`, `disown`, `$!`; background subshells are processes.
  - [x] 4: stopping and continuing: Ctrl-Z, `fg`, `bg`, `SIGTTIN`, `WUNTRACED`.
  - [x] 5: program threads: pthreads through musl (slots 53-57: thread start/exit/kill/clear, futex), signals per thread.
  - [x] 6: real-time threads (§3.12): `SCHED_FIFO`/`SCHED_RR` per thread (slot 113, `sched`), a band of kernel priorities under the drivers, Linux's 95 % budget, precise sleeps for them on a GPTimer; `sched_yield`, `sched_getaffinity`, `sched_getcpu`.
- [x] Shared program images and an image cache (`programs.md` §14): `exec` from memory (phase (a), 2026-10-06); code pages shared between instances through the MMU (phase (b), 2026-10-19: BusyBox 653 → 264 KB a further instance, ten `busybox true` 0.22 → 0.13 s). The link gathers what the loader patches at the image's end (phase (c), 2026-10-19: BusyBox 6 → 8 of 9 pages shared, ~287 → ~156 KB a further instance, a launch 11-12 → 8.5 ms).
- [x] Program faults end the program, not the system (`programs.md` §21, 2026-11-13): a crash in a loaded program's own code (a bad pointer, an illegal instruction, `ebreak`, a stack overflow the hardware guard catches) ends its process as killed by `SIGSEGV`/`SIGILL`/`SIGTRAP` (139/132/133) with one log line, instead of a panic and a reboot; 1 KB below every program stack takes the guard's late overrun; program stacks are at least 12 KB (system calls measured to 7.3 KB, `CONFIG_BMDS_STACK_PROBE`). Faults in kernel code (a bad pointer handed to a system call included) still panic. Later: `EFAULT` for bad pointers at the slot boundary; the shell's words for a killed foreground command.
- [x] Memory protection: programs in U-mode (`protection.md`, planned 2026-11-14, the user's request): BMDS sets the PMP and PMA (bootloader region protection off), a trap entry in front of IDF's vectors with a kernel stack per program thread, the same slot table as `ecall` stubs, a program's memory in one window range, pointers checked at the slot boundary (`EFAULT`). U-mode, FPU/PIE/loops in U, MPRV and the APM measured on the board (`docs/platforms/esp32p4.md` §5a). Step 1 done (§12): BMDS sets the PMA (the kernel's W^X) and leaves the PMP free on both cores; the bootloader through the Updater, confirmed (`update.md` §20), the firmware on either bootloader; tried on the board without a cable. Step 2 done (§13): the trap entry in front of IDF's vectors (a t0 check, the table in IRAM's code), tried with the faults, the compat corpus and a network soak; no measurable cost. Step 3 done (§14, off by default: `programs/protect`): programs in U-mode with
kernel stacks, the stub page, `ecall` dispatch and faults from U; PSRAM granted whole until step 4;
the CLIC's one-`mret`-per-trap rule found the hard way; the compat corpus passes in U-mode, a system
call +0.9 µs. Step 4 done (§15): a U-mode program's own memory (window ranges for image, heap
and stacks, records in the kernel, granted and zeroed as used, surfaces in it); PSRAM no longer
granted whole; a launch +1 ms. Open: a pre-existing hang when a second thread faults (M-mode too),
two unexplained watchdog resets during updates. Step 5 done (§16): every slot's pointers checked against what the program
could reach itself (`EFAULT`), read once, memory freed during a call kept until it ends; the audit
table; `progtest hostile` and `freerace`; a system call ~1 µs more. The thread-fault hang found
in it fixed (a kill's interrupt cleared by a call's start, M-mode too); the watchdog resets traced to
a trap storm in IDF's panic handler, now caught and reported (§17), not reproduced since. A system call's cost
taken back (§18): U-mode getpid 4.2 → 2.4 µs (M-mode 1.6), clock_gettime answered inside its trap
(2.5 µs). A three-hour U-mode soak (§19): 128 rounds of BusyBox, tests, surfaces, benchmarks and
uploads, no reset, hang, wrong result or leak; CoreMark the same in both modes. Step 6 done (§20): on by default
(`programs/protect` off runs programs in M-mode, unprotected); `docs/VISION.md` moves it from the
non-goals to the goals. Follow-ups (§21): kernel stacks measured in U-mode (7.5 of 12 KB at most:
kept), fault reports with registers and a stack trace (`tools/bmds-fault`), the profiler's U-mode
PCs; `fs_info`'s type in U-mode and `crypto`'s `EINVAL` for a missing pointer fixed. §22:
`tools/bmds-suites` (every progtest suite and fault, both modes), the window's unused heap room
reclaimed when it runs short, `-g` for programs' debug ELFs; a non-blocking TCP send's `ENOMEM` now
`EAGAIN`. §23: a served directory read under the process's lock (each `readdir()` of one
waited 30 s for its own server), `-g` for the distribution's builds.
  - [x] MMU spike (aliases, caches, DMA) and design.
  - [x] (a) The image cache with plain copies (`programs.md` §14.1): `exec` from memory, without the card.
  - [x] (b) Shared pages through the MMU window.
  - [x] (c) The link gathers the patched bytes at the image's end (`bmds-link`), measured.
- [ ] Debug information on the card (`debuginfo.md`, planned 2026-11-15, the user's request): a
  build-id in every program (the firmware by its ELF's SHA), logged with each fault and in the
  banner; debug-only files under `debug/paths` (`/sd0/p0/lib/debug/.build-id/`, GDB's layout) from
  `NAME-dbg` packages and the firmware's `bmds-dbg`; `debug`, a program that names a fault's or a
  panic's addresses on the board. Decided (§7): not compressed yet (several kinds later, §10), the
  firmware's debug package published, inlined callers later, `debug` the home of other debugging
  too (§11). Step 1 done (§12): a build-id in every program, logged with each fault and in
  `prof dump`, the firmware's SHA in the banner; the host tools refuse another build's ELF. Next,
  step 2: reproducible ids first (§3a: source paths in relative, so no build folder or home path is
  in an id or a published package).
- [x] Example programs: `hello`, `cat`, `ls` and more in `sdk/examples`; `benchprog` the benchmark.
- [x] Application folders (`apps.md`, planned 2026-10-14): one folder per application (`/sd0/p0/apps/NAME.app`: the program, its data, `app.desktop`), found by looking (no registry), each one a command in a virtual `/apps` on the `PATH`, `BMDS_APP_DIR`, its data in `$HOME/.local/share/ID`; the launcher, the file browser and Open With from them. Done (`apps.md` §11): `Apps` (the scan, the watches, ids and commands, `apps/path`, the `apps` command), `/apps` in the VFS, the default `PATH`, `BMDS_APP_DIR` and `BMDS_APP_ID`, the SDK's `bmds/app.h` (`appinfo`); the launcher reads `/apps` and watches its directories (§12); the file browser and desktop run `NAME.app` folders (Show Contents), `MimeType=` opens files when `mimeapps.list` names none (§13). building folders: `bmds_add_app()`, `bmds-dist` recipes into `apps/` (§14). Later: an application's own icon in the file browser, an Open With submenu.
- [ ] Partition editing (`storage.md` §14): BusyBox `fdisk` (MBR) on the card, not built in; raw block device nodes as streams, writes kept out of mounted partitions, the table re-read on close; extended partitions read.
- [x] A time zone database (`time.md` §9): zone names (`TZ=Europe/Berlin`, `clock zone Europe/Berlin`) from one bundle on the card, shown to programs as `/share/zoneinfo` (musl's own path: history included); looked up at boot, when a filesystem mounts and when `TZ` changes. The IANA sources in `thirdparty/tzdata` (2026e), `tools/update-tzdata`, the `tzdata` package; `clock tzdata`.
- [x] `/dev/zero`, `/dev/urandom` and `/dev/random` (`storage.md` §4).
- [x] The kernel's random pool (`random.md`): seeded at boot from the SAR ADC noise source (which the bootloader turns off), `/boot/random-seed` and the hardware generator per read; BLAKE2s and ChaCha20; `/dev/urandom` and `getrandom` read it.

## Phase 4 — Display

Plans: [`display.md`](display.md), [`windows.md`](windows.md), [`gui.md`](gui.md).

- [x] Bring-up (`display.md` §4): the LT8912B and EDID on I²C, a test picture at 1280×720.
- [x] Line-rendered scanout (`display.md` §5): a ring of line buffers in internal RAM streamed by the DSI DMA, refilled per block; measured; free-running.
- [x] Framebuffer (`display.md` §5b, §5c): first an RGB565 double buffer widened into a ring; now surface 0, an RGB888 surface in PSRAM the DW-GDMA scans directly, single or double buffered, swapped at a frame's start; the ring paths removed.
- [x] PSRAM at 200 MHz (`psram.md`): `memtest`, verified at 80 and 200 MHz in a separate build; the default since 2026-10-05 (surface 0 needs it).
- [x] Large PSRAM allocations through the MMU (`psramwindow.md`, planned 2026-10-28, the user's
  question; built the same day, §2b): `ImageWindow` generalised into a `PsramWindow` for all 32 MB of spare addresses;
  `Memory::alloc()` maps large blocks from 64 KB-aligned heap runs, so a cut-up heap doesn't
  fail them, choosing heap or window by the heap's fragmentation (the user: the window when
  mapping is cheap, no fixed threshold); DMA engines verified through it one by one; `Memory::realloc()` growing in
  place.
- [x] What survives a reset (`keptstate.md`, planned and built 2026-10-29, the user): the log written back
  line by line with its counters in the LP RAM; a record of the last 8 boots (`boots`); the
  monitor's lows, highs and totals across boots (`stats kept`); the window history on the same
  keeper thread.
- [ ] Desktop and windows (`windows.md`): a flat desktop, a bare-bones window manager (windows drawn directly on surface 0, outline moves), unscii-16; the terminal as the first program. Done: `TerminalScreen`; step 1 (regions, the compose plan, the font); step 2 (surface 0); step 3 (the window manager on surface 0, the `win` command); step 4 (the Painter: a PIE glyph kernel, text overlapped with the 2D-DMA, scrolling, unaligned fills); step 5 (the terminal program: a shell in a window, `win term`/`win type`). Done (2026-10-16): rounds paced from their own end (callers no longer starved), a round's drawing batched into few 2D-DMA jobs, and queries answered during a round (§4m-§4o).
  - Decided (2026-10-05): surface 0, an RGB888 PSRAM framebuffer scanned directly by the DW-GDMA; every surface single-buffered unless it asks for two; windows drawn directly on surface 0 by default, backing surfaces and DMA-read secondary surfaces later as per-window options; outline moves (`windows.md` §0).
- [ ] Window manager affordances (`windows.md` §8, step 8): decorations under the application's control, minimize/maximize/close buttons, resize handles and pointer shapes, pointer hiding, the wheel scrolling a terminal, context menus (the desktop's starts programs), a panel with a launcher and a window list. Done: decorations the window chooses, title-bar buttons, minimize and maximize (8a, §4f); resize handles and pointer shapes (8b, §4g); pointer control (8c, §4h); the wheel and terminal scrollback (8d, §4i). Done: `/boot`, a persistent FAT partition on the flash always mounted, with `/boot/profile` and `/boot/autoexec.sh` (`storage.md` §13). Done: `/bin` of built-in programs, with every shell command but the shell-only ones as an applet, and `env` (`programs.md` §17). Done: built-in applications as ordinary applications (step 9): pseudo-terminals (`pty.md`), GUI applications connect first, the terminal is `/bin/terminal`. Done: context menus and the panel on a GUI toolkit (`gui.md`): `bmds_gui` (an event loop, widgets, menus), window levels, mouse events, popups and a work area in the window manager, the window menu, `/bin/panel` (a launcher from Desktop Entry files in `/boot/applications` and packages' `share/applications`, a window list, a clock; its layout from `/boot/config/panel.conf`), `terminal -e`, and `/boot`'s defaults installed from the repository's `boot/`. Done: new windows cascade; the toolkit, menus and title-bar buttons in the classic 3D look; Alt+Tab with a list in the screen's middle, Alt+F4, Alt+Space, Alt+drag, Always on Top (`gui.md` §4e-§4g); icons: the Flat Color set at 16 and 32 pixels as a theme on the card, a PNG decoder, icons built into programs (`BMDS_NOTE_ICON`), a second theme (Glyphs, `IconTheme=glyphs`) (§4h, §4j); the Windows key opens the launcher, snapping to the top and sides, rolling up (§4k). Done: the terminal's own colors, from `/boot/config/terminal.conf` (the 16 ANSI colors too), and resources in the window manager for `win color terminal-*` (§4l). Done: desktop icons, 32 pixels, from `/boot/desktop`'s Desktop Entry files (`[Desktop] Icons`), a double click to start one (§4m). Done: desktop icons dragged to other cells of their grid, their places kept in `/boot/config/desktop.conf` (§4m). Done: Alt+Tab as a grid of 32-pixel icons (§4n); the window manager's own desktop menu from `/boot/config/wm.conf`, a terminal without the panel (§4o); busy programs no longer set off the task watchdog (`processes.md` §3.11). Done: Win+arrows and Alt+F10, Ctrl+Shift+Windows for a terminal, minimizing only with a window list to come back from (§4p). Done: the panel ends when its bar or desktop window is closed. Next: copy and paste (`clipboard.md`), then keys for the desktop's icons.
- [ ] Copy and paste (`clipboard.md`): a typed clipboard service with conversion, `clip`, `/dev/clip0`, the terminal's selection and paste, OSC 52, vi's `"+` register; the toolkit's API. Done: the types, base64 and the converter table (step 1); the clipboard service, `clip`, `/dev/clip0` and `/dev/clip0p` (BusyBox vi's `:r` and `:w!` work with them unchanged), `/boot/config/clipboard.conf` (step 2); the terminal's selection (characters, words, lines, Ctrl for a block) into the primary selection, Ctrl+Shift+C and V, Shift+Insert, the middle button, bracketed paste, and pastes paced by the program (step 3); OSC 52 sets the clipboard from programs (reading it only with `[Clipboard] AllowRead=true`) (step 4); BusyBox vi's `"+` and `"*` registers are the clipboard and the primary selection (step 5); the toolkit's clipboard (`GuiClipboard`: copies stored or rendered on request, pastes read on its own thread, copies kept when an application ends), and the panel's desktop icons copied as `text/uri-list` and their path (step 7). Done: the terminal's right-click menu (Copy, Paste, Select All, by the window manager's `showMenu()`); the desktop's Paste (a copy's name if taken: `NAME (copy).EXT`) and the icons' Delete into a trash on each filesystem (`MOUNT/.trash`, freedesktop.org's layout), and `trash` to list, restore and empty it (`files.md`). Done: desktop icons named by their files and renamed in place (Rename, a slow second click, a long press), the toolkit's `LineEdit`, `PopupEdit` and `MessageBox` (`gui.md` §4q). Done: the in-place editor drawn as the label, mnemonics (`&OK`, Alt and the key, underlined; in buttons, labels and every menu), focus and Tab, a default button, keys for the desktop's icons (arrows, Enter, F2, Delete, Ctrl+C and V, the Menu key, a letter) and the panel's buttons, the desktop and panel taking the keys (`gui.md` §4r); what a file is (`file_type()`, slot 58: by name, then by its first 512 bytes), opening files by `/boot/config/mimeapps.list` (vi for text, a terminal for programs), every file on the desktop with its type's icon (`filetypes.md`); New ▸ Folder, Text Document, Empty File on the desktop (`files.md` F10). Done: a power-safe `/boot`: the erased directories were block writes cut off by resets (`storage.md` §13a); `/boot` is now littlefs through an ordered write cache, behind a filesystem interface in the VFS; about 40 times less pause per small file than FAT, and whole after 32 hardware resets during writes (§13c, §13d). Done: system configuration (`sysconf.md` steps 1-3): a typed registry of 60 settings with defaults, saved to `/boot/sysconf` only by `sysconf save`, watchers (the window manager's palette, the terminal, the clipboard and the clock follow changes live), `/home` as a link the VFS provides to the registry's `home` (falling back to `/boot/home` while it isn't mounted), and `terminal.conf` and `panel.conf` replaced by parameters. Done: one way to set a thing (`sysconf.md` §13): the commands that duplicated parameters lost those forms (`win color`, `clock zone`, `panel -c`, `log level`, `display start`'s mode), `display/mode`, `display/buffering`, `log/level` and `log/debug` (65 parameters), the window manager's resources removed, and `waitmount` no longer waits for an empty card slot. Designed: ids and the SDK's calls (`sysconf.md` §12). Done: sysconf step 4a-4b (`sysconf.md` §12.4a, §12.4b): parameter ids, and the SDK's `bmds_sysconf_*` calls (slots 59-65) with watch descriptors, and the `conf` example. Done: `GuiApplication::watchConfig()` and the panel following its settings live (step 4c, §12.4c). Done: 255 windows and connections in storage that grows (`filebrowser.md` FB17); the toolkit's furniture: scroll bars and scroll areas, a menu bar, tool and status bars, a splitter, a progress bar, dialogs, a clipped painter, the wheel and the pointer's shape per widget, and `/bin/widgets` to show them (§4e). Done: `bmds_files` (a folder model filled in batches and kept sorted; copies, moves, removals, the trash, renames and new items with progress and questions), the desktop's operations on it, and the trash following links (`/home`) (§4f). Done: the item views (icons flowing or on a grid, details under a sortable header, a folder tree) on a selection with Ctrl, Shift and a rubber band, and the desktop moved onto them with no limit on its icons (§4g). Done: folder windows in the panel (a menu bar, a toolbar, an address bar, the folder tree, Large Icons or Details, a status bar; Back, Forward and Up; renaming in place, New, Copy, Paste, Delete to the trash), the window manager's services, `files [PATH...]` and the launcher's Files, `folders.conf` and `files/show-hidden`, `files/default-view` (§4h). Done: directory watches in the VFS (`DirectoryWatch`: entries made, removed and renamed, files written, mounts), shared per program (`FolderWatches`); folder windows, their trees and the desktop follow changes from elsewhere, and the desktop's retry timer for a card mounted later is gone (§4i). Done: the panel's file worker (`FileWorker`: copies, moves across filesystems and deletes on a thread of their own, queued, counted first, cancelled, a taken name asked Replace or Merge, Keep Both, Skip or Cancel, for all), its progress window after a second, Cut (GNOME's `x-special/gnome-copied-files`, cut items dimmed until pasted or the clipboard changes), Shift+Delete asking first, and a check box in the toolkit (§4j). Done: faster lookups on FAT and exFAT (`storage.md` §3: a metadata cache of 256 sectors found by hash, read ahead in runs, scan-resistant; two FatFs patches), `du` of a 361-entry folder 3.7 to 0.23 s and the browser's copy of `share` 119 to 21 s; copy buffers per file, the tree reading only listings, the rubber band scrolling at a view's edge. Done: the card's metadata written back within a second, in an order a cut can't turn into a cross-link (`storage.md` §3), `sync` (a command, and slot 66 for programs), `reboot` syncing first; a cut test at every write on FAT32 and exFAT; FatFs passing over broken exFAT entry blocks. Done (2026-10-17): drag and drop (`clipboard.md` §5, §11): the window manager's drag with a ghosted image, folder windows, the tree, the desktop, launchers, the terminal, fields and the image viewer as targets. Done (2026-10-17): Properties and the Trash window (`filebrowser.md` §4k): `MOUNT/.bmds/trash` with paths relative to the filesystem, `/trash` in the VFS (every trash as one flat folder; `mv FILE /trash` trashes it; `rm` there deletes for good), a Trash window (Restore, Empty Trash, a drag out restores), the desktop's Trash, and Properties (counted on a worker of its own). Next: converter programs (clipboard step 6).
- [x] Drag and drop (`clipboard.md` §5, built 2026-10-17): carried by the window manager over the clipboard's `Drag` selection; an image under the pointer, the target choosing the action, FB15's rules for files, the terminal and applications as targets.
- [x] The desktop and a terminal at boot: from `/sd0/p0/autoexec.sh` (`display start`, `win start`, `win term`); BMDS itself boots with the display off.
- [x] Wallpaper (`wallpaper.md`, planned with the user and done 2026-10-25/26): the desktop a
  solid colour or a tiled retro pattern (`/rom/share/patterns`, the user's
  `/home/Images/DesktopPatterns`), recoloured by palettes saved per pattern, scaled 1-4×, set in
  Settings with a preview; 31 patterns of our own made by `tools/mkpatterns` (cubes the default).
  The 2D-DMA copies the pattern from its tile (uncovering the desktop 87 to 53 ms), and the solid
  colour is no longer drawn twice (66 to 35 ms).
- [ ] `Display` as a service (hot-plug).
- [ ] Display modes (720p and up, the EDID's preferred where the DSI link allows) and depths for programs (8-bit palette, 16, 24); line-based graphics.
- [x] Remote desktop (`vnc.md`, 2026-11-16, the user's request): the display's output off with
  the desktop running (`display output`, `display/output` on/off/remote, the scan on black, local
  input waking it), the screen watched and captured by any local program (`ScreenShare`,
  `gui_screen_capture` by 2D-DMA, rows as the monitor shows them, without the window manager's
  wait), injected keys and an absolute pointer, `image_encode` into memory, the tray's red dot on
  a watcher's icon, and `Clipboard.changed` (§17). The VNC server itself is bmds-apps'
  (`devplan/vnc.md` there), on bmds0 with TigerVNC and Doom full screen. Open: TLS servers for
  programs (the server's VeNCrypt), several viewers (vnc.md §18, for the user's review).

## Phase 5 — Input

Plan: [`input.md`](input.md).

- [x] USB host bring-up, hub support: TinyUSB's host stack (ESP-IDF's library has no split transactions, which low-speed devices behind the board's high-speed hub need).
- [x] Screenshots: `screenshot PATH` saves the screen as a PNG (`display.md` §5d).
- [x] HID keyboard: boot protocol, the US layout, repeat, lock LEDs; keys into the focused window, a terminal's as xterm's bytes.
- [ ] Keymaps/layouts beyond US; report-protocol HID.
- [x] HID mouse: the pointer (drawn last each round), click to raise, title-bar drags, the close box.
- [ ] Input event model for the kernel and the SDK.
- [ ] Keyboard + HDMI console = a full local shell.
- [x] Notifications, screenshots and the system's name (`notifications.md`, planned 2026-10-10):
  a host name (`system/hostname`, by default `bmds-` and the serial's last six, in the prompt) and
  the board's serial;
  notifications for every program (balloons by the tray, a centre of the last 64, targets and
  events, a sound by urgency); Print Screen saving where `screenshot/path` says (a text template,
  `templates.md`).
  Step 1 done 2026-10-10: the serial (the board's reader), `system/hostname` (`bmds-e2e222`),
  `hostname`, the prompt, `system_info`. Steps 2-6 done 2026-10-10: the kernel's notifications,
  `notify`, the calls (slots 89-91), balloons by the tray and the centre in the panel, the
  toolkit's `Notifier` and `TrayIcon::showMessage()`, the media player's "Now playing".
  Step 7 done 2026-10-10: Print Screen (the file where `screenshot/path` says, then a
  notification showing it in its folder).
- [ ] Text templates (`templates.md`, planned 2026-10-10): `${NAME}` and `${NAME:ARG}` (`HOME`,
  `HOSTNAME`, `SERIAL`, `DATE`, `TIME`) expanded alike by the OS and programs (slot 92); paths
  become settings with defaults, templates where they name by the date or host. The scheme,
  `bmds_expand` and `screenshot/path` done 2026-10-10; the paths left in the code to go (§6).
- [x] Images (`images.md`, planned and done 2026-10-10): PNG (every kind), BMP and JPEG for the OS
  and programs (`image_info`, `image_decode`, `image_encode`, slots 93-95), JPEG decoded and
  encoded by the P4's codec (`jpeg0`, zero-copy when the buffer allows, full-range colour loaded
  into the 2D-DMA) and TJpgDec for photos too big for memory; `image`; screenshots as JPEG;
  `/bin/imageview` (fit, zoom, pan, turn, the folder a key away, opened from the file browser).
  To do: SIMD for the scaler and TJpgDec, progressive JPEG.
- [ ] SIMD (`simd.md`, planned 2026-10-10): the P4's PIE unit on every integer hot path it fits,
  each with a scalar twin it matches byte for byte; `simd bench` and `simd test`. Done 2026-10-10:
  the scaler (730 to 291 ms for 1080p to 720p), PNG's write filter (8.8×), the RGB swap, TJpgDec's
  output (YCbCr averaged before converting; PIE conversion), plus non-SIMD: orient (5.5×), PNG
  decode (2×); the glyph renderer off the hardware loop (a silicon bug); the JPEG encoder's cache
  bug. Then the GUI and audio: the alpha blend (icons, RGBA pictures: 6.7× in internal RAM, 2.4×
  from PSRAM) and the synth's voice loop (not SIMD: 80 to 53 cycles a voice a sample). Next:
  TJpgDec's IDCT (or a reduced one), streaming PNG inflate.
- [ ] Special keys and global hotkeys (`hotkeys.md`, planned 2026-10-08): media keys decoded,
  named actions and bindings in the kernel, the window manager's keys moved onto them; user
  bindings later.
- [x] System monitor (`sysmon.md`, planned 2026-10-08, revised 2026-10-09): CPU per core, task
  and process from run-time stats; every subsystem's counters in one named registry with rules
  for what is abnormal and a problem log; system calls; a System Monitor window, a tray meter that
  turns amber or red, `top` and `stats`. Step 1 done 2026-10-09: each task's CPU time is counted
  (about 0.9 µs a context switch, no audio cost), `sysmon/enable` on by default. Step 2 done
  2026-10-09: the registry (`Stats`), rules, overrides and problem log; every subsystem's counters
  (audio, synths, MIDI, display, compositor, storage, caches, USB, input, console); `stats`.
  Step 3 done 2026-10-10: the calls (slots 80-87: counters, history, problems, watching, tasks,
  processes' CPU time), with `progtest stats|tasks|procs`.
  Step 4 done 2026-10-10: the toolkit's `Graph`, and `/bin/sysmon` (Overview, CPU, Processes,
  Memory, Audio, Display, I/O, Counters; problems in amber and red, tabs marked, End Process).
  Step 5 done 2026-10-10: the panel's tray meter (`panel/items`' `cpu`, on by default): each core's
  load, amber or red for problems not yet seen, a click opens the monitor at Overview.
  Step 6 done 2026-10-10: `top` (`-d`, `-n`, `-T`), `tasks` from the kernel's task list with a
  `cpu_ms` column, and `getrusage()`, `times()`, the CPU clocks and `sysinfo()` from the process's
  own time.
- [ ] System bench (`bench.md`, planned 2026-10-17, the user's request): every benchmark in one
  extensible place, `bench list|info|run`, registered next to the code it measures or by a
  program's descriptor; one JSON file a run in `/home/bench` (the full version, the system's
  facts, every sysmon counter's change); the analysis on the host (`tools/bmds-bench`); the old
  forms (`sd bench`, `fsbench`, `simd bench`, `display` and `win` timings, `progtest`'s) removed.
  Step 1 done (2026-10-17, §10): native JSON (`json.md`: `JsonReader`, a pull parser in constant
  memory, and `JsonWriter`, streaming; JSONTestSuite passes), `Stopwatch`, `bmds_bench`
  (`BMDS_BENCH`, `bench list|info|run`, the results file with the system's facts and every
  counter's and task's change), `bench/folder`, `storage.sd.read` (was `sd bench`), and
  `tools/bmds-bench` (`run`, `pull`, `history`, `compare`). Step 2 done (§11): 27 benchmarks
  (storage, filesystems, SIMD, memory, display, GUI), the old forms removed, `probe=stall`,
  skipped benchmarks; a latent cache error in the scanout's interrupt found and fixed. Step 3
  done (§12): programs' benchmarks (`*.bench` descriptors in `bench/paths`, `@bench` lines,
  `libbmdsbench`), `benchprog` (system calls, launches, sleeps, loopback TCP, the synth, MIDI,
  images), `net.latency` (`netlat --bench`, the host tool starting the reflector), Doom's
  timedemo (57.6 fps). Step 4 done (§13): parameters' defaults in the file, labels with only
  what was changed, `tools/bmds-bench table`, and the first full baseline (31 benchmarks, kept
  on the board). Step 5 part 1 done (§14): `surface.present`, `game.draw`, `render.spans`,
  `kernel.pipe`, `memory.latency`, `kernel.switch`, `fs.sequential` (43 benchmarks); leads: a
  full-screen L8 frame costs the system 10-12 ms, keyed L8/BGR24 blits a quarter of RGB565's rate,
  PSRAM past the cache ~800 ns a load, a same-core task switch 21 µs. Tuning round 1 done (§15):
  system calls (`getpid` 4.2 → 2.5 µs, `clock_gettime` 5.9 → 1.8 µs: the signal checks' fast
  path, no `KernelCall` for a clock, a reciprocal in the CRT, `esp_timer_get_time()` without the
  ROM's division), `kernel.locks`, `kernel.clock`, `cpu.coremark` (2.95 CoreMark/MHz). Tuning
  round 2 done (§16): FreeRTOS's critical sections our own (283 → 178 cycles), a mutex pair
  4.1 → 2.8 µs, a semaphore pair 2.5 → 1.8 µs, a same-core switch 20.4 → 16.2 µs; Doom's timedemo
  found to depend on its core (44 fps on core 1, 53-58 on core 0). Display programs off the
  display's core done (§17, the user's decision): `BMDS_PROGRAM_DISPLAY` in the program note
  starts a game on core 0 (Doom 57.3-57.8 fps), and the results record each program's core.
  Tuning round 3 done (§18-20, the user's list): the switch 16.5 → 11.6 µs same core and
  11.6 → 8.6 across (the cross-core interrupt ours, the run-time clock in cycles, a cheap
  `xPortInIsrContext()`), a semaphore pair 1.84 → 0.26 µs (an atomic count, FreeRTOS only to
  wait; `kernel.sync` checks it), the L2 cache's 128-byte line (Doom 55 → 65 fps, PSRAM +40-70 %),
  a full-screen L8 frame's system cost 11.4 → 5.6 ms (most of it the benchmark spinning, now
  paced; `expandTriple()`), the card through the VFS 4.9 → 10.1 MB/s (a 64 KB bounce buffer),
  keyed blits 3.7-5.5× in L8 and BGR24. The mutex's fast path done (§21, the user's go-ahead): a
  pair 2.8 → 0.38 µs with priority inheritance kept (a per-task count of the mutexes that raised
  it; checked in `kernel.sync`), `getppid()` 5.4 → 3.0 µs; pipes' ring 16 KB (253 MB/s). The
  hardware stack guard's cost measured (§22: ~65 cycles an interrupt, ~4% of a switch; kept on,
  the user's decision). Next: Quake.
- [x] Settings, the control panel (`controlpanel.md`, planned 2026-10-16, the user's request):
  the one place to change every sysconf setting graphically, laid out like the Mac's System
  Settings (groups with icons on the left, the group's page on the right). Changes apply and
  save at once; ones that could cut the user off ask to be kept. Pages are laid out by hand, with
  live status; All Settings lists every key. Step 1 done 2026-10-16 (`gui.md` §4u): the toolkit's
  `ScrollView` (scrolled by whole rows), `FormLayout`, `TextBlock`, `NumberField`, `ListEditor`,
  `ColorSwatch` and `ColorDialog`, child clipping and focus notices, in `widgets`' Form tab.
  Steps 2-5 done 2026-10-16 (§11.2): `/bin/settings` with 13 pages and All Settings, every one of
  the 139 keys placed (`settings -u`), search, live status, the Keep dialog, the zone and
  password dialogs, and Settings... in the panel's menus. Then (§12): NTP, PTP and audio status
  (`TimeSync`), rows hidden when they don't apply, system and terminal color themes with live
  previews, darker help text.
- [ ] System logging (`logging.md`, planned 2026-10-11, the user's request): one log for the
  kernel, built-in programs, programs (`syslog()` through `/dev/log`), scripts (`logger`) and
  services; kept in the history, on the console, and in rotated files in `log/dir`
  (`/sd0/p0/logs`), the boot's lines from before the card included. Steps 1-4 done 2026-10-11:
  `LogText` (host-tested, fuzzed), `Log::writeText`/`read`/`waiters`, `/dev/log`, musl's
  `syslog()` through `linux.c`, Dropbear with syslog, `LogFiles` with rotation, `logger`. Crash
  logs done 2026-10-19 (§9): the history survives a reset with a panic's report written into it,
  and the next boot puts the unsaved lines in the files; `reboot panic` tests it. Next: a log tab
  in the System Monitor.
- [ ] I/O (`io.md`, planned 2026-11-20, the user's request): every pad of the chip known in three
  layers (the chip's IO_MUX functions and matrix signals generated from ESP-IDF's `soc` headers,
  the board's wiring and connectors in `boarddef.h`, run-time claims by owner), every driver
  claiming its pins; `ioman` (bmds-apps), a window with the pins' owners, routing and live
  levels, GPIO and muxing on free pins, UART/I²C/SPI ports on chosen pins with their `/dev` nodes
  and a tool each; `io`, the command; `gpio_ctl`/`i2c_ctl`/`spi_ctl` for programs with Linux's
  ioctls translated. Decided (§7): built in; Linux's names and ioctls; ports and pin setups are
  sysconf parameters; System pins only with `--force`; the RMT (LTC) and DMA paths designed in;
  the window an app in bmds-apps. Step 1 built (§8,
  2026-11-20): `bmds_io` (the P4's table generated from ESP-IDF, the registry, pad reads),
  the board's pin and connector tables checked at compile time, claims by the I²C buses, the
  SD card, audio, Ethernet and USB host, `io`; host-tested; checked on bmds0 against ESP-IDF's
  own dump (`io dump`), all 55 pads alike. Step 2 built (§9, 2026-11-20): the window is
  `ioman` in bmds-apps (the user's call), so `/dev/gpiochip0` and `gpio_ctl`'s reads came now
  (slot 139: chip and line info, Linux's translated in `linux/gpio.h`; pads' state and details;
  the connectors), ABI-locked, `sdk/examples/gpioinfo`; `io` and `gpio_ctl` answer from the same
  `bmds/iopin.h`; host-tested; checked on bmds0. Step 3a built (§10, 2026-11-20): `io/gpio`
  (GPIO, IO_MUX functions, matrix signals; `force` borrows a held pin, its registers saved and
  put back), the refusal's reason in `sysconf set`, `io pulse`; checked on bmds0. Step 3b built
  (§10.6): edges with timestamps on `io/gpio`'s inputs (`edges`, `rising`, `falling`,
  `debounce=`), `io edges`, `gpio_ctl`'s `BMDS_GPIO_EDGES`; checked on bmds0. Step 3c built
  (§10.8): `ioman` sets pins up through `io/gpio`, asks before forcing in the kernel's words
  (`BMDS_SYSCONF_FIELD_REFUSAL`), and draws a watched pin's edges; checked on bmds0. Step 4a
  built (§11.2): UART ports, `io/uartN` → `/dev/ttySN`, a `Console` on its own interrupt;
  checked on bmds0 in loopback. Step 4b built (§11.4): the system's I²C buses as Linux's
  `/dev/i2c-N` (a target per open, a driver's addresses needing force), `i2c_ctl` (slot 140),
  Linux's i2c-dev and SMBus, `i2c scan|read|write`, `sdk/examples/i2cread`; checked on bmds0.
  Step 4c built (§11.6): SPI ports, `io/spi2`, `io/spi3` → `/dev/spidevB.C` (chip selects of
  the port's own), `spi_ctl` (slot 141), Linux's spidev, `io spi`, `sdk/examples/spidevtest`;
  checked on bmds0 in loopback. Step 4d built (§11.7): the I/O Manager's Ports tab in
  bmds-apps (each port's setup as fields, a terminal, an I²C scan and registers, SPI transfers).
  Step 5a built (§12.2): programs' line requests, Linux's GPIO v2 line fd (values, config,
  edge events read and polled), `gpio_ctl` ops 7-10, `sdk/examples/gpioline`; checked on bmds0.
  Step 5b built (§12.4): line info watched on the chip fd (requested, reconfigured, released,
  one event per change), a request's settings in line info; checked on bmds0. Step 5c built
  (§12.5): `dist/libgpiod` (2.3.2) and `dist/i2c-tools` (4.4), each one program with a link per
  tool, two small patches for no /sys; `linux/types.h`, `const.h`, `ioctl.h` in the SDK; checked
  on bmds0. Step 5 done. Step 6a built (§13.2): RMT ports, `io/rmt0`..`7` → `/dev/rmtN`,
  gapless sending from a ring, received runs with their first edge's time, `rmt_ctl` (slot 142),
  an LTC generator and reader (`sdk/examples/ltc`), timed back within 7 µs; checked on bmds0.
  Step 6b built (§13.4): frame marks (each one's time read back as the wire reaches it) and a
  `pulse=` pin pulsed at each by a hardware timer (a display's latch: 2 to 8 µs), the RMT and
  monotonic clocks shown to keep step over ten minutes; checked on bmds0. Step 6c built (§13.5): a
  flash write's effect measured, running RMT ports hold `/flash`'s writes, `dma` carries a sender
  through forced writes; sync starts and a clock trim set aside with reasons. Step 6 done.
  Step 7a built (§14.2): SPI ports with `dma` run their own transactions on `spi_hal` with GDMA
  and aligned bounce buffers (64 KB at 80 MHz 8.15 MB/s, the FIFO's 1.39), small pieces by the
  CPU. Step 7b built (§14.3): UART input through flash writes (a cache-safe interrupt, a stash in
  internal RAM moved at the flash's end) and above 1 Mbaud by UHCI's DMA into a ring of
  descriptors; interrupt waits of up to 590 µs measured, which set that line; exact to 5 Mbaud
  through forced writes on bmds0. Step 7 done. Step 8a built (§15.2): PWM on LEDC as Linux's
  PWM character device, `/dev/pwmchip0` and `io/pwmN`, `pwm_ctl` (slot 143), Linux's rounding
  (host-tested), four timers shared by period; waveforms read back by the RMT on bmds0. Step 8b
  built (§15.4): PCNT as Linux's counter device, `/dev/counter0` and `io/pcntN`, `counterdev_ctl`
  (slot 144), 64-bit counts and threshold events from a cache-safe interrupt, exact to 4 MHz
  through flash writes on bmds0. Step 8c built (§15.6): PARLIO ports (`io/parlioN`, `/dev/parlioN`,
  `parlio_ctl` slot 145), the receiver's DMA ring kept by us (ESP-IDF's misses nodes when an
  interrupt is late); loopback exact to 20 MB/s on bmds0. Found: the SDK's `O_NONBLOCK` blocked a
  write larger than the room: fixed (programs.md §22: `write_now`, slot 146, streams' rooms).
  Step 8d built (§15.8): ADC readings (`io/adc0`, `/dev/adc0`, `adc_ctl` slot 147, `io adc`,
  the battery sense's divider) calibrated on bmds0. ESP-IDF moved to v6.1-dev-9279
  (`devplan/esp-idf.md`: mbedTLS 4, GCC 16, a lost cross-core interrupt found and fixed), and ADC
  streaming on (§15.9: an order of writes in ESP-IDF's start, worked around); PARLIO's receiver
  fixed for the new driver's ring (A/B against the old ESP-IDF, §15.9). The I/O Manager's Ports
  tab has a tool for every port (bmds-apps' `ioman.md` §5: PWM, counters, the ADC, the RMT's and
  PARLIO's waveforms); on the way, three ADC stream faults fixed and a PARLIO clock too slow for
  its divider refused instead of asserting (§15.9). The longer logic strip (§15.10): ioman's Logic
  tab, the watched pads' edges as lanes, a minute kept, live or held. Pads shared by `force` put
  back in any order (§15.11: each pad's saves kept in order). Next: a second chip, when asked for.

## Phase 6 — Graphics

- [ ] Surfaces for programs (`games.md` §3, planned 2026-10-14): a swap chain of the program's own buffers (L8 with a palette, RGB565, RGB888) presented in a window or full screen through one API (a per-application setting the application suggests, Alt+Enter toggles), scaled by the PPA, a zero-copy flip at the display's size, raw key and pointer events, the escape keys. Done: the PPA measured (its scaler interpolates and is slow: not the games'), the scan's line mode (rows repeated), the calls (slots 117-121) and `ProgramSurface`: windows at whole multiples and full screen with Alt+Enter, lazy copy-forward, `surfdemo` (`games.md` §12); damage (only what a present changed is converted or redrawn: full screen at 60); pointer modes (hidden, and relative: the window manager's pointer lock). Next: the per-application setting (with `apps.md`).
- [ ] The SDK's game library (`games.md` §4): drawing in PIE (fills, blits, sprites, tiles, text), PNG sheets, a sound-effect mixer, music through the synth, a frame loop. Done (§13-§16): `libbmdsgame` part 1, the canvas (clipped drawing, keyed blits, unscii text, damage kept), the frame loop (frames start as the last shown, only changes presented), `bounce`; the scan's switch race fixed. Part 2, images (PNG, JPEG, BMP into the canvas's format, alpha or a colour as the key, L8 by nearest colour); slow L8 and scaled windows fixed. Part 3, sound (§16: 16 voices mixed on a real-time client without waiting, sounds resampled at load, music decoded on its own thread into its own stream). Next: Blocks.
- [ ] Controls (`controls.md`, planned 2026-10-14): gamepads (HID through `HidLayout`, XInput, a standard pad by position, numbered, `pad`), actions declared by every application with a keyboard binding required and pad bindings where they apply, matched by the system, changed in one standard editor (the Controls window, `controls`, and the game library's in-game one). Step 1 done (§7a, 2026-10-15): `HidDescriptor` (the descriptor walker; `MouseLayout` rebuilt on it), `PadLayout`, `PadMapping` (the standard pad; SDL's line format; the usual order without an entry), `/rom/share/gamepads.txt`, `Pads` (numbered, a number kept for a pad that comes back), `pad` (`test`, `map`, `descriptor`); host-tested on the user's NES-style pad (DragonRise 0079:0011), mapped and checked live. Pads to programs (§7b): `BMDS_EVENT_PAD`, Blocks and Doom on the pad. Step 2's user file (`input/gamepads`, `pad reload`). Step 3 done (§7c): actions (`controls.conf`, `bmds_controls` at slot 122, `BMDS_EVENT_ACTION`, matching in the kernel for the focused surface, the user's `controls/ID.conf`); Blocks and Doom on them (Solitaire: no pad, the user's). Step 4 done (§7d): `/bin/controls` (the window, `controls ID list|bind|reset`), the user's file written as the difference and laid over running programs at once, conflicts offered to move, Alt+Space ▸ Controls... on a game. Next: the in-game editor (step 5: the call's editing ops), the desktop's pad navigation and Guide (step 6), XInput when a pad needs it, the SNES-style pad.
- [ ] Games (`games.md` §6): Blocks (Tetris's rules), Doom (doomgeneric as a `dist/` recipe, Freedoom, music through the synth), Solitaire (Klondike, in a window). Done (§17, §18): Blocks (`programs/blocks`, `dist/blocks`: the guideline's rules, host-tested; tiles, effects and Korobeiniki built with the folder; high scores; keyboard only until `controls.md`). Doom (§19-§20a): `dist/doom` (doomgeneric pinned, four patches, our platform layer in `programs/doom`: L8 full screen at 4:3, keys and mouse look, effects on `libbmdsgame`'s mixer, MUS and MIDI music on the synth, saves in the data folder) and `dist/freedoom` (0.13.0; `bmds-dist` unpacks zips); on the way, `poll()`'s expired-deadline wait forever fixed, the L8 conversion's word paths, the music thread real-time, TinyUSB's halted channels retried. Full screen in the monitor's own mode (640×400 at 70 Hz) is built but off: the bridge glitches in VGA's 31.5 kHz modes (`display try` to explore). Solitaire (§21, §22): `programs/solitaire`, `dist/solitaire` (Klondike, drawing one or three, Windows' standard and Vegas scoring, undo, host-tested; our own card art built with the folder; drag, double click, right click and full keyboard play; cards flying, the win's bouncing trails); full screen now widens by any ratio (640×480 at 1.5×); since moved into Lucky Duck (`luckyduck.md`). Next: an SDL backend (§9), and the gamepads (`controls.md`).
- [ ] Lucky Duck, the casino (`luckyduck.md`, planned 2026-10-15): Solitaire grows into a collection under a duck theme, one 1280×720 application (`apps/luckyduck.app`) with a lobby: Solitaire (rules unchanged), Blackjack, Lucky Duck Dice (Yahtzee's rules), Video Poker, Poker (Hold'em, draw, five- and seven-card stud) with bot ducks; a shared bank of play money; the table games built as deterministic rules with seats and per-seat views, ready for network play later; our own art and sounds with lots of animation. Step 1 done (§14): `programs/luckyduck` and `dist/luckyduck` (replacing Solitaire's), the lobby with Lucky, the ducklings' transition, the leave box, the bank (Vegas Solitaire plays from it), our duck art and sounds drawn by `assets/`, `libbmdsgame`'s scaled, rotated, shaded and blended drawing; PSRAM's cost measured and cut. The user's notes (§15): a maximized window (`BMDS_SURFACE_MAXIMIZED`, `picture_width/height`), a marquee round the title, the ducks and cards redrawn in more detail, kerning from the glyphs' shapes. Step 2 done (§16-§17): Blackjack (host-tested rules from actions and a seed, a log each seat sees its part of, basic strategy for bot ducks and the hint; the table with Lucky dealing, spinning cards, chips sliding, splits). Step 3 done (§18-§19): Lucky Duck Dice (host-tested Yahtzee rules with the joker rule, bots by expected value over the 462 multisets of kept dice; the tray with dice tumbling under their own physics, Lucky shaking the cup, holds hopping to a shelf, points flying to the card, feathers and ducklings for a Lucky Duck, high scores). Step 4 done (§21-§22): Video Poker (`hand.c`, the evaluator Poker will share, host-tested against every five-card hand; three machines: Jacks or Better, Bonus Poker, Double Double Bonus; perfect play worked out exactly for the hint; the cabinet with its pay table, Lucky dealing, holds lifting, a win counted coin by coin, a royal flush's party). Smoother animation (§23): fewer PSRAM pixels touched a frame (no felt under cards, `libbmdsgame`'s `BMDS_GAME_REPAINTS`, faster turned and scaled blits); then the 2D-DMA for programs (§24, `games.md` §25: `BMDS_SURFACE_IMAGE` and `BMDS_SURFACE_BLIT`, the felt and the catch-up copy by DMA; no skipped ticks in a deal). Step 5 done (§25-§26): Poker (host-tested rules for Hold'em, no-limit or limit, Five-Card Draw and both studs, with side pots, split pots and tournament places; bot ducks by Monte Carlo equity and five personalities; the oval table with Lucky dealing, a dealer button, no-limit sizing, Lucky's odds as a hint, cash games with rebuys and $100 sit-and-gos). Next: network play (step 6, its design first); sounds at the end.
- [ ] A system font library (`fonts.md`, planned with the user 2026-10-15 and 2026-10-26): TrueType through stb_truetype, smoothed or sharp, kerned, one glyph cache for the system; unscii stays as a bitmap font; the whole API in the SDK and angel, with a font dialog; IBM Plex by default. Done: step 1 (2026-10-26: stb_truetype and IBM Plex vendored, `FontFace` checked and kerned, fuzzed, `font.render`); step 2 (2026-10-26: `BitmapFont` moved in, `FontName`, the shared `GlyphCache` with kerning pairs, `FontLibrary` and `Font`, `SystemFonts` and the `font/` settings, the `font` command, `font.cache`); step 3 (2026-10-26: `TextBlend` with PIE, `TextDraw::line()`, the contrast curve, `font.draw`); step 4 (2026-10-26: the font calls, slots 127-132, font handles a table of the program's own; libbmdsgame's text on them, its unscii copy gone; the `fonts` example); step 5 (2026-10-26: angel's `Font`, `text()` in a font, `fontFamilies()`, the `fonts` example script); step 6 (2026-10-26: the Painter draws any font, the window manager's titles in `title` and menus and switcher in `ui`, following the settings); step 7 (2026-10-27: the toolkit and the OS's windows in fonts by role, restyled live, a widget's `font` property in the GUI protocol and angel, the defaults IBM Plex Sans 13; the editors and terminal still in unscii cells); step 8 (2026-10-27: `FontDialog` and `FontButton` in the toolkit, the GUI protocol, the SDK and angel; the Widgets app, `guigallery`, `guitest`, Settings' Fonts section).
- [x] Mouse cursor (`input.md` §9, step 3).
- [ ] 3D for programs (`3d.md`, planned 2026-11-06 with the user): `libbmds3d` in the SDK, our own small API
  (not OpenGL): float transforms, fixed-point spans in PIE; points, wireframe, flat, Gouraud, textured and
  environment-mapped solids, L8 first (shade ramps, light tables, saturating `ADD`); a painter's sort, an
  optional z-buffer; mesh generators and models (our own `.bm3d`, converted from OBJ on the PC); palette
  helpers and canvas mapping in libbmdsgame.
  Step 1 done (§13, 2026-11-06): `bmds/3d.h` and `libbmds3d` (math, contexts, made meshes with edges,
  wireframe and points with hidden lines and depth shading, projecting and sorting), host-tested, the `wire`
  example and `render.wire` bench on the board. Found: a 640×360 L8 frame changed whole presented at under 40
  a second (`demo.md` §8a; fixed, §8b). Step 2 done (§13, 2026-11-06): flat and Gouraud solids in every
  format (an exact fill rule, lights, a guard band, a queue drawn far to near by draw then triangle),
  `bmds/palette.h`, the `solids` example, `render.solids` (a 2,304-triangle torus: 9.5 ms flat, 11.7
  Gouraud). Step 3 in progress (§13): two cores (`cores` = 2: Gouraud 12.3 → 10.1 ms), vertices in internal
  RAM optional (it starved full screen in the example), cylinders, cones, icospheres, torus knots, extruded
  outlines; `solids` full screen at 40-55 fps by scene. Tried and reverted (measured, §13): a smaller vertex
  record (slower), the helper sharing the vertex work (3%: the cores share one L1). Experiments (§13): a
  canvas in internal RAM no faster than PSRAM (bands not built); at 320×180 `solids` runs at 60 (45 at
  640×360). The cost is per triangle (~1,100 cycles), not pixels; the per-triangle work (edges without
  divisions, kept: the same speed) moved it ±2%: no single step left to remove. Step 4 built, host-tested
  (§13, 2026-11-07): L8 `TEXTURED`, `TEXTURED_FLAT`, `TEXTURED_GOURAUD`, `ENVMAP`, affine or
  `BMDS_3D_PERSPECTIVE` (exact every 16 pixels), the material grown at its end (old sizes still draw),
  `bmds_3d_light_table()` (exact nearest colours, a range of candidates, a fog colour), and in libbmdsgame
  `bmds_canvas_image()`, `bmds_canvas_texture_affine()` with `bmds_game_affine_rotozoom()`, and
  `bmds_canvas_remap()`; `solids -t`/T, `render.textured` in `benchprog`. Its figures on the board, then an
  efficiency pass (§13, 2026-11-07, the user's go-ahead): PIE doesn't fit (spans ~7 pixels, texel gathers,
  float vertices); per-row and per-triangle work cut instead: flat 10.3 → 9.1 ms, Gouraud 12.4 → 10.1,
  textured 15.3 → 14.0, perspective 18.6 → 14.2 (affine where it is within a quarter texel), light tables
  36 → 28 ms (and exact on ties); `benchprog core=` now always where asked. Step 5 done (§12d, §13,
  2026-11-07): models in a binary format of our own (`bmds/3dfile.h`, `.bm3d`: sections, so textures,
  materials and nodes can follow), `bmds_3d_model_load()` checking every offset, index and float before
  use (host-tested, fuzzed), `bmds-mesh3d` on the PC (OBJ, Bézier patches), Newell's teapot made for
  culled painter's drawing (648 triangles at detail 3, loaded in 3.6 ms), `solids -m`; a draw's triangles
  sorted on 16 bits of its own depth (they tied on a float's top bits and flickered). Next: the hexagon and teapot scenes in the demo; the
  z-buffer, later.
- [ ] The sequencer (`sequencer.md`, planned 2026-11-06 with the user): songs as patterns in the SDK
  (`bmds/seq.h`), played through scheduled MIDI and the game mixer, beat sync by heard time (frame times and
  a port's latency from the kernel), live control quantized to the grid, the synths' sound controllers
  (filter, envelopes, portamento), speech rendered into sounds; a text form and SMF export.
  Step 1 done (§11, 2026-11-06): K1 (frame times, `BMDS_SURFACE_TIMING`; `bmds_game_frame_ns()`), K2 (a
  port's latency, `BMDS_MIDI_LATENCY`: the synths measure theirs, 14.9 ms), `bmds/seq.h` (the player, position,
  hits; host-tested), the `beat` example.
- [ ] BMDS Demo #1 (`demo.md`, planned 2026-11-06 with the user): `demo1`, a demoscene-style demo at 640×360
  L8: copper bars, plasma, tunnel, starfield, wireframe and shaded 3D, vector balls, fire, a textured cube,
  an original techno track on FM or the wavetable, speech on the beat, mouse and keys playing along.
  Step 1 done (§10, 2026-11-06): `programs/demo1` and `dist/demo1`, the show's palette (fades, flashes,
  cycling), the overlay, keys; copper bars all in the palette with a sine scroller (6.7 ms) and plasma
  (11.1 ms), both at 60 full screen.
  Step 2 done (§10): stars gathering into the letters BMDS in wire (extruded outlines), ~9 ms, 60 fps.
  Step 3 done (§10): the song (140 BPM, 72 bars, host-tested), each frame told where the music is when
  it is seen, parts 1-3 on the beat, sections choosing parts; FM by name; stacks trimmed so full screen and
  a synth fit in internal RAM; a scanout use-after-free fixed (`Scanout::forget()`).
  Step 4 in part (§10): four more parts (tunnel and fire in 2D, vector balls and solids in 3D), the hook
  (an eight-bar melody, a square lead and a vibraphone), 88 bars in nine sections; 60 fps without music,
  40-58 with it: the synth preempts the presenter, whose PPA needs ~9 ms a frame; the levers tried and
  measured in esp32p4.md §4c; FM's waveforms now in internal RAM while it plays (not its cost). Then
  the synth renders ahead (`audio.md` §27, `BMDS_MIDI_ALLOW_LATENCY`, ABI appended): with FM, plasma
  59, stars 60, tunnel 59, fire 51, balls 56, solids 41, no underrun; next, FM's own cost per voice.
  Step 6 in part (§10, 2026-11-07): the boot (a BIOS that talks, its facts the board's, its checks and
  lines picked at random), the credits (headings read out, live numbers), a line on each section's cue
  placed on the beat, transitions (fade, flash, blinds, tear); libbmdsgame's mixer ahead with
  `bmds_game_play_at()` and `bmds_game_sound_speak()`, `bmds_seq_time_of()`; a cancel drops a synth's
  sound made ahead; `-1`, `-s`, the icon; the rotozoomer and a textured cube (3D step 4). After the
  user's first watch: two voices in exchanges on the cues and a random chat over the credits, the music ducked under
  each line (`bmds_seq_fade()`), lines in turn, the speech mixer on the game's core with a lead of
  silence (no underrun mid-line; fire 58 fps, solids 47). Then (2026-11-07, the user's go-ahead): the
  presenter's rows fetched by the 2D-DMA (`demo.md` §8c: 6.4 → 3.7 ms of CPU a frame, core 1 92 →
  80% busy in the demo), FM's most used waveforms in the TCM and a list of its sounding voices
  (`audio.md` §26: 32 voices beside a busy core 663 → 481-522 µs a block). The bestagons (2026-11-07, the
  user's): a part on a 16-bar section of its own (the song 104 bars): a honeycomb of random colours, one
  flaring on each beat, moved only by its palette, 37 hexagonal pillars rising out of it, a Goldberg ball of 162 tiles; Newell's teapot burning in
  wire in the fire part (a `.bm3d` from the app folder); 9-12 ms, 57-60 fps;
  `-p PART` holds the show on one part.
  Step 0 done (§8b, 2026-11-06): whole L8 frames full screen at 60 (the PPA's CLUT expands what the CPU
  repeats across; `Surface::beginWrite()`; the PPA claimed by one user at a time): 640×360 54 → 60 fps,
  the presenter's CPU 16.8 → 6.6 ms a frame; Doom's and Quake's cheaper too (`games.md` §27).

## Phase 7 — Sound and Network

- [ ] Audio (`audio.md`, designed 2026-10-08):
  - [x] 1. ES8311 and I²S bring-up; `audio` status, registers, test tone.
  - [x] 2. Engine: mixer, conversion, resampling, volume, system sounds and bell, tray control.
  - [x] 3. ABI: native audio fds, `/dev/dsp*`, OSS ioctls in `linux.c`, `play` (WAV).
  - [x] 4. Decoders (MP3, Ogg Vorbis, FLAC) in the firmware via the SDK; Open from the browser
    (§19: minimp3, stb_vorbis, dr_flac; a decoder is an fd, slots 71–73; fuzzed).
  - [x] 5. Real-time clients and exclusive mode (§20: slot 74 `audio_cycle`, JACK's model, down to
    16-frame periods; the `keytone` example).
  - [x] 6. MIDI: ports, routing, virtual ports, `/dev/midiN`, slots 75-77, `midi`, `midimon`
    (§21). USB MIDI built and waiting for a device to try; serial MIDI waits for its circuit.
  - [x] 7. Synth: General MIDI player and synth library. Done (§22): the GM engine on a patched,
    fuzzed TinySoundFont, the synth fd (slots 78-79), `synth`, MIDI files through the decoders
    (`play`, Open, `audio_decode`), the TimGM6mb package. Deferred (the user): the SDK's building
    blocks for instruments (oscillators, envelopes, filters), until an instrument needs them.
  - [ ] 6a. MIDI over the network (RTP-MIDI with AppleMIDI sessions, mDNS) and the board as a
    USB MIDI device (the full-speed OTG controller swapped onto the USB-C; a CDC console beside
    it): designed (§23); decided (the USB-C swap, a test ID, invitations accepted). The USB
    device done (step 2: `usb device on|off`, `usb/device/mode`, cables as `usbdev` ports, a shell
    on its serial port; tried with the user's PC). Network MIDI done (step 3: `midi net`,
    `midi/net/*`, sessions as `net` ports, `_apple-midi._udp`, `tools/bmds-applemidi`; fuzzed);
    the user's Mac and Windows to try, then the latency (step 4).
  - [x] 6c. The `system` MIDI port (`/dev/midi`), the `wavetable` synth always there, and a
    default route between them (§25). Steps 1-2 done (`system` is midi0 and `/dev/midi`,
    `wavetable` midi1, `system>wavetable` by default, the font warm at boot). Step 3 done:
    scheduled MIDI output (`time_ns`, `BMDS_MIDI_CANCEL`, `midiclock`), held notes let go at a
    close, libbmdsgame's `BMDS_GAME_MUSIC_MIDI_OUT`, Doom's `doom/music` (`midi` by default).
  - [x] 6d. The FM synth (§26, designed 2026-10-22, the user's request): a voice engine with the
    OPL's semantics (not an emulation; the goal about 5 µs a 2-operator voice a 64-frame block,
    a third of the wavetable's), Freedoom's GENMIDI bank (BSD-3, 12 KB) read in place from
    `/rom`, an `fm` port beside `wavetable`, and `synth/system` choosing the system synth, `fm`
    by default: MIDI with no card. Decided 2026-10-27: DMXOPL3 (and Freedoom's) bank in the ROM,
    one service run twice, benches first; the linear form after listening (the log form measured
    slower). Step 1 done: `FmSynth`, `Op2Bank`, the banks, `bmds-synthwav`, the benches (8.0 µs a
    voice-block, the wavetable's 9.9), tests and fuzzing; levels matched to TimGM6mb. Step 2 done:
    `SynthEngine`, the synth fd's `engine` (ABI, appended), `synth/fm-bank`, `synth -e`, MIDI
    files through FM, DMXOPL3 in `/rom`. Step 3 done: one service run as `fm` and `wavetable`,
    `synth/system` (`fm` by default) routing `system`, `midi/connect` empty by default, no font
    loaded at boot, a notification when the wavetable's first note loads it. Step 4 done: Doom's
    music through `fm` measured (its voice state moved to the TCM: 1 late period in 45 s beside
    Doom), a limiter and -4 dB; the media player plays MIDI files through `system`
    (`mediaplayer.md` §12). Made cheaper (2026-10-28): voices freed once inaudible, envelopes
    every 32 frames, Q31 gains, channels sharing a pan mixed together: d_runnin 200 → 134 ms a
    second of music (the wavetable's 149), d_doom2 184 (219); slow-attack pads, silent since
    step 1, sound again. Later: 4-operator voices, WOPL banks.
  - [x] 6f. Rendering ahead (§27, 2026-11-07, the user's idea): `BMDS_MIDI_ALLOW_LATENCY` (op 6,
    ABI appended) lets an fd's events be heard later; a built-in synth then writes a PCM ring
    below the presenter at that fixed latency (`BMDS_MIDI_LATENCY` says it), raising itself only
    while the ring runs low; real time otherwise, as before. `bmds_seq_config_t.allow_latency_us`.
    demo1 beside FM: tunnel 44 → 59 fps, fire 40 → 51, balls 45 → 56, no underrun.
  - [ ] 6e. The synth module (`synthmodule.md`, planned 2026-10-28, the user's use case): the
    board as a live sound module with no display; a performance of 16 parts, each a preset from
    any SF2 or SF3, only their samples loaded; a `module` port, two cores, reverb and chorus,
    later the board as a USB audio device, SFZ, streaming. Decided: performances in JSON, driven
    over SSH, voices and a voice mode (poly stealing, mono priority, legato) a part; later a web
    page on a web server for applications, and the mix out as AES67.
  - [ ] 6b. The patchbay (§24, outlined): a graph fd for programs, an audio graph (client to
    client in a period, devices' playback and capture), and `patchbay`, MIDI and audio wires.
    MIDI done: `patchbay` (drag or keys, kept in `midi/connect`, live); the graph fd waits for
    the audio graph, so its records are designed once for both.
  - [ ] 8. Media player (`mediaplayer.md`, planned; the user's choices 2026-10-09): `mplayer`, a
    GUI player for audio and MIDI files (video later), with saved playlists, a library by tags, a
    visualizer, a MIDI view, a toolkit Open dialog, and a tray controller while it plays hidden;
    designed in detail (§6), with a Qt-style system tray API that the volume control moves onto.
    Steps 1 (the pure parts) and 2 (the toolkit: `FileDialog`, `ComboBox`, `TabWidget`, the
    slider's release) done. Step 3 (the player: the playback thread, the window, Open and Add,
    keys, errors, one player, `mplayer.desktop`) built and tried on the board; the user's ear next.
    Step 4 (kept between runs: `mplayer.conf`, `playlist.m3u8`, Open and Save Playlist) built and
    tried on the board.
    Step 5 (the system tray: `TrayIcon` and the panel's `tray` item, the volume control moved onto
    it, the player's icon and hiding on close) built and tried on the board.
  - [x] The ROM (`rom.md`, planned 2026-10-09, the user's idea and layout): a read-only `/rom` in
    its own flash partition, mapped in place: standard icons (pre-decoded, drawn from flash) and
    the time zone database without a card; `Vfs::map()`, later programs' read-only `mmap()`
    without a copy. A new flash layout with it: a 2 MB recovery firmware, the 4 MB main one, a
    512 KB `/boot`, the rest the ROM. Before the player's step 3.
    Steps 1 (the format, `RomVolume`, `Vfs::map()`, the `bmds` icon theme, host-tested), 2 (the
    new flash layout on the board, `/rom` mounted, `rom`), 3 (icons drawn from the ROM by id,
    `bmds` the default theme) and 4 (time zones without a card) done.
  - [ ] Mixer window (`audio.md` §17, planned 2026-10-09): `mixer`, per-application levels (the
    device, each stream, system sounds, the MIDI synth's `synth/gain`); the volume tray icon's
    context menu (Mute, Mixer…). After the media player.
  - [ ] Speech (`speech.md`, planned 2026-10-12, the user's request): text to speech on SVOX
    Pico, the en-US voice read in place from `/rom`, the others a package; `say` (the speakers or
    a WAV file), a speech fd for programs (slots 114-115) and `bmds_say`. Steps 1 (Pico vendored,
    patched and fuzzed; `Speaker`) and 2 (`Voices`, `say`, the settings, the ROM; measured: 6×
    real time, a sixth of a core speaking, the voice kept in place) and 3 (slots 114-115, `bmds_say`,
    `progtest speech`, the `speak` example) done. Next: the voices package (step 4).
  - [ ] 9. Capture and `record` (after the loopback cable), then the pedal work. The Olimex's
    capture written (`audio.md` §29, 2026-12-21: the ES8311's own ADC, the jack's mic), not yet
    run on the board.
  - [ ] 10. AES67 and USB audio (after the network stack).
- [ ] Network (`network.md`, designed 2026-10-10; the user's requirements and decisions):
  Ethernet on `eth0`, vendored lwIP under the kernel's own BSD sockets (musl's Linux calls),
  sysconf for every parameter (`/etc` a pseudo filesystem over it), multicast first class, a
  real-time fast path (classifier, priority transmit queue, 1588 timestamps) for PTP and AES67,
  NTP and PTP in the kernel, SSH (keys and passwords, off by default) and SFTP for `sshfs`.
  - [x] 1. Driver (EMAC, IP101, rings, 1588 clock; no AV DMA channels on this chip): `net`, §14.
  - [x] 2. lwIP 2.2.1 (`NO_SYS`, our task and core lock, heap in PSRAM), DHCP/static live from
    sysconf, ARP, ICMP, IGMP over the MAC's 8 filters, `lo`, `ping`; flood-tested, §16.
  - [ ] 3. Sockets ABI, `linux.c`, DNS; BusyBox's network applets. Done (§19): the kernel's
    `Socket` (TCP, UDP, raw ICMP) with host tests, slots 96-107, `linux.c`, `NetStatus`,
    `/etc`, DNS (DHCP's servers or `net/dns/servers`, `net/hosts`), `ping NAME`; BusyBox built
    with `nc`, `wget`, `telnet`, `ping`, `nslookup`; on the board `progtest net`, the applets
    and names against the LAN, TCP about 20 Mbit/s each way through this host's Wi-Fi and 47
    over loopback; `alarm`/`setitimer` (slot 108, `programs.md` §18) for BusyBox `ping`,
    `nc -w`, `wget -T`. Left: checksum offload, a wired peer.
  - [x] 3a. The tray's network icon: `NetStatus` (public, change-driven: compared after each
    marked event, no timer), `net_watch` (slot 109), the panel's `NetworkStatus` (a drawn
    socket, the tooltip per interface, a menu with the lease's time left, Copy Address, Renew
    Lease), `panel/tray/network`; tray tooltips to 383 bytes and 12 lines, §20.
  - [x] 3b. The network in sysmon: `net.ethN` and `net.ip` (lwIP's heap, pools and MIB-II
    counts) in the registry, the System Monitor's Network tab and Overview line, `top`'s
    headline, §21.
  - [x] 4. NTP and mDNS: the kernel's NTP client (filter, selection, step/slew/frequency
    discipline, a poll from 64 s to 1024 s), `ntp`, `net.ntp` counters; lwIP's mDNS responder
    for `${HOSTNAME}.local` with conflicts and live renames; a hostname change renews DHCP;
    the parser fuzzed, §22-23.
  - [x] 5. SSH: Dropbear, passwords in sysconf, our own `sftp-server` (`network.md` §24-25): in `/rom`, the
    server a kernel service (`net/ssh/server`); a file manager's `sftp://` still to try.
  - [x] 5a. Crypto, measured (`network.md` §26-27): delayed ACKs within 40 ms (a 0.2 s stall
    per login); Dropbear's X25519 and Ed25519 on Monocypher (11-37 times TweetNaCl's); the AES
    and SHA engines in register mode (`bmds_crypto`, slot 112 `crypto`) under libtomcrypt, the
    board's client preferring AES-CTR. A login 1.03 s to 0.2 s; MPI and ECC not worth it.
    Then the TCP path (§28): 16-segment buffers, writers woken at half room, the EMAC's sent
    interrupt only now and then: SSH downloads 2.2 to 3.2 MB/s, uploads 1.7 to 2.3, raw TCP up
    2.9 to 4.6. The sampling profiler (`prof`, `tools/bmds-prof`, `sysmon.md` §9) found it.
    Then (§29): lwIP's heap in internal RAM and frames sent from it in place (the EMAC can't send
    from PSRAM), received checksums checked by the MAC (it can't insert them past 256 bytes), AES
    by DMA from 1 KB: SSH AES-CTR's CPU per MB down 334 to 297, up 308 to 270.
  - [x] 6. Real time: fast path, priority queue, timestamps, `netlat`. Design `network.md` §30: a
    real-time flow always sends and receives, however much TCP takes. Piece 1 built (§30a): the
    driver's bulk limits and receive reserve, a spinlock-only transmit path on uncached
    descriptors. Then (§30b) no frame lost under line-rate floods: receive interrupts masked while
    draining, and no flushing on an empty ring (it wedged the MAC's receive path for good).
    Hardening (§30c): a receive watchdog that resets the MAC, `tools/bmds-netstress`, the loss
    counters in `stats`, `eth0` on core 0 and real-time senders on core 1. Piece 2 (§30d-e): the
    classifier (host-tested, fuzzed) and `NetFlow` (UDP or EtherType; its own ring, depth and wake;
    headers built without lwIP, ARP snooped; departure stamps handed to the flow; the bulk limits
    set as flows open and close): 0 of 60000 real-time packets lost under TCP both ways and a
    90 Mbit/s flood, departure at most 217 µs. ICMP errors limited as Linux does (§30g). Piece 3
    (§30f, §30h): `BMDS_SO_FASTPATH`, `SO_PRIORITY`, `SO_TIMESTAMPING` with the error queue, on
    the board (`progtest rtnet`). Piece 4 (§30i): `netlat` and `tools/netlat-reflector`: the
    kernel path loses nothing under load, but a program can neither pace finer than the 1 kHz
    tick nor raise its threads' priority, so its receiver falls behind. Then (§30j,
    `processes.md` §3.12) real-time program threads: `SCHED_FIFO`/`RR` (slot 113) in a band
    under the drivers with Linux's 95 % budget, sleeps on a hardware timer (about 30 µs late):
    `netlat -r` lost 1 of 30000 under the full load (5953 before), its wake 37 µs at the median.
    The tails (§30k): datagram sockets no longer take lwIP's core lock in `poll()` or an empty
    receive, and the wake timer's interrupt is on core 1. Under the full load: 0 lost in 26 runs,
    driver to program 116 µs at the 99th percentile (1538 before), wake 56 µs (124).
  - [ ] 7. PTP, master and slave (BMCA): two boards alone elect a grandmaster. Design §31 (the
    grandmaster down: the protocol proven on a simulated network and against linuxptp; the
    leap-second file in `/rom`, `clock/leapseconds`). Step 1 done (§31a): the portable core
    (messages, BMCA, linuxptp's PI servo, the port with holdover), host-tested on a simulated
    network (lock within 251 ns at 1 µs jitter, election, failover without a step), fuzzed.
    Step 2 done (§31b): the 1588 clock stepped in one update; PPS out on GPIO26, the MAC's own
    from chip revision 3, before it (this v1.3 board) a GPTimer through the ETM, within 120 ns.
    Step 3 done (§31c-d): the service on core 1, `net/ptp/*`, `ptp`, `net.ptp.*`; the system
    clock follows a slave's ptpclock0, a master's follows NTP. Against `ptp4l` (software stamps):
    both roles and the takeover work.
    Step 4 done (§31e-f): `/dev/ptp0` (slot 116, Linux's PHC calls and ioctls in `linux.c`),
    `CLOCK_TAI`, IANA's leap-second list in the ROM and the `tzdata` package (`clock/leapseconds`,
    hash checked), `clock`'s `TAI:` line and `clock leapseconds`.
    Step 5 done (§31g): against `ptp4l`, both profiles, both roles, standing down and taking over;
    `ptp4l` sees the board's UTC offset valid on PTP's timescale. Fixed on the way: the servo
    steps a new master's first offset, a new parent's timescale is taken at once, NTP gets its
    rate back from PTP and takes a large rate error whole. Left: the grandmaster's tests;
    where to pick up, and the hardware wanted: §31h.
  - [ ] TLS for programs (`network.md` §35, designed 2026-11-16, for the user's review; asked for
    an IRC client): TLS in the kernel on a TCP socket (`tls_ctl`, slot 135), handshakes on a
    `tls` task, records in the caller's task, `poll` that never spins on half a record; libtls's
    API in the SDK, `tlsclient`; `libbmdshttp` (HTTP for programs from the kernel's own parser,
    not a slot) with angel moved onto it; then the IRC client. Step 1 done (§35h): `TlsSession`
    (`pkg` on it), certificates' dates checked at last (IDF's default skipped them), renegotiation
    off, `bench net.tls.handshake` (0.3-1.2 s, 2.5 KB of stack, 17.7 KB of PSRAM a session); TLS
    1.3 measured at 44.5 KB of flash, left off. Step 2 done (§35i): TLS sockets in the kernel
    (`tls_ctl`, slot 135; `Socket`'s session, the `tls` thread, `net/tls/*`, `net.tls` stats,
    `EKEYREJECTED`/`EPROTO`/`EBADMSG`), host-tested with a stand-in session, `progtest tls` and
    `tlslocal` (against `tools/tls-test-server`) on the board; +14.7 KB of flash. Step 3 done
    (§35j): `libtls.a` and `tls.h` (libtls's client API, 6 KB), `tlsclient` in `/rom/bin`, BusyBox's
    `wget https://` on the kernel's TLS (1.37.0-4), `progtest tlslib`. Step 4 done (§35k):
    `libbmdshttp.a` (bmds/httplib.h, 13 KB) on bmds_core's own parser, the redirect and range
    decisions shared with the kernel's fetcher (`Http::next()`), `progtest http`. Step 5 done
    (§35l): angel's `Http` on libbmdshttp (HTTPS; its own client gone), `TlsSocket` and
    `Socket::startTls()`; roots cross-signed by one the bundle lacks trusted (smtp.gmail.com).
    Step 6, the IRC client (2026-11-16, for the user's review): in bmds-apps (its
    `devplan/irc.md`: a GUI client of our own, a portable C++ core tested on the PC), released
    after the next BMDS release; what it needs here, a `ChatView` GUI class (`chatview.md`,
    approved 2026-11-16; step 1, the model, built: §7; step 2, the widget and the class, built:
    §8; step 3, guigallery's Chat tab and guitest, built: §9), and tabs for many pages
    (`tabs.md`, approved 2026-11-16: no 16-tab limit, a row that scrolls, badges, attention,
    close buttons, moving a page, the row hidden; the client's tabs by default; step 1, the
    row's scrolling and parts in `TabRow`, built: §7; step 2, the widget and the classes, built:
    §8; step 3, guigallery's Tabs tab and guitest, built: §9), and the input line's taken keys and
    cursor (`chatview.md` §10, built), a list's menu, `ChatView.find` and `LineEdit.pasteLines`
    for the client's step 5 (`gui.md` §4v, built; adding rows made linear: 2,000 in 0.3 s, not
    11.7), a label's clicks (§4w, built). Servers too (§37, 2026-11-17, the user's:
    "proper TLS server support in the kernel", for the VNC server's VeNCrypt): `BMDS_TLS_SERVER`
    and `BMDS_TLS_CLIENT_CERT` on `tls_ctl`, the board's own ECDSA certificate made on first use
    (`net/tls/server-keys`, `tls cert`), libtls's `tls_server`/`tls_accept_socket`, `progtest
    tlsserver`; +27 KB of flash.
  - [ ] HTTP serving for applications (the user, 2026-10-28; to plan): a web server in the
    kernel or the SDK that applications serve their pages and JSON APIs from, behind the system's
    users and passwords; first users the synth module's configuration (`synthmodule.md` §3h).
  - [x] Updates (`update.md`, the user's ask, 2026-10-13; fetching from a URL postponed): a signed `.bmup` package (firmware, ROM,
    recovery) pushed onto the card over SSH or copied there, checked, and applied by a recovery
    firmware in `ota_1`; `update check|apply|status`, `reboot recovery`; headless or graphical
    start to finish (the Updater, recovery's progress screen).
    - [x] Step 1: the package, `tools/mkupdate`, dev and release keys, `build update`, the version.
    - [x] Step 2: the recovery firmware (headless), `update check|apply|status`, `reboot recovery`,
      `tools/bmds-update`; resets at each stage tested (§11). Open: the IDF bootloader's fallback
      bug, one unexplained bad read.
    - [x] Step 3: recovery's screen ("Recovery Mode", the update's progress, a terminal; §13).
      Open: the keyboard tested by hand.
    - [x] Step 4: the Updater (`/bin/updater`, the `.bmup` type, the notification after; §15).
    - [x] App rollback (both firmwares on probation until they confirm), `update status`'s
      Recovery line; flash auto-suspend off (it faulted reads under load; §16).
    - [x] Step 5: the crash counter (3 in a row: recovery), Esc held at power on (§18), both
      tested on the board. Fetching from a URL postponed (the user's, 2026-10-14; planned in §17).
    - [x] Last: `ota_1` cut to 1.375 MB (recovery is 0.9 MB), `rom` 10 MB; `/boot` moved with its
      contents (§19).
  - [x] A ROM that changes (`rom.md` §12, the user's, 2026-11-18; done): files added and
    removed while running (`rom install`, `remove`, `compact`), taking effect at the next boot; a
    flat table of paths, each file's own alignment (up to the MMU's 64 KB), a log of tree versions;
    updates file by file in recovery, the system's files always written back; `rom` shows all of
    its metadata (§12h). Step 1 done (2026-11-18): format 2 (a log of tree versions, a
    flat sorted table, each file's alignment), `RomImage`'s reader and writer, `mkrom.py`, the
    volume, host tests and `rom_fuzz` (§12m). Step 2 done (2026-11-18): the tree for this firmware at boot,
    the firmware's manifest of system files, `rom info|ls|stat|map|log|diff|manifest|check`,
    the ROM's readers fuzzed (`romdata_fuzz`); open: SVOX Pico trusts its voice files (§12n). Steps 3-5 done
    (2026-11-18): `RomEditor` (changes into free space, one tree version each, a cut at any point
    safe), `rom install|remove|discard|compact`, updates merged file by file in recovery (the
    system's files written back, the user's kept); recovery without MIDI and the network (§12p).
    Then (2026-11-18, §12r): entries ready for compressed files, programs' read-only `mmap()` of
    ROM files in place (slots 137-138), `rom export|import`, a notification of pending changes,
    the installer's warning, packing compaction (`--full` too); `rom repack` in recovery (§12s).
    Next: kernel extensions (`extensions.md`, decisions open).
  - [x] `/cfg` on the card, `/boot` renamed `/flash` (`cfg.md`, the user's, 2026-10-14): the
    configuration on the card when there is one (no flash writes, so no audio stalls), else on
    `/flash`; no syncing; `/flash`'s writes held while audio plays. All three steps built and
    tested on the board (§5). Open: a boot without a card, tried by hand.
  - [x] Network filesystems (`netfs.md`, the user's, 2026-10-21): mounts served by programs,
    `sshfs` first (on Dropbear's client and SFTP). Step 1 done: volumes that lock themselves,
    called without the storage lock, reference counted (host-tested). Step 2 done: filesystems
    served by programs (slot 123, `fs_serve`; `progtest netfs`). Step 3 done: `sshfs` in `/rom/bin`,
    the VFS following a filesystem's own links (tried against the user's PC: 2.2 MB/s each way,
    faster than `scp`). `ssh-copy-id` in `/rom/bin` too. Step 4 done: `net/mounts`, kept mounted
    by a kernel service once the network is up, and a network mount's icon in the file browser.
    Step 5 done: sshfs's requests in parallel (4 workers; `ls -l` during a copy twice as fast).

## Release

- [x] Release (`release.md`, planned 2026-10-30 with the user; v0.1.0 published 2026-11-02): GitHub as the public mirror, a web
  installer on Pages (esptool-js, both chip variants), the card as a zip, releases signed with the
  dev key (no official key), `tools/release`, the licence and history audit, the README with
  scripted screenshots.
- [ ] Packages (`packages.md`, planned 2026-10-30 with the user): `pkg` and `.bmpk` in place of the
  card zip, apt/dpkg-like with dependencies and meta packages, repositories on the card or over
  HTTPS (GitHub Pages and release assets), several trusted keys (`keys/trusted.pub`, renamed),
  the board formatting the card, the first run.
- [x] Other people's packages (`thirdparty.md`, planned 2026-11-15 with the user): `pkg source
  list|add|remove` with trust on first use, built-in package-only keys (`keys/packages.pub`), the
  control panel's Software group, the SDK as a release tarball with `bmds_add_package()`, and the
  `jthwho/bmds-apps` repository (Minesweeper first) as the example and a default source. Done:
  step 1 (2026-11-15: `keys/packages.pub`, the bmds-apps key, `mkpkg keygen`); step 2
  (2026-11-15: `pkg source list|add|remove|show`); step 3 (2026-11-15: the control panel's
  Software page, `pkg source add --trust`); step 4 (2026-11-15: `tools/mksdk`, the SDK tarball
  in releases, `bmds_add_package()` and `bmds_add_repository()`); step 5 (2026-11-15: `bmds-apps`
  with Minesweeper, its release script and workflow; a shown window's size settable); step 6
  (2026-11-15: `jthwho/bmds-apps` on GitHub, v1 released, bmds-apps a default source). bmds-apps v3
  (2026-11-19): IRC and the VNC server, on BMDS 0.4.0.
- [ ] Preso (`preso.md`, planned 2026-10-30 with the user): decks in Marp's Markdown, themes in
  INI files with retro ones built in, transitions, notes over SSH, the clicker and pad through
  Controls, live demos from a slide; an SDK program on the card. Revised 2026-11-03: AngelScript
  animations and interactive pieces (script regions and `angel run` blocks, Manim's model,
  sandboxed, beats replayed for Previous) through `libangel`; a portable core with a platform
  layer, for a PC port on SDL3 later. Done: step 1 (2026-11-03: md4c vendored, the portable
  core's deck parser and model, `preso check`, `dist/preso`); step 2 (2026-11-03: layout and
  drawing in `paper`, fragments, presenting on BMDS with its own loop, reloading on save; the
  SDK's code colouring, `syntax_find` and `syntax_scan`, slots 133-134); step 3 (2026-11-03:
  pictures: backgrounds, splits, tiles, sizes, filters, palette dithering, a scaled-picture cache
  in 4 MB); step 4 (2026-11-03: the INI theme format with classes and Extends, six built-in
  themes (paper, vga, amber, green, classic, bbs), heading bands, frames and dividers, a glow and
  scanlines, `Scale=nearest` by whole multiples, `preso theme`); step 5 (2026-11-03: wipe,
  dissolve, pixelate, crt and type transitions as pieces the 2D-DMA copies, the overview, black
  and white screens, going to a slide by its number); step 6 (2026-11-03: `libangel` split from
  angel; script regions with beats among the fragments, Previous by fast-forward, deterministic
  time and random numbers, the runaway stop; the scene (objects, animations, `draw()`) drawn
  antialiased in native code, redrawing only what moved; the deck profile, sandboxed to the
  deck's folder, locked in `tests/preso/api.lock`); step 7 (2026-11-03: `angel run` blocks run on
  the step after their code into a pane; interactive regions entered by a key or a click, with
  `event()`, `tick()`, the pointer and widgets (Slider, Button, Toggle); sounds through
  libbmdsgame's mixer; `preso --trust`; the question before a deck's `run:` demos); step 8
  (2026-11-03: notes, a timer and the pace in the terminal Preso was started from, its keys moving
  the deck over SSH; the pointer's dot, ink, a pad's stick; the pad bindings wait for the user's
  pad); step 9 (2026-11-03: `run:` demos through the shell from the deck's folder, the deck's
  screen and pictures closed while one runs so it has the memory, the slide after when it ends);
  step 10 (2026-11-03: `preso export` to PNGs and `--posters`; kiosk mode, `--loop` and `auto`;
  the example decks in `dist/preso`, Preso's tour and the BMDS talk); step 11 (2026-11-03: in
  `bmds-standard`, the launcher (an Office category) and a start window with the file dialog;
  Edit colours Markdown's fenced code in its language and its HTML comments; Open With ▸ in Files
  and on the desktop, files typed by name first); step 12 (2026-11-04: the scene in angel too,
  every name of it `Scene...`, verbs on `scene`, animations methods of objects; angel's stage, a
  window that plays a scene script with Space and Left; scripts' files from their own folder;
  the guide's lesson 19); step 13 (2026-11-04: the arrow's seam fixed; heads of eight kinds at
  either end, bends and dashes; ellipses, arcs, sectors, regular polygons, stars, curves, numbers,
  axes and plots; copies, boxes, `nextTo`, `arrange`, `between`; more animations); step 14
  (2026-11-04: arrays, tables, graphs, code highlights and changes, braces, callouts, labels,
  updaters, paths, charts, the camera, icons, marks, confetti; the showcase deck); step 15
  (2026-11-05: the showcase in every theme: a region shrunk to fit draws its scene scaled, theme
  text at the theme's size; labels coloured to read on fills; faster code, grids and zoomed
  text; timed on the board); step 16 (2026-11-05: amber's and green's glow taken out). Checking
  the pad bindings waits for the user's pad.

## Ports

- [ ] M5Stack Tab5 (`tab5.md`, planned 2026-11-23): the first second board. The board abstraction
  first (control lines on IO expanders, numbered I²C buses with LP I²C, a display link that is an
  HDMI bridge or a DSI panel, rotation, input sources besides USB, `NetDevice`, a shared SDMMC
  host, codecs by board, releases by board), verified on the Olimex board; then the ST7121 panel
  in landscape and the Tab5 Keyboard, touch as a pointer, Wi-Fi through the ESP32-C6
  (esp-hosted on SDIO), power and battery, audio, and first-class tablet support. Done: step 1
  (2026-11-23: boards chosen by `BMDS_BOARD` with their own sdkconfig.defaults, `docs/boards/`,
  `BoardLine` and IO expanders, numbered I²C buses with LP I²C, `DisplayLink`); step 2
  (2026-11-23: rotation measured, the PPA chosen: changes turned in the present path); step 3
  (2026-11-23: the Tab5's board definition and document, `ioexp`); step 4 (2026-11-23: BMDS
  boots on the Tab5 to the serial shell; charging at 0.5 A keeps a laptop's USB up; SD without
  UHS-I or card detect, `sd rescan`; not yet tried with a card); step 5 (2026-11-23: DSI commands, `DsiPanel` with the ILI9881C,
  ST7123 and ST7121 sequences, the panel probed; the ST7121 shows the desktop in portrait; the
  backlight on a board-held PWM channel, `display/brightness`); step 6 (2026-11-23: the desktop
  landscape at 1280×720, turned by the PPA as it presents, `display/rotation`; full screen turned
  and scaled; open: underruns as a full screen starts, step 18); step 7 (2026-11-23: the Tab5
  Keyboard, BMDS's keymap with Aa and sym, its LEDs, hot-plugged; the locks the system's); step 8
  (2026-11-23: recovery on the Tab5, releases and the installer by board).

- [x] UI scale (`uiscale.md`, planned 2026-11-23, done 2026-11-24, Tab5 step 8b): one scale from the display's
  density for everything the system draws; sharp at any scale, programs' numbers kept.
- [ ] Tablet shell (`tablet-shell.md`, planned 2026-11-29): a tablet layout (`wm/tablet-mode`: auto, on,
  off): frameless windows filling the screen, a thin status bar that pulls down into a shade, Home's
  grid of applications, an overview of icons and titles; smooth scrolling and layouts that fit.

## Phase 8 — Self-Hosting

- [x] Scripting for children and amateurs (`scripting.md`, planned 2026-10-21): AngelScript in
  `angel`, an ordinary program, with the whole system (text screen, graphics, input, sound,
  files, network) as a frozen script API, and an IDE in the spirit of QBasic (F5 runs, errors in
  place, F1 help). Steps: C++ in the SDK; the runtime's core; text screen and system; graphics
  and input; sound; network; `CodeEdit` and the IDE; the debugger; the guide and examples.
  Steps 1-3 done (§10): C++ programs (`bmds-c++`, freestanding headers, the runtime in libbmds);
  AngelScript 2.38.0 vendored with our patches (float literals, top-level statements);
  `angel` in `/rom/bin` with the core API, `Console`, files and `run`/`output`, two examples in
  `/rom/share/angel/examples`; the script corpus and the API lock in the host tests. Step 4
  done (§11): `Window` and `Image` drawn on alike (24-bit, straight into the surface's buffers,
  fills and catch-up by the 2D-DMA, shown at `frame()`: 59 frames/s for a full 640 × 480
  redraw), colours, keys, the mouse and `Event`, `Game` in `Window.run()`, `setting()` and
  `notify()`; ellipses, polygons and flood fill in `libbmdsgame`; bounce, paint and snake
  examples. Step 5 done (§12): `Sound` effects, `playMusic`, `tone` and `beep`, QBasic's
  `play()` language on the synth (timed MIDI events, `MB` in the background), `say()`; a piano
  example, snake with sounds. Step 6 done (§13): `Socket`, `ServerSocket`, `UdpSocket`,
  `Http` (plain HTTP/1.1, redirects), `localAddress()`, `lookup()`; chat and fetch examples.
  Step 7 done (`editor.md`): `edit` and its AngelScript mode (checks as you type, F5 Run in an
  Output pane, Stop, F1 help, completion, templates), `angel --serve` and `--report-fd`. Step 8
  done (`editor.md` §17): the debugger, `angel --debug` and the IDE's Debug tab (breakpoints,
  stepping, the call stack, variables and watches, stops on uncaught exceptions). Step 9 done
  (§14, §15): the guide's fourteen lessons (Help ▸ Guide in `edit`), the Serpents and Rooftops
  games, and a fix for AngelScript's `foreach` over strings.
- [x] On-device text editor (`editor.md`, 2026-10-22): `edit`, on `TextDocument`, `TextEdit` and
  `CodeEdit`, one application for plain text (nine languages coloured), the angel IDE, and later
  C and C++; `TerminalWidget` for its Output (`/bin/terminal` onto it later, step 4b). Then the
  debugger (§17) and its window's place remembered (`editor/window`, `WindowPlacement`, §18).
- [x] GUI programs (`guiprograms.md`, designed 2026-10-22, the user's request): the toolkit as a
  service programs reach through a protocol in X11's spirit (a local connection or TCP through
  SSH, so applications can run remotely), with windows, widgets, menus, dialogs and a `Canvas`;
  windows resized, levels and an asked close for every application; angel's bindings to it (many
  windows, one loop, callbacks) and to the rest of the system (settings, notifications,
  processes, pads, audio, the clipboard). Step 1 done (§9): the protocol's spine (`gui_open`, the
  service, `Window`, `Box`, `Label`, `Button`, `LineEdit`, `libbmdsgui`, `guidemo` on the board).
  Step 2 done (§10): 36 classes from one schema (`sdk/gui/classes.def`, `tools/guigen.py`,
  `gui.lock`, `Describe`), windows and the asked close (Edit asks in place), controls and
  layouts, views (a terminal the program feeds), menus with shortcuts, dialogs and timers;
  `guigallery` uses every class, `sdk/tests/guitest.c` is the board test. Step 3 done (§11):
  images (`PutImage`), `Canvas` drawn through the protocol (`PutPixels`) or locally through a
  surface (`gui_canvas_surface`, slot 125; `SwapChain` under the surface calls), the clipboard
  (`Clipboard`, offers answered on request, the `Bytes` tag), and drops onto any widget
  (`dropTypes`, `dropped`; the toolkit's widget drop hook). Step 4 designed (§12), in four parts;
  4a done: `Notification` and `TrayIcon` (a `Menu` made under it is its menu); 4b done: the
  `SERVICES` extension (`Services`: names, messages, watches); 4c done: the `SHELL` extension
  (`Shell`: other programs' windows followed and acted on, icons, keys, launch feedback; panel and
  desktop windows; `gui/shell-clients`); 4d done: `guipanel`, a panel in C (start menu, window
  buttons, the tray through `bmds/tray.h`, a clock), and what it found missing (`Widget.geometry`,
  `contextMenu`, `wheel`; launch feedback for GUI programs; a tool button's icon). Step 4 done.
  Step 5 designed (§13), in three parts; 5a done: angel's GUI (`Window` the GUI's, games'
  surface renamed `Screen`; every class from `classes.def`, `app` with its loop and timers,
  `onEvent` callbacks, errors with their script line; the calculator example); 5b done: the
  one-line dialogs (`alert`, `ask`, `askText`, `chooseFile`, `chooseSaveFile`; a dialog's
  `owner` blocked while it is open), angel's `Image` as icons, the notes example; 5c done: a
  `Canvas` drawn with a `Screen`'s methods through its surface, `Screen.onEvent` in `app.run()`,
  `chooseColor`, `checked` buttons, the painter patching pictures off the 4-pixel columns, and
  the paint example with a Tools window. Step 5 done. Step 6 designed (§14), in three parts; 6a
  done: `Setting` (read, set, declared, watched, saved), `Process` (pipes, callbacks in the loop,
  ends by `SIGCHLD`), `system`, `DateTime` in any zone, `appDir()`/`dataDir()`, the loop's other
  sources, the System example; the SDK's `munmap` freeing a mapping by a short length. 6b done:
  `fs_watch` (slot 126, the VFS's folder watches for programs) and `FolderWatch`, `fileType()`,
  `openFile()` (the panel's new `open` service), gamepads and actions on a `Screen` (`controls`),
  Snake steering by actions. 6c done: `AudioPlayer` (decoded files played on a thread, paused,
  sought, tags), `mixer`, `Voice` (speech in the background, each text told when heard),
  `MidiPort`, the player example. Step 6 done. Step 7 done: the guide's lessons 15-18 (windows
  and buttons, a notes application, two windows, the system's services); Help and completion
  take the new names from `angel --serve`. Step 8 done: remote programs (`gui/listen` on the
  loopback, the cookie, `HOST:PORT` and `|ssh -W` displays; canvases sent as pixels), measured
  through SSH from the PC. Step 9 done (2026-10-26): `docs/gui-protocol.md` (every message) and
  `docs/gui-classes.md` (generated from the schema, checked by `gui_lock`).
- [ ] Compiler evaluation (TinyCC RV32 port vs. alternatives) and port.
- [ ] Assembler/linker producing BMDS executables on the device.
- [ ] Build the SDK examples on the device.
