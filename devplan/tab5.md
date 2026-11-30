# Port: M5Stack Tab5

Planned 2026-11-23. The first port of BMDS to a second board: the M5Stack Tab5 (SKU C145/K145), an
ESP32-P4 tablet, with its Tab5 Keyboard (SKU A164) attached. Order of work, as asked: the LCD and
the keyboard first, then Wi-Fi (ESP32-C6), then the rest of the board (battery, charging, audio,
camera), then first-class tablet support (touch gestures, an on-screen keyboard, rotation).

Doing this port is also how BMDS gets a real board abstraction: today there is one board, and
several subsystems are shaped around its parts (an HDMI bridge, an Ethernet PHY, one codec, SoC
GPIOs for every control line). §3 lists that work; it lands first and is verified on the Olimex
board before any Tab5 feature depends on it.

## 1. Goal

- One BMDS source tree, two boards, each built from its own `BMDS_BOARD` (separate images, the
  update package's board check already refusing the wrong one).
- On the Tab5: the desktop on the built-in 720×1280 panel, the keyboard as a first-class
  keyboard, touch as a pointer, Wi-Fi through the C6, the battery shown and charged, audio, and
  the tablet usable without the keyboard.
- No board's facts outside `components/bmds_board/` (CLAUDE.md). No Tab5 special cases in
  generic code: what differs is a board field or a driver chosen by one.
- Prime Directive 1 holds: the program ABI's 1280×720 limit stays until §8's decision, so the
  first Tab5 desktop is landscape 1280×720 (§3.5).

## 2. The board (facts gathered 2026-11-23)

Sources: the official schematic (5 pages, read at 300 dpi), M5Stack's product page and revision
table, M5Tab5-UserDemo, esp-bsp `bsp/m5stack_tab5` v1.3.3, M5GFX/M5Unified, the keyboard's
firmware (`M5Tab5-Keyboard-Internal-FW`) and its I²C protocol PDF; plus our unit read with
esptool and its factory firmware's boot log. **(unconfirmed)** marks what still needs the board.
The facts are in `docs/boards/m5stack-tab5.md` since step 3; this section keeps the open
questions and the IC list's plan.

**Our unit:** ESP32-P4 **v1.3** (eFuse block v0.3), 16 MB flash, 32 MB PSRAM (AP, 200 MHz hex
mode), 40 MHz crystal, MAC e8:f6:0a:e3:0c:ee. Display **ST7121** (touch firmware version 1: the
2026-04-28 production change). The chip is the Olimex board's: same revision, same
`ESP32P4_SELECTS_REV_LESS_V3`, same flash and PSRAM, so the chip half of `sdkconfig.defaults`
carries over. (M5GFX already knows a "Tab5X" on v3 silicon; not ours.)

### 2.1-2.5 Buses, lines, display, keyboard, Wi-Fi, the rest

Moved to the board's document, `docs/boards/m5stack-tab5.md` (step 3), with the pin map and the
connectors.

### 2.6 Solved: the USB-C connection cycling (2026-11-23, step 4)

With the factory firmware the computer saw `303a:1001` drop and come back every 3.6 s (2.7 s up,
0.9 s down), from the moment it was plugged in; it went on with the chip in its ROM bootloader
and with BMDS, and stopped when a write to 0x44 set nCHG_QC_EN high. **The charger:** at 1 A
the IP2326 (boosting 5 V to the 2S pack) draws more than a laptop's USB port gives, VBUS sags,
the link drops, charging stops, VBUS recovers, again. The battery keeps the board running
through it (no reset). M5Stack's firmware charges at 1 A; BMDS's power-on steps charge at 0.5 A
(no drop in minutes since). Faster charging from a charger that can give it is the power service's
(step 11). Not ModemManager, and not the charger's DM/DP (unconnected).

### 2.7 Every IC on the board

From the schematic's parts (every `U`, crystal, active switch and connector to a module), and the
keyboard's. "Driver" is what BMDS needs: **new** (a driver to write), **line** (a board line, §3.2),
**chip** (BMDS or IDF already has it), **none** (no software).

| Ref | Part | What it does | Interface | Driver | Phase |
|---|---|---|---|---|---|
| U1 | ESP32-P4NRW32 | the SoC, 32 MB PSRAM in package | — | chip | A |
| U3 | XM25QH128CHIQ | 16 MB flash (on ESP_LDO1) | SPI flash | chip | A |
| X1 | 40 MHz crystal | SoC clock; no 32 kHz crystal | — | none | — |
| U5 | SY8089AAAC | the P4's core DC-DC (VDD_HP), enabled by the P4's EN_DCDC | — | chip | — |
| U6 | PI4IOE5V6408 | IO expander 0x43 (antenna, speaker, EXT5V, LCD/TP/camera reset, HP_DET) | system I²C | **new** | A |
| U7 | PI4IOE5V6408 | IO expander 0x44 (C6 power, USB-A 5 V, power-off, charger) | system I²C | **new** | A |
| U2 | ESP32-C6-MINI-1U | Wi-Fi 6 / BLE / 802.15.4 coprocessor, esp-hosted slave | SDIO 4-bit, EN GPIO15, IO2 to GPIO14 | **new** (hosted) | C |
| U38 | LPW5209AB5F | C6 supply switch (WLAN_PWR_EN) | — | line | C |
| U29, Q6 | TPG619C6, CJ2101 | RF switch: internal antenna or MMCX | 0x43 P0 | line | C |
| — | LCD module (ST7121 TDDI here; ST7123 or ILI9881C + GT911 on others) | 720×1280 panel and its touch | MIPI-DSI 2 lanes, I²C 0x55 (0x14), INT GPIO23 | **new** | A, B |
| U8 | ME2212 | backlight boost (LED string, ~26 mA set by R25) | EN = GPIO22, PWM-dimmed | **new** (LEDC) | A |
| — | Camera module, SC2356 (SC202CS) | 2 MP camera | MIPI-CSI, SCCB 0x36 | **new** | later |
| X2 | OT201624MJBA4SL | camera's 24 MHz MCLK oscillator | — | none | — |
| U35 | SN74LVC1T45 | MCLK level shifter to 1.8 V | — | none | — |
| U36 | TXS0102 | SCCB level shifter to 1.8 V | — | none | — |
| U9, U10, U11 | ME6211 (U9 not fitted), 1.8 V, 2.8 V | camera rails, always on | — | none | — |
| U19 | BMI270 | 6-axis IMU, on the standby rail (powered while off); INT1 only to the wake line, INT2 and the aux bus unused | system I²C 0x68 (through Q13 shifters) | **new** | D (rotation), C (wake) |
| U39 | CN809R | supervisor that powers the IMU from VDD_STBY | — | none | — |
| U14 | ES8388 | playback codec; LOUT1/ROUT1 to the jack and the amplifier; its inputs (LIN/RIN) and OUT2 unconnected | I²C 0x10, I²S | **new** | C |
| U13 | ES7210 | 4-channel ADC: MIC1/2 the two mics, MIC3 the left output's loopback (echo reference), MIC4 the headset mic; INT unconnected | I²C 0x40, I²S TDM | **new** | C |
| U16, U17 | MSM381A3729H9BPC | analog MEMS microphones | to the ES7210 | none | — |
| U15 | NS4150B | 3 W mono class-D amplifier to the speaker pads | SPK_EN (0x43 P1) | line | C |
| U12 | ME6211 3.3 V | AUDIO_VDD | — | none | — |
| — | PJ-342 jack | headphones and headset mic; HP_DET switch | 0x43 P7 | line | C |
| U18 | SIT3088 | RS-485 transceiver, 120 Ω by switch S2 | UART TX 20, RX 21, DE/RE GPIO34 | **new** (`io` port, RS-485 mode) | later |
| U20 | IP2326 | 2S boost charger from 5 V; DM/DP unconnected | CHG_EN, nCHG_QC_EN, CHG_STAT | line | C |
| U31 | INA226 | battery voltage and current (5 mΩ); ALERT unconnected | system I²C 0x41 | **new** | C |
| U28 | PMS150G-U06 (custom firmware) | power MCU: power button, main power gate, green LED, wake | PWROFF_PULSE (0x44 P4), wake by E_TRG | protocol | C |
| U30 | RX8130CE | RTC with alarm (wakes the board through U28); backup cell BT1; FOUT unconnected | system I²C 0x32 | **new** | C |
| U37, Q9, Q10 | SSP61CC3002MR | turns the battery buck off while external 5 V is present | — | none | — |
| U21 | MP4560DN | SYS_VIN (6-24 V from M-Bus or RS-485) to 5 V | — | none | — |
| U24 | SY8113IABC | battery to 5 V (enabled by the power MCU) | — | none | — |
| U4, U22 | SY8089AAAC | SOC_3.3V; VBAT_OUT (~3.3 V on M-Bus) | — | none | — |
| U25 | ME6239A33 | VDD_STBY (RTC, IMU, power MCU) | — | none | — |
| U33, U34 | MAX40200 | ideal diodes: USB-C or SYS_VIN 5 V | — | none | — |
| U23, U26 | LPW5209AB5F | main 5 V gate (MPWR_EN); EXT5V (Grove, M-Bus, side header) | U26 by EXT5V_EN (0x43 P2) | line | C |
| U27 | MT9700 | USB-A VBUS switch, current-limited (no fault line) | USB5V_EN (0x44 P3) | line | A (keyboards on USB-A) |
| U32 | CH9102F | USB-UART on the USB-C, **not fitted** | — | none | — |
| D1, D2, D5, D20-D27 | ESD0524P, SM712, PESDNC2FD3V3B | ESD protection | — | none | — |
| Keyboard U2 | STM32F030C8T6 | key matrix scanner, I²C slave 0x6D (loader 0x54) | keyboard I²C, INT GPIO50 | **new** | A |
| Keyboard U3 and its twin | WS2812E-1313 | two RGB LEDs, driven by the keyboard's MCU | registers 0x60-0x65 | (in the keyboard driver) | A |
| — | battery pack | 2S Li-ion, NP-F550 form | J12 | none | — |

So the drivers to write are: the IO expander, the ST712x panel and touch (and ILI9881C, GT911),
the backlight, the keyboard, esp-hosted, the ES8388, the ES7210, the INA226, the RX8130CE, the
BMI270, the power MCU's off pulse, RS-485 as a port, and later the SC2356 camera.

## 3. The board abstraction (lands first, verified on the Olimex board)

### 3.1 Board selection and per-board configuration

- `BMDS_BOARD_M5STACK_TAB5` in `components/bmds_board/Kconfig`, `boards/m5stack_tab5/`.
- **Built (step 1):** the `BMDS_BOARD` CMake variable (`cmake/board.cmake`) layers
  `components/bmds_board/boards/<board>/sdkconfig.defaults` between the repository's defaults
  and a project's own, for the OS and recovery; a board other than the default keeps its
  `sdkconfig` in its build folder, and a folder configured for one board refuses another's.
  `tools/release` names the board's file (one board, `BOARD`). The Olimex board's file holds only
  its Kconfig choice: a fresh configuration came out identical to the one before.
- The Tab5's file: its choice, SDIO on (§3.8), and keeping `BOOTLOADER_FLASH_XMC_SUPPORT` (its
  flash is an XMC XM25QH128C; `sdkconfig.defaults` names that option as the next to drop to fit
  the bootloader, which this board can't).
- **Built (step 1):** `docs/HARDWARE.md` is `docs/boards/olimex-esp32p4-pc.md`, with an index
  (`docs/boards/README.md`); the README and CLAUDE.md name both boards.

### 3.2 Control lines anywhere (`BoardLine`)

`GpioLine` can only name an SoC GPIO; on the Tab5 nearly every reset and enable is an expander pin.

- **Built (step 1):** `BoardLine { gpio | expander + pin, activeLow, openDrain }` replaces
  `GpioLine` (`expanderLine()` makes one); `openDrain`: not asserted, the line is let go to its
  pull (LCD_RST). `Board::expanders` (chip, bus, address; at most 4) and `Board::powerOn`
  (line, level, wait: run in order by the `lines` boot stage, after `i2c`, before any driver).
  Compile-time checks: a line names a GPIO or a listed expander, never both.
- **Built (step 1):** `IoExpander` (bmds_drivers) with `Pi4ioe5v6408`: its registers read at
  attach (a restart without a reset leaves it as it was) and kept, a write only when one changes,
  the level before the direction. `BoardLines::set()`/`isAsserted()` drive either kind; the SD
  card's power and detect, the Ethernet PHY's reset, the USB hub's reset and VBUS, and the codec's
  power use them. Storage is sized by the board (the Olimex: +24 bytes of internal RAM in all).
- The expanders' lines go into `io`'s pin model (`devplan/io.md`) as their own chips
  (`ioexp0`, `ioexp1`), so `io` shows and, by force, drives them. **Built (step 3), smaller:**
  `BoardExpander::pins` labels each wired pin, and `ioexp` (bmds_drivers: `io` is in bmds_io,
  below the drivers) shows every expander pin's wiring, direction and level now. Holders and
  forced changes in the claim registry, and the I/O Manager window, wait for a need: today each
  line has one driver, and an expander line claims no pad.
- Inputs that can't interrupt (HP_DET, CHG_STAT): read when something asks, or by the power
  service's slow tick (§6), never a poll of their own.

### 3.3 Numbered I²C buses

`BoardI2c` is an enum of two (Main, Ext). Make it a list (`i2c0`...), each device naming its bus by
index, with the **LP I²C controller** as a kind (GPIO0/1 are LP IOs; the two HP controllers go to
the system bus and Grove). `bmds_io` already lists `lp-i2c0`; the bus driver needs it.

**Built (step 1):** `Board::i2c` is a list (at most 3), each with its purpose for `io`; devices
name their bus by number; `lowPower` puts a bus on the LP controller (IDF's `LP_I2C_NUM_0`, the LP
clock, claimed as `lp-i2c0`). The LP path is untested until the Tab5's keyboard (step 7): the
Olimex has no free LP IOs on a connector.

### 3.4 Display outputs: bridge or panel

- `Display` holds a `DisplayLink` instead of an `Lt8912b`: `HdmiBridge` (the LT8912B, modes,
  EDID, today's code moved) and `DsiPanel` (fixed timing, an init sequence, reset, backlight).
- **DSI commands:** `Scanout` has no LP command path. Add DCS/generic short and long writes (and
  a read, for the panel ID) before video mode starts: the panel's init sequence as a rodata table.
- `BoardDisplay`: the link kind; for a panel, a list of candidate panels, each with a probe, its
  timing, its init table, and its touch controller. The Tab5's three panels are three entries; the
  probe (`docs/boards/m5stack-tab5.md`, "Display and touch") picks one at boot and logs it.
- **Backlight:** `Backlight` (LEDC PWM from a board line), `display/brightness` in sysconf, off
  with the display. Not on HDMI.
- Raise `Scanout`'s 1080-line cap to the board's largest mode.
- The display command, settings page and labels show modes and EDID for a bridge, the panel's
  name and brightness for a panel ("HDMI output" text becomes per link).

**Built (step 1):** `DisplayLink` (name, kind, `attach`, `prepare` before the video, `started`
after, `setOutput`, `ddcBus`); the LT8912B is one, `Display` drives whichever the board names
(`BoardDisplay::link`) and `bridge()` is null for anything else; `monitor()` is `NotSupported`
without a DDC bus. The `display` command and `display regs` say so instead of assuming the bridge.
The scan takes 1280 lines. **Moved to step 5**, where a panel can test them: the DSI command path,
`DsiPanel` and its board fields, the backlight, and the settings page's per-link text.

**Built (step 5):** `Scanout::dcsWrite()`/`dcsRead()` in low power, from `Config::onLinkUp` (the
link up, the video not; at a start and at every rebuild, told which), each wait bounded (the host's
own timeouts are off). `DisplayLink` gained `linkUp()`, `stopped()` and `fixedTiming()`;
`DsiPanel` (`BoardDisplayLink::Panel`) probes `BoardDisplay::panels` in order over I²C, sends DCS
01h and its model's command stream (a rodata byte stream: `count, command, parameters`, or a
pause), and lights the backlight once the video runs. A panel takes its own timing only:
`Display::start()` uses it whatever `display/mode` says, `show()` of another size is
`NotSupported` (the full-screen presenter: step 6). The backlight: `BoardDisplay::backlight`,
`backlightHz`, `backlightPwm`, held through `SystemPwm` (bmds_io: a driver's hold on `io/pwmN`'s
channel, refused to the setting and `/dev/pwmchip0` meanwhile); `display/brightness`. `display`
shows the panel, its timing and the backlight. Recovery stays on the serial console on a panel
of another size until step 8. The settings page's per-link text waits for step 6's desktop.

### 3.5 Rotation

The panel is portrait; with the keyboard the Tab5 is used landscape. The 2D-DMA can't transpose,
so the scan can't rotate.

- **Plan:** the desktop's surface is landscape 1280×720 (exactly today's, so no ABI change), and
  the present step rotates into the portrait scan buffer, **only the changed rectangles**.
