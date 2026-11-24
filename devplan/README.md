# Development Plans

Design notes and implementation plans for BMDS subsystems. Write a plan here **before** implementing a non-trivial subsystem, and keep it up to date as the implementation changes.

- [`roadmap.md`](roadmap.md) — phased plan and progress checklist.
- [`foundation.md`](foundation.md) — Phase 0: project skeleton, core types, board definition, logging, boot.
- [`shell.md`](shell.md) — Phase 1: console abstraction, USB-Serial/JTAG console, line editor, shell, built-ins, log history.
- [`shell-language.md`](shell-language.md) — Phase 1b: stdin/stdout/stderr, pipes, redirection, the bash-subset shell language.
- [`terminal.md`](terminal.md) — Phase 1b/4: ANSI/VT and 24-bit color as first-class, terminal modes, HDMI screen model.
- [`time.md`](time.md) — Phase 2: the system clock (Linux-style: set, slewed and disciplined by sources), time zones, `date`.
- [`storage.md`](storage.md) — Phase 2: SD card driver and hot-plug, FatFs (exFAT) under the BMDS VFS, files in the shell, YMODEM transfer.
- [`programs.md`](programs.md) — Phase 3: executables (relocatable ELF), the loader, the syscall table (ABI v1-3), the SDK (static musl), push-and-run.
- [`protection.md`](protection.md) — memory protection: programs in U-mode, the PMP and PMA set by BMDS, a trap entry in front of IDF's, system calls by `ecall` through the same table (planned).
- [`distribution.md`](distribution.md) — Phase 3: the programs shipped on the card (`dist/` recipes, `tools/bmds-dist`), BusyBox.
- [`display.md`](display.md), [`windows.md`](windows.md) — Phase 4: HDMI, surface 0, the window manager, the terminal program, screenshots.
- [`gui.md`](gui.md) — Phase 4: the GUI toolkit, context menus, the panel and its launcher.
- [`input.md`](input.md) — Phase 5: USB host (TinyUSB, split transactions through the board's hub), HID boot keyboards and mice, the pointer.
- [`hotkeys.md`](hotkeys.md) — Special keys (volume, mute, media) and global hotkeys: named actions, bindings with defaults, user-configurable later (planned).
- [`sysmon.md`](sysmon.md) — The system monitor: CPU per core, task and process, memory, subsystem counters; `top`, system calls, a tray meter and a window (planned).
- [`json.md`](json.md) — JSON in `bmds_core`: a pull reader in constant memory and a streaming writer.
- [`bench.md`](bench.md) — one system benchmark: every benchmark registered by its component or a program's descriptor, `bench`, a JSON file a run, analysis on the host (step 1 built).
- [`random.md`](random.md) — the kernel's random pool: boot noise, `/boot/random-seed`, ChaCha20 for `/dev/urandom` and `getrandom`.
- [`pty.md`](pty.md) — pseudo-terminals: a terminal emulator as an ordinary program (with `/bin`, `programs.md` §17).
- [`filetypes.md`](filetypes.md) — what a file is (`file_type()`, by name then contents), opening files by `mimeapps.list`, every file on the desktop.
- [`files.md`](files.md) — copies' names, the trash (freedesktop.org's layout on every filesystem), `trash`, the desktop's Paste and Delete, the terminal's menu.
- [`clipboard.md`](clipboard.md) — copy and paste: typed offers, conversion, `clip`, `/dev/clip0`, the terminal's selection, OSC 52, vi; drag and drop (later).
- [`sysconf.md`](sysconf.md) — the system configuration: typed parameters, `sysconf`, watchers, the SDK's calls.
- [`filebrowser.md`](filebrowser.md) — the file browser: the toolkit's furniture and item views, `bmds_files`, folder windows in the panel, `files`.
- [`audio.md`](audio.md) — Phase 7: audio devices (ES8311 on I²S), the mixing engine, OSS `/dev/dsp` and native audio fds, real-time clients, decoders, MIDI and the synth.
- [`speech.md`](speech.md) — text to speech: SVOX Pico with its voices read in place from `/rom`, `say`, a speech fd for programs.
- [`format.md`](format.md) — formatting cards from the desktop: the blank card's question (notifications that ask), Format, Files' Format Card.
- [`mediaplayer.md`](mediaplayer.md) — the media player: audio and MIDI files in a GUI window, a playlist; video later (planned).
- [`synthmodule.md`](synthmodule.md) — the board as a dedicated sound module: no display, 16 parts loaded from any fonts' presets, two cores, effects, USB audio (planned).
- [`psramwindow.md`](psramwindow.md) — large PSRAM allocations through the MMU: scattered 64 KB pages mapped as one range, so fragmentation can't fail them (planned).
- [`keptstate.md`](keptstate.md) — what survives a reset: the log's last lines, a record of boots, the monitor's lows, highs and totals, the window history (built).
- [`release.md`](release.md) — releasing BMDS: the web installer, the card zip, `tools/release`, the audit, the README (planned).
- [`packages.md`](packages.md) — packages: `pkg` and `.bmpk`, apt/dpkg-like, from the card or HTTPS repositories, trusted keys, formatting the card, the first run (planned).
- [`preso.md`](preso.md) — presentations written in Markdown, Marp's format, retro themes, live demos; an SDK program on the card (planned).
- [`network.md`](network.md) — Phase 7: Ethernet and the IPv4 stack (vendored lwIP), BSD sockets, a real-time fast path for PTP and AES67, NTP, SSH.
- [`logging.md`](logging.md) — one log for the whole system: `syslog()` through `/dev/log`, `logger`, rotated files on the card.
- [`apps.md`](apps.md) — application folders (`apps/NAME.app`): found by looking, every one a command in a virtual `/apps`, their data in the home.
- [`3d.md`](3d.md) — `libbmds3d`: software 3D for programs (our own API, not OpenGL), L8 first, PIE spans (planned).
- [`sequencer.md`](sequencer.md) — the SDK's sequencer: songs as patterns over scheduled MIDI, beat sync by heard time, live control (planned).
- [`demo.md`](demo.md) — BMDS Demo #1 (`demo1`): a demoscene-style demo of the system, 2D and 3D over techno, speech (planned).
- [`controls.md`](controls.md) — gamepads, and actions with keyboard and pad bindings for every application, changed in one standard editor.
- [`controlpanel.md`](controlpanel.md) — Settings, the control panel: every sysconf setting in grouped pages, like the Mac's System Settings (planned).
- [`scripting.md`](scripting.md) — AngelScript for children and amateurs: `angel` with the whole system as a frozen script API, and an IDE like QBasic's (steps 1-9 built).
- [`editor.md`](editor.md) — the editor: `TextDocument`, `TextEdit` and `CodeEdit` on top, syntaxes as data, a terminal widget, and `edit`, one application for all text (the angel IDE its AngelScript mode; steps 1-5 built).
- [`guiprograms.md`](guiprograms.md) — GUI programs: the toolkit as a service programs reach through an X11-style protocol (local or remote, C and angel alike), and angel's bindings to the whole system (design).
- [`games.md`](games.md) — surfaces for programs (windowed or full screen, Alt+Enter), the SDK's game library, Blocks, Doom, Solitaire.
- [`vnc.md`](vnc.md) — remote desktop: the display's output off with the desktop running, screen capture by changed tiles, injected input, `image_encode` into memory; the VNC server in bmds-apps (planned).
- [`io.md`](io.md) — I/O: every pin's wiring, owner, routing and level; claims by every driver; `/bin/io` and `io` for GPIO, muxing and UART/I²C/SPI ports on chosen pins; `/dev` nodes with Linux's ioctls (planned).
- [`tab5.md`](tab5.md) — the port to the M5Stack Tab5: the board abstraction it needs (lines on IO expanders, DSI panels, rotation, `NetDevice`), the panel and its keyboard first, Wi-Fi through the C6, power, tablet support (planned).
- [`uiscale.md`](uiscale.md) — the UI scale: one factor from the display's density for everything the system draws (HiDPI panels).

## Plan Document Template

Each subsystem plan (`devplan/<subsystem>.md`) should cover:

1. **Goal** — what this subsystem provides and why.
2. **Interface** — the public API (kernel-internal and, if any, userspace/ABI surface).
3. **Design** — structure, data flow, execution contexts (ISR / task / hot path), memory spaces used.
4. **IDF usage** — which ESP-IDF layers it builds on, which it replaces, and why.
5. **Resource budget** — expected RAM (per MemSpace), IRAM, flash, CPU; then measured numbers once implemented.
6. **ABI impact** — any userspace-visible surface and how it complies with `docs/ABI.md`.
7. **Testing** — host tests, target tests.
8. **Open questions / future work.**