- How to rotate is measured first (step 2): the PPA's SRM rotates but is slow (14.8 Mpixel/s at
  1×: a whole frame is 62 ms), a PIE transpose of 16×16 blocks on the CPU, or the two together.
  A full-screen program frame (a game at 60 Hz) is the hard case: its presenter rotates while it
  scales.
- `display/rotation` (0, 90, 180, 270) in sysconf; touch coordinates go through the same
  transform. Portrait use waits for §8's decision.

**Measured (step 2, 2026-11-23, the Olimex board, its 720p desktop scanning):**

`bench run display.rotate` (results in `bench-results/e8f60ae2e222/`), RGB888, a 1280×720
landscape picture turned into a 720×1280 one, PSRAM to PSRAM, medians of 20:

| Block | PPA (SRM, 90°) | CPU (C, 16×16 tiles, written back) |
|---|---|---|
| 1280×720 (the screen) | 62.3 ms | 176.5 ms |
| 640×480 (a window) | 20.7 ms (unturned copy: 20.7) | 40.7 ms |
| 256×256 | 4.5 ms | 6.8 ms |
| 1280×16 (a run of tiles) | 1.5 ms | 3.9 ms |
| 64×64 | 0.31 ms | 0.26 ms |
| 32×16 (one tile) | 0.075 ms | 0.046 ms |

The PPA turns at its copy rate, 14.8 Mpixel/s, exactly (every pixel checked); a job costs ~40
µs of its own. A CPU `memcpy` of the screen's bytes is 52 ms: the ceiling any CPU turn (PIE
included) could reach, a fifth better than the PPA while taking a core, so PIE isn't pursued.

How much the desktop changes (new counters `surface.damage_tiles`, `_tiles_max`, `_runs`:
32×16 tiles each present changes, and their runs along tile rows), driven with `win`:

| Use | Presents/s | Tiles a present | Runs a present | Pixels a present | PPA a present |
|---|---|---|---|---|---|
| Idle (the clock) | 1 | 6 | 4 | 3 k | ~0.4 ms |
| Pointer moving | 13 | 3.5 | 2.4 | 1.8 k | ~0.2 ms |
| Typing in a terminal | 9 | 46 | 2 | 23 k | ~1.7 ms |
| A terminal scrolling | 2 | 82 | 4 | 42 k | ~3 ms |
| Dragging a window's outline | 37 | 187 | 62 | 96 k | ~9 ms |
| Moving a window (redrawn) | 2 | 929 | 29 | 475 k | ~33 ms |
| The whole screen | | 1800 | 45 | 922 k | 62 ms |

**Chosen:** the PPA, turning only what changed, in the present path. The desktop draws into one
landscape 1280×720 buffer; each present turns its changed tiles, and the last present's (as the
surface's forward copy does now), into the back one of two portrait scan buffers, which swap at a
frame's start as today (8.3 MB of PSRAM against 5.5 MB). The CPU is free while the PPA turns. Runs
of tiles stacked with the same columns are merged into one job first (an outline drag's 62 runs
are two tall strips and two rows): the jobs' fixed cost is most of a drag's. Everything that reads
the desktop (screenshots, VNC) keeps reading the landscape buffer.

Costs this leaves: a whole-screen redraw shows ~4 frames later (62 ms), and a full-screen
program's frame can't be turned at 60 Hz this way (at most ~16 a second at 1280×720). Step 6
looks at the full-screen presenter turning while it scales (the SRM does both in one pass, ~30
Mpixel/s written when scaling up), or programs drawing portrait frames themselves.

**Later (decided with the user 2026-11-23): drawing into the turned buffer directly.** Once the
panel and keyboard work, the surface itself may take an orientation: its API kept in the
desktop's coordinates, mapped onto the portrait buffer. Fills and copies (scrolls, window moves,
the double buffer's forward copies) then cost nothing extra; the painter's strip pieces (text,
icons) need turned pixels (the PPA per piece, or rendered transposed into the strip); the
`patch()` writers need turned variants; programs' windows and full-screen frames are still turned
by the PPA; screenshots and VNC turn back on read; and the 4-pixel column rule falls on the
desktop's rows. Measure first: the pixels each kind of write makes in the scenarios above, and
how many writes miss the 4-pixel grid either way. Step 6 builds the separate turned buffer now.

**Built (step 6, 2026-11-23):** `Surface::Turn` (90, 180, 270 clockwise): a turned surface is
drawn into one buffer as seen and scanned from two turned ones; its presents wait for the last
swap, then the PPA turns this present's tiles and the last one's into the back buffer (runs of
tiles merged with those of the same columns below, `forEachTileRect()`, which the forward copy
now shares), and the swap is asked for. Drawing never waits for a swap; `shown()` and `drawn()`
(screenshots, VNC) read the picture as drawn. `display/rotation` (auto|0|90|180|270; the board's
`BoardDisplay::rotation` for auto: the Tab5's is 270, the keyboard holding the glass's bottom on
the left) turns a panel's surface 0, and `Display::timing()` is the desktop's view (1280×720), the
scan keeping the panel's timing. The PPA is shared now (its instances count, one job on it at a
time): the desktop's turn and a program's full screen use it together. A program's full screen on
a turned panel is a turned surface too, its rows scaled up to the screen's as they turn (by 16ths,
the whole picture each present: the scan can't repeat rows across a turn). `display stats` and the
counters `surface.turn_jobs`, `_pixels`, `_us`, `_us_max` show the turning.

Measured on the Tab5 (`win` driving the desktop, 2026-11-23), against step 2's estimates:

| Use | Presents/s | PPA jobs a present | Pixels a present | Turning a present |
|---|---|---|---|---|
| Idle (the clock changes a minute) | 0 | | | |
| Pointer moving | 5 | 1.7 | 2.5 k | 0.37 ms |
| Typing in a terminal | 5 | 1.1 | 26 k | 1.2 ms |
| A terminal scrolling | 4 | 1.7 | 26 k | 1.6 ms |
| Dragging a window's outline | 40 | 3.7 | 128 k | 10 ms |
| Moving a window (redrawn) | 4 | 3.5 | 425 k | 30 ms |
| The whole screen | | | 922 k | 62-68 ms |

A full-screen program: `surfdemo -F` (320×180 RGB888, 4×) 25 frames a second, none dropped (its
window, at 2×, 32); the Olimex's full screen is unchanged (60, RGB888 and L8).

**Open: underruns at a full screen's start on the Tab5.** Entering a program's full screen
underruns the scan once or twice (each resynced at once; `scanout.underruns` counts them, a
critical rule): while the program's surface is set up (a 2D-DMA fill of 2.7 MB at ~380 MB/s,
two whole-picture turns) and ~140 ms later (the window manager redrawing, the first frames
turning). The Tab5's scan reads 240 MB/s in its lines (80 MHz × 3 bytes) against the Olimex's
166 MB/s at 720p, so less is left; neither alone underruns (window moves, the desktop's start,
steady full-screen turning are clean), the fill and the PPA together do. Tried: the 2D-DMA's
writes at half the rate (level 7): 2 underruns in 3 starts, but full screen 25 → 14.5 frames a
second (the PPA writes through the same master); smaller bursts: no change; its reads regulated
too: worse, and an interrupt watchdog. Fixed on the way: a restart's drain of the DSI bridge's
FIFO now waits out the vertical blanking (the ST7121's 264 lines, 2.6 ms; 1 ms restarted the
frame out of step: `display output off` underran), and a turned surface fills its scan buffers
black only when a scaled picture leaves bands.

Window defaults: the turned desktop is 1280×720, the Olimex's own size, so nothing assumes more
room than there is; the panel's real constraint is its size for a finger (tablet mode, §7).

### 3.6 Input sources other than USB

- The keyboard decoder takes HID usages from anywhere: an `I2cKeyboard`-style source feeds the
  same `KeyEvent`s as USB, with its own keymap table. **Found in step 1:** nothing to change:
  `KeyboardDecoder` takes boot reports from any task (repeat and locks included), and
  `Input::key()` and `Input::attachKey()` are the USB driver's only ties. The Tab5 keyboard's
  driver (step 7) keeps the keys down as a boot report and feeds the same decoder.
- Touch: an absolute `PointerEvent` source first (§5), a real touch event later (§7).
- Recovery's "Esc held at power-on" works with the Tab5 keyboard; BOOT (GPIO35) held does too
  (`userButton`, unused until now).

### 3.7 Networking: one interface for every network device

`NetInterface`, `NetStack`, `NetFlow`, the stats and the commands use `EthernetDevice` directly.
Extract `NetDevice` (frames in and out, link state, MAC, statistics, the timestamping it can or
can't do); Ethernet and Wi-Fi both implement it. PTP stays Ethernet's (it needs hardware
timestamps). Defaults naming `eth0` become "the first interface up".

### 3.8 Sharing the SDMMC host

The SD card driver calls `sdmmc_host_init()`/`deinit()` for the whole host on every card change;
with the C6 on slot 1 that would tear down Wi-Fi. Initialise the host once (a small owner both
slots use) and add and remove the card's slot only.

### 3.9 Audio codecs by board

A codec factory switching on `BoardAudioCodec`; the clock plan behind `AudioCodec` (it is
ES8311's today, called from the generic device); the I²S port from the board. Separate DAC and
ADC chips, and an amplifier line, as board fields.

### 3.10 Releases, the installer and updates

The release matrix gets a board dimension (board × chip revision), file names carry the board
(`bmds-m5stack_tab5-p4r1.bmup`), `update/url`'s default names the running board, and the web
installer asks which board before flashing (both boards are the same chip, so it can't tell).
Recovery is built per board.

**Built (step 8, 2026-11-23):** `CONFIG_BMDS_BOARD_RELEASE_PREFIX` (the Olimex board's empty: its
published names and every installed board's `update/url` stay as they are; the Tab5's
`m5stack_tab5-`) names each board's files and its `update/url` default; `tools/release` builds every
board (`--board` to choose), `flash.json` names the board, `latest.json` is format 2 (boards), and
the installer asks which board (`release.md` §3b). Recovery on the Tab5: its screen landscape (a
turned surface needs `present()`: recovery now presents each redraw), the Tab5 Keyboard in it, the
panel's probe tried for half a second (recovery asked 150 ms after the start, before the touch
controller answered). Entering recovery: Esc held as the Tab5 Keyboard attaches (its queue is kept
at attach, a mode written only if it differs, so a key held through power-on arrives), or the board's
button (BOOT) held 2 s within 10 s of the start (it is a strap: held through reset it is the ROM's
download mode), on both boards.

## 4. Phase A: LCD and keyboard

1. **Board abstraction groundwork** (§3.1-§3.4, §3.6): selection, `BoardLine` and the expander
   driver, numbered buses with LP I²C, `DisplayLink` with the LT8912B behind it. The Olimex board
   must behave exactly as before: `display`, the desktop, audio, Ethernet, `update`.
2. **Measure rotation** (§3.5) on the Olimex board with a portrait surface: PPA, PIE, damage
   sizes from real desktop use. Record in `docs/platforms/esp32p4.md`; choose.
3. **Tab5 board definition:** pin table (every pad from the schematic, connectors M-Bus, J9,
   Grove, RS-485, STAMP), expanders and the power-on order, buses, SD card (slot 0, LDO 4).
   `usbDeviceOnConsole` false (I²S on GPIO26/27).
4. **Tab5 boots to the serial shell:** console, SD card, storage, programs. Without card detect,
   the card is found at boot and on `sd rescan`, and its removal by an I/O error (no polling).
   Check §2.6 here.
5. **The panel:** DSI commands, the ST7121 (ours) init and timing, the probe, backlight. Then the
   ST7123 and ILI9881C from the vendors' tables, marked untested until someone has one.
6. **Landscape desktop:** rotation in the present path; `display start; win start; panel` at
   1280×720 rotated. Window defaults that assume more room checked.
7. **The keyboard:** an LP I²C driver at 0x6D, normal mode; GPIO50's interrupt wakes it (no
   polling), it drains the FIFO and clears INT_STAT; our keymap (row, column → HID usage) with
   "Aa" as Shift (hold), caps lock on a double tap, "sym" as a Fn layer; the two LEDs show caps
   and sym. Attaching and removing it: an internal pull-down on GPIO50 makes the keyboard's
   pull-up an attach edge **(to verify)**; else probe at boot and on the first INT.
8. **Recovery on the Tab5:** the panel at 1280×720 rotated, the keyboard's Esc or BOOT.

## 5. Phase B: touch as a pointer

Before Wi-Fi only because it is small and makes the tablet usable without the keyboard: the
ST7121/ST7123 driver at 0x55 on GPIO23's interrupt (GT911 for the old panel, polled as the vendors
do), coordinates through the rotation, absolute `PointerEvent`s: a tap clicks, a long press is the
right button, a drag drags. The pointer's arrow hides while touch is the last input.

## 6. Phase C: Wi-Fi, then the rest of the board

**Wi-Fi** (its own section in `devplan/network.md` before work starts):

1. `NetDevice` (§3.7) and the shared SDMMC host (§3.8), verified on the Olimex board's Ethernet.
2. esp-hosted on the P4: **decide** between Espressif's host component (its SDIO transport and
   RPC for the Wi-Fi calls, with received frames handed to our lwIP instead of IDF's `esp_netif`),
   and our own driver for the hosted protocol on SDIO. The first is less code if its transport
   builds without IDF's lwIP; that is checked first.
3. `wlan0`: scan, connect (WPA2/WPA3), the network settings in sysconf (the passphrase kept as
   other secrets are), DHCP, `net`; the status and signal in the panel; the Settings page.
4. The C6's firmware: read its version at start; a version we ship and its update through
   esp-hosted's OTA (`update` carrying it); the antenna setting (internal or MMCX).
5. Power: the C6 off (WLAN_PWR_EN) while Wi-Fi is off.

**Power and battery** (a `devplan/power.md` first):

- A power service: INA226 voltage and current on a slow tick (also reads HP_DET and CHG_STAT),
  state of charge from voltage under load, charging from the current's sign; `power` command,
  a battery in the panel's tray, warnings and a clean shutdown at cut-off.
- Charge enable and current (CHG_EN, nCHG_QC_EN) as settings.
- `poweroff` and the panel's Shut Down: the card unmounted, then PWROFF_PULSE. Wake at a time
  through the RTC's alarm (below).
- Backlight dimming and off when idle; then CPU and peripheral sleep while the screen is off.
- USB-A VBUS (USB5V_EN) and EXT5V as switchable supplies.

**Audio:** an ES8388 driver behind `AudioCodec`, SPK_EN with the speaker, HP_DET switching
between speaker and headphones; ES7210 capture (BMDS has no capture path yet on either board).

**RTC:** an RX8130CE driver as a clock source for `devplan/time.md` (read at boot, set when the
clock is set by NTP or the user), its alarm as the wake-at-a-time for `poweroff`.

**IMU:** a BMI270 driver (it needs its config blob loaded at start, ~8 KB, kept in flash):
orientation for Phase D's auto-rotate, accelerometer and gyro for programs through a sensor
device (`/dev/imu0`, its own small plan), and wake on motion from off through INT1. It stays
powered while the board is off, so it is left in its lowest-power mode at power-off.

**Later:** the camera (SC2356 on MIPI-CSI, its own plan), RS-485 as a port in `io` (the UART's
RS-485 half-duplex mode with GPIO34 as DE), the Tab5X on v3 silicon.

## 7. Phase D: first-class tablet support (its own plan first: `devplan/tablet.md`)

- **Touch events** in the input model and the GUI protocol (contacts with ids, pressure if the
  controller has it), added to the ABI append-only; widgets and programs that don't ask get the
  pointer emulation of §5.
- **Gestures:** scroll by dragging in scrollable views, pinch to zoom where a view zooms, edge
  swipes for the panel and the window list, two-finger tap as the right button.
- **Touch sizing:** a touch mode (on while no keyboard or mouse is attached) with larger hit
  targets, menus and scroll bars; the panel and window frames sized for fingers.
- **On-screen keyboard:** an ordinary application on the public GUI API (no OS code knows it),
  which needs a public input-method interface: injecting keys and being told when a text field
  takes focus. Shown when a text field is focused and no hardware keyboard is attached; layouts
  as data.
- **Rotation at run time and portrait:** the BMI270 turns the desktop; portrait needs §8.
- Text selection handles and copy/paste by touch.

## 8. Decisions for the user

1. **Portrait and the ABI's 1280×720 limit.** Landscape 1280×720 is today's ABI and is what the
   Tab5 starts with. A portrait desktop (720×1280) breaks the documented "at most 1280×720" in
   `sdk/include/bmds/sys.h` and the GUI classes' limits. Widening an accepted range doesn't break
   a program that stays within it, but programs that sized themselves from the documented maximum
   would be wrong; it needs an explicit decision and an `ABI:` line (Prime Directive 1).
2. **Wi-Fi host side:** Espressif's esp-hosted host component with our lwIP (recommended if it
   builds without IDF's lwIP), or our own SDIO driver (§6).
3. **Panels we can't test:** ship the ST7123 and ILI9881C entries from the vendors' tables,
   marked untested, or only the ST7121 until someone reports another.
4. **One image a board** (recommended; the update check already enforces it) rather than one
   image detecting its board.

## 9. Steps and status

- [x] 1. Board abstraction groundwork (§3.1-§3.4, §3.6); `docs/boards/`; verified on the Olimex
  (2026-11-23: display, desktop on HDMI, audio, USB, SD card, Ethernet and `update` as before; a
  fresh configuration identical; host tests pass). The DSI command path, panels and backlight
  went to step 5, the expanders in `io` to step 3.
- [x] 2. Rotation measured and chosen (§3.5; 2026-11-23): the PPA, turning only the changes, in
  the present path. `Ppa::transform()` turns blocks; the SRM's DIG-734 workaround; the
  `display.rotate` benchmark; the surface's damage counters.
- [x] 3. Tab5 board definition, hardware document; its sdkconfig.defaults; expander lines shown
  (2026-11-23: `boards/m5stack_tab5/`, every pad and connector, the expanders' pins and the
  power-on steps, the three I²C buses with the keyboard's on LP I²C; `docs/boards/m5stack-tab5.md`;
  `ioexp`; the main and recovery firmware build for both boards, recovery from
  `build-recovery-<board>`. Not yet run on the Tab5: step 4).
- [x] 4. Tab5 boots to the serial shell with its SD card; §2.6 checked. (2026-11-23: boots, 0
  stages failed, the serial shell, programs from `/rom`, `/flash` formatted at first boot, the
  expanders set, the keyboard answering on LP I²C; §2.6 solved (charging at 0.5 A). SD: no UHS-I
  on this board (`BoardSdCard::uhs`: its pull-ups are on the fixed 3.3 V), `sd rescan`, and a card
  that stops answering a failed request's status taken as pulled out. 2026-11-29, with a card
  (SDXC 64 GB, 4-bit at 40 MHz): mounted at boot; pulled out, noticed at the first write that
  reached it (a listing in the cache doesn't), unmounted and /home back on /flash; `sd rescan` on
  the empty slot says no card, with it back mounts it again and /home and the apps return. IDF
  left D3 reserved after the slot's removal (a GPIO conflict warning at each init after the
  first): `stopHost()` gives it back. The controller staying up for slot 1 logs an E line at each
  removal (`host controller with slot registered`), as expected.)
- [x] 5. DSI commands, `DsiPanel`; the ST7121 panel and backlight; the other panels' entries.
  (2026-11-23: the probe finds the ST7121 at boot; `display start` at 720×1280, 64.6 Hz, lanes at
  1280 Mbps, the portrait desktop up and right by eye; no underruns or DSI errors in the scan;
  output follows. One underrun at the first `display output off` only, not seen again. The
  Olimex's HDMI unchanged. The backlight dims only to ~4 % of each period: under it no darker, at
  200 Hz, 1 kHz or 5 kHz alike (`display backlight HZ PERMILLE`, a test aid), and M5Stack's own
  firmware stops there too; `display/brightness` spans that range (`BoardDisplay::backlightMin`).
  Seen in portrait: the desktop's things are small for a finger: tablet mode's (§7).)
- [x] 6. Landscape desktop on the Tab5. (2026-11-23: the desktop at 1280×720 turned 270°, upright
  with the keyboard; a full screen turned and scaled, 25 frames a second; measured (§3.5). Left
  open, the user's call: an underrun or two as a full screen starts, step 18.)
- [x] 7. The Tab5 Keyboard. (2026-11-23: `M5Tab5Keyboard` in normal mode with BMDS's keymap: Aa
  Shift held, a tap the next key shifted, a double tap Caps Lock; sym the second legends and a Fn
  layer (F1-F12, Home/End/PgUp/PgDn, Insert); the LEDs Caps Lock (dim: a shift waiting) and sym.
  Woken by GPIO50's edges only (pulled down: a rising edge is the keyboard plugged in, a failed
  read its going). The locks are the system's now (`Input::locks()`, listeners), so Caps Lock on
  either kind of keyboard shows on both. `BoardKeyboard` in the board. Every check passed by hand,
  plugging it in and out too.)
- [x] 8. Recovery on the Tab5; releases, installer and update by board (§3.10), the main
  build's recovery image by board (`BMDS_RECOVERY_BIN`). (2026-11-23: §3.10's "Built"; a dev
  release of both boards checked; bmds0 updated (after the IRAM fix, docs/platforms). Not yet
  tried by hand: Esc held at power-on and BOOT held on the Tab5, and the installer in a browser.)
- [x] 8b. UI scale (`devplan/uiscale.md`, planned 2026-11-23; done 2026-11-24, its §9): the display's density sets one scale
  (`display/scale`, auto ~175 % on the Tab5, 100 % on the Olimex's monitor) that fonts, frames,
  menus, widgets, icons, the pointer and the terminal go through; programs' numbers kept (§8 of
  that plan has the user's decisions). Before touch, whose targets build on it.
- [x] 9. Touch as a pointer (§5). (2026-11-24: `PanelTouch` (`BoardTouch` in the board) on GPIO23's
  edges, a read every 250 ms only while a finger is down; the panel's point turned back through
  the display's turn. A tap clicks, a move past 8 logical pixels drags from where the finger went
  down, held still 500 ms clicks the right button; `PointerEvent::touch` hides the arrow until a
  mouse moves. The user: works, lands in the right place. The old panel's GT911 not done.)
- [x] 10. `NetDevice` and the shared SDMMC host; Wi-Fi through the C6 (§6; devplan/network.md §38: steps 1-12 done (the antenna, the tray, Settings, the C6's firmware: esp-hosted 3.1.0), the power saving (off by default: inbound 3 ms, not 78), saved networks (step 10), joining by itself (step 11), Settings' saved-network list (step 12); the tray's network menu waits
  for a programs' Wi-Fi interface, network.md §38.4).
  (2026-11-24: `NetDevice` (§3.7): Ethernet is one, in a registry the IP stack makes its interfaces
  from; the shared types moved to it; real-time flows and PTP stay Ethernet's (`kind()`); the
  default route follows the first interface up with an address. The SDMMC host (§3.8): IDF v6.1
  counts the slots itself (its host init finds a made controller, the last slot removed deletes
  it); the card driver no longer calls the host-wide `sdmmc_host_deinit()`. Both checked on the
  Olimex board: eth0's link, DHCP, mDNS, NTP, ping; the card and a rescan. Wi-Fi: the host
  driver's choice, below.)
- [x] 11. Power and battery (`devplan/power.md` steps 1-5: the battery, `power`, the ABI, the
  tray and Settings, power-off, low battery, idle dimming, the outputs; its step 6, sleep, waits
  for the RTC and IMU, steps 13-14).
- [x] 12. Audio (`devplan/audio.md` §28): 12a, ES8388 playback, the amplifier, headphones; 12b,
  ES7210 capture: capture streams, the ABI, OSS, `record`, real-time input, `audio loopback` (0.57
  ms through the converters). (2026-11-24. Not yet tried, nothing to hand: headphones and the
  headset mic.)
- [x] 13. RTC (RX8130CE) as a clock source and the wake alarm (`devplan/time.md` §10, 2026-11-24:
  the clock from it after a power-off, written as NTP or the user sets it; `poweroff -w`/`-a` by
  its alarm (its timer's pulse doesn't wake the board); `rtc`).
- [x] 14. IMU (BMI270, `devplan/imu.md`): 14a, the driver, `imu`, which edge is up, `poweroff -m`
  (2026-11-24: shaken while off, the board came on); 14b, `/dev/imu0` for programs: a timestamped
  stream in SI units from the FIFO, `imu_config`/`imu_status` (slots 151-152), 2026-11-25.
- [~] 15. Tablet support (`devplan/tablet.md`: planned 2026-11-25, the user's decisions in its
  §3; phases 1-5 (touch inside the system, touch mode, rotation at run time, the on-screen
  keyboard, touch for programs) done 2026-11-25; 6-7 to build).
- [ ] 16. Later: the SC2356 camera, RS-485 as an `io` port, the Tab5X.
- [ ] 17. After the panel and keyboard work: measure, then maybe draw into the turned buffer
  directly (§3.5, "Later").
- [ ] 18. The underruns as a full screen starts on the Tab5 (§3.5, "Open"): fills and turns kept
  apart while it starts, or the panel's refresh a little lower; then `scanout.underruns` stays 0.
  (2026-11-24: the turned scan is RGB565 on the link too (the bridge can't widen it on this chip
  revision, docs/platforms §4a'): window moves don't underrun, full-screen starts 1 in 5 (was 5 in
  3), during a turn; `display stats` counts what ran at each. 60 MHz flickered: kept 80.)
