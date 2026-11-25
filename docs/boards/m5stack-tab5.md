# Hardware: M5Stack Tab5

An ESP32-P4 tablet (SKU C145, K145 with the battery), with its keyboard accessory, the Tab5
Keyboard (SKU A164). BMDS's second board, being ported (`devplan/tab5.md`). All hardware facts
used by code come from the board definition (`components/bmds_board/boards/m5stack_tab5/bmds/boarddef.h`);
this document is the human-readable reference it is built from. Update both together. The pin
map below is the definition's `BoardPins` table.

> **Verification status.** From M5Stack's schematic (5 pages; the PDF has a text layer, and the
> parts were read from it and from 300 dpi renders), cross-checked against M5Stack's and
> Espressif's code for the board (M5Tab5-UserDemo, esp-bsp `bsp/m5stack_tab5` v1.3.3, M5GFX,
> M5Unified), the keyboard's firmware and protocol, and our unit (esptool, the factory firmware's
> boot log and I²C scan, 2026-11-23). **(unconfirmed)** marks what still needs checking on the
> board. Every IC on it, with what BMDS needs for each: `devplan/tab5.md` §2.7.

## Links

- Product page: <https://docs.m5stack.com/en/core/Tab5> (pin tables, the schematic, the revision
  table of panels).
- Keyboard: <https://docs.m5stack.com/en/tab5/Tab5_Keyboard>,
  <https://github.com/m5stack/M5Tab5-Keyboard-Internal-FW> (firmware, I²C protocol PDF).
- Code: <https://github.com/m5stack/M5Tab5-UserDemo>,
  <https://github.com/espressif/esp-bsp/tree/master/bsp/m5stack_tab5>, M5GFX
  (`src/board_detect/m5/pmic_ops.hpp`: the power-on order), M5Unified.

## SoC and our unit

ESP32-P4NRW32: two RISC-V cores at 360 MHz (pre-v3 silicon), 32 MB PSRAM in the package (AP, hex
mode, 200 MHz), 40 MHz crystal (no 32 kHz one: GPIO0/1 are the keyboard's). Flash: 16 MB XMC
XM25QH128C on ESP_LDO1, quad I/O.

Our unit: **v1.3** (eFuse block v0.3), MAC e8:f6:0a:e3:0c:ee, panel **ST7121** (touch firmware
version 1: the 2026-04-28 production change). The chip is the Olimex board's: same revision, the
same `ESP32P4_SELECTS_REV_LESS_V3` build. M5GFX knows a "Tab5X" on v3 silicon (chip revision 3.0
on), with 0x43 P3 as a "bottom Hat power" line: not ours, and **(unconfirmed)**.

## Buses and control lines

| Bus | Pins | Devices (7-bit address) |
|---|---|---|
| System I²C | SDA 31, SCL 32, 2.2 kΩ | ES8388 0x10, GT911 0x14 (old panels), RX8130CE RTC 0x32, SC2356 camera 0x36 (through a 1.8 V shifter), ES7210 0x40, INA226 0x41, PI4IOE5V6408 #1 0x43, #2 0x44, ST7121/ST7123 touch 0x55 (16-bit registers), BMI270 0x68 |
| Keyboard I²C | SDA 0, SCL 1 (LP IOs) | Tab5 Keyboard 0x6D, its IAP loader 0x54 |
| Grove (Port A) | SDA 53, SCL 54 | user's |

The system I²C also goes out to the RS-485 connector, the M-Bus and the STAMP pads: anything the
user plugs in shares it with touch and power. Our scan saw an unexplained device at **0x28**
**(unconfirmed: possibly the ST7121's second address)**.

IO expanders (PI4IOE5V6408). nRESET is on CHIP_PU; **nINT isn't connected**, so their inputs
can only be read, never wait on.

| Pin | 0x43 | 0x44 |
|---|---|---|
| P0 | antenna: low internal, high MMCX | WLAN_PWR_EN (C6 power) |
| P1 | SPK_EN (NS4150B amplifier) | — |
| P2 | EXT5V_EN (Grove, M-Bus, side header 5 V) | — |
| P3 | — | USB5V_EN (USB-A VBUS switch) |
| P4 | LCD_RST | PWROFF_PULSE (to the power MCU) |
| P5 | TP_RST | nCHG_QC_EN (low: 1 A charge, else 0.5 A) |
| P6 | CAM_RST | CHG_STAT (input; only marks trickle/CC) |
| P7 | HP_DET (input, headphones in) | CHG_EN |

Registers: 0x03 direction (1 = out), 0x05 output, 0x07 output Hi-Z, 0x0B pull enable, 0x0D pull
up/down, 0x0F input. **LCD_RST must be released as an input with its pull-up, never driven high**
(the panel's side has no pull-up and push-pull high upsets the I²C bus, per M5Stack). M5GFX's
power-on order is the reference (`pmic_ops.hpp`, `tab5_power_on`).

## Display and touch

- 5" IPS 720×1280, **native portrait**. MIPI-DSI 2 lanes; DSI PHY on on-chip LDO 3 at 2500 mV
  (the Olimex board's too). Backlight PWM on **GPIO22** (LEDC; 5 kHz in esp-bsp). No GPIO reset:
  LCD_RST and TP_RST are expander lines.
- Three panels by production date, told apart at run time (esp-bsp and the UserDemo agree):
  release TP_RST, probe 0x14 (ACK: **ILI9881C + GT911**), else read 0x55's 16-bit register 0 (3:
  **ST7123**, 1: **ST7121**). The keyboard demo drives GPIO23 high and sets 0x43 first, and sends
  DCS 0x01 before reading 0x55. **Found (step 5):** on ours 0x55 answers (version 1) with no DSI
  link at all, after the power-on steps alone; BMDS probes over I²C only (`BoardDisplay::panels`).
  The GT911 answers at 0x14 or 0x5D by GPIO23's level as it leaves reset: both are probed.

| Panel | Timing (pixel clock, H pulse/back/front, V pulse/back/front) | Init sequence |
|---|---|---|
| ILI9881C (2025-05) | 60-80 MHz; 40/140/40, 4/20/20 (keyboard demo: 80 MHz, 40/144/40, 4/20/108) | esp-bsp `disp_init_data.h` |
| ST7123 (2025-10) | 70 MHz; 2/40/40, 2/8/220; lanes 965 Mbps (keyboard demo: 80 MHz) | esp-bsp `disp_init_data_1.h` |
| ST7121 (2026-04, ours) | 70 MHz; 2/40/40, 20/24/200 (keyboard demo: 80 MHz, 20/24/220) | esp-bsp `disp_init_data_st7121.h`, UserDemo `esp_lcd_st7121` |

  Our pixel clock comes from 240 or 160 MHz by an integer: 70 MHz isn't one, 80 MHz is (M5GFX
  and M5Stack's keyboard demo use 80). BMDS takes the keyboard demo's timings and sequences
  (`DsiPanel`, `dsipanel.cpp`): the ST7121 at 802×1544 is 64.6 Hz, its lanes at 1280 Mbps (960
  needed at 24 bpp over 2 lanes, VideoModes' margin). The factory firmware scans 24 bpp on the
  ST712x panels; BMDS scans the turned desktop at 16 bpp (RGB565, 2026-11-24, `devplan/tab5.md`
  step 18: 160 MB/s of PSRAM in the lines, not 240), sent as RGB565 packets, which the ST7121
  takes as they come (it goes by the packets' type: no COLMOD, as its vendor warns); the other
  two are sent COLMOD 77h. 60 MHz (48.5 Hz) was tried against the underruns: the panel
  flickered. Each start sends DCS 01h (a
  software reset, 120 ms) and the panel's sequence before the video. The ILI9881C and ST7123
  entries are untested (`DsiPanelModel::tested`).
- Landscape (step 6): `display/rotation` auto is 270 (clockwise) on the Tab5: with the keyboard the
  glass's bottom is on the left (90 showed the desktop upside down). The desktop is 1280×720,
  turned by the PPA as it presents (`devplan/tab5.md` §3.5).
- Backlight (step 5): the ME2212 is a white-LED boost (FB 200 mV over R25 3.9 Ω: ~51 mA),
  dimmed by PWM on EN (its datasheet: 100 Hz to 200 kHz). It gets no darker under ~4 % of each
  period, at 200 Hz, 1 kHz and 5 kHz alike; M5Stack's firmware (20 % steps, 44.1 kHz in M5GFX)
  stops at the same level. `display/brightness` (1-100 %, default 80) is squared over 4 %-100 %
  (`BoardDisplay::backlightMin` = 40 per mille) on LEDC channel 7 at 44.1 kHz, M5Stack's
  (`BoardDisplay::backlightPwm`): `io/pwm7` is the board's on the Tab5 (`io` shows GPIO22 as the
  system's "backlight"). Off while the output is off (`display output`).
- Touch: interrupt **GPIO23** (pulsed low as each report is ready), reset TP_RST. ST712x at 0x55
  (`PanelTouch`, step 9): 16-bit registers, high byte first; 0x0010 a status byte (bit 3: points),
  0x0009 their count, 0x0014 seven bytes a point (bit 7 valid, 14-bit x, 16-bit y, area,
  intensity), 0x0005 the range: ours reports firmware 1, 720×1280, 10 points, in the panel's
  own orientation (turned back through `display/rotation`). The protocol from M5Stack's drivers
  (`esp_lcd_touch_st7121.c`, M5GFX's `Touch_ST7123`); their PDF unread. GT911 at 0x14: its INT
  pull-up stops it scanning, so the vendors drive GPIO23 low and poll; only the old panel needs
  that (not supported).

## The keyboard (A164)

- Plugs into the side header J9: I²C SDA **GPIO0**, SCL **GPIO1**, INT **GPIO50** (active low,
  push-pull, 10 kΩ pull-up on the keyboard; asserted while events wait), power from 3.3 V.
- An STM32F030 at **0x6D**, 100 or 400 kHz, 10 ms debounce, a 32-event FIFO. Registers: 0x01
  INT_STAT (write 0 to clear), 0x02 EVENT_NUM, 0x03 RGB brightness, 0x10 mode (0 normal, 1 HID, 2
  character), 0x20 normal event (bit 7 press, bits 6:4 row, 3:0 column; 0xFF empty), 0x60-0x65 two
  WS2812 LEDs, 0xFE firmware version, 0xFD into its I²C loader at 0x54.
- 70 keys in a logical 5×14 grid. **No Shift and no GUI key**: "Aa" is caps/shift, "sym" picks
  the second legend, plus ctrl, alt, four arrows. We use **normal mode** (raw press and release)
  and our own keymap; the keyboard's HID mode resolves Aa/sym itself and sends one key at a time.

## Wi-Fi coprocessor

- ESP32-C6-MINI-1U on **SDIO 4-bit**: CLK 12, CMD 13, D0 11, D1 10, D2 9, D3 8 (SDMMC slot 1 by
  the vendors). C6 reset (EN) **GPIO15**, active low. **GPIO14** to C6 IO2 **(unconfirmed: likely
  the hosted protocol's data-ready or wake line)**. Power by WLAN_PWR_EN; antenna by 0x43 P0 (`net/wlan0/antenna`, `internal` by default: with
  nothing on the MMCX, `external` read -92 dBm where the internal one read -67).
- It runs Espressif's **esp-hosted** slave (UserDemo: host `esp_hosted` 1.4.0 with
  `esp_wifi_remote` 0.8.5; slave image `ESP32C6-WiFi-SDIO-Interface-V1.4.1`). **Ours answers
  GetCoprocessorFwVersion with 1.4.1** (`wifi probe`, 2026-11-24). Updated by esp-hosted's slave
  OTA, or the internal 6-pin C6_ISP header (UART, EN, IO9). BMDS drives it with its own host
  (`HostedLink`, devplan/network.md §38).
- **Its flash (M5Stack's image, 4 MB):** nvs 0x9000 (16 KB), otadata 0xd000, phy_init 0xf000,
  **ota_0 0x10000 and ota_1 0x190000, 1.5 MB each**; their app 1,078,896 bytes, built with IDF
  v5.5-dev. Their bootloader starts an app built with IDF v6.1-dev (ours).
- **BMDS's firmware for it** (2026-11-24): esp-hosted 3.1.0's coprocessor, packet mode
  (`coprocessor/esp32c6`, 1,195,072 bytes), carried by the Tab5's update package and written over
  the OTA calls (devplan/update.md §22). This board's C6 runs it since 2026-11-24 (joins, DHCP, scan,
  ping both ways as on 1.4.1). 2.x and on wait for the host's answer to the start-up event
  before RPCs; 1.4.1 didn't.
- **Bring-up, as measured:** 4-bit at 40 MHz (OCR a0ffff00, two functions). Its SDIO hardware
  answers card init before its firmware runs, and the firmware resets the peripheral as it starts:
  talked to straight after reset, enabling function 1 then times out (CMD52s answer nothing).
  BMDS waits 1 s after letting EN go (SDIO up 1045 ms from power on). Its start-up event (private
  interface, packet type 0x33, event 0x22): chip 0x0d, capabilities 0x0d, raw test off, receive
  queue 20; no firmware-version tag (1.4.x has none). Then an RPC event, ESPInit (769), and it
  answers requests: no host capabilities need sending first. Checksums are filled in.

## Everything else

- **SD card:** SDMMC slot 0, 4-bit: CLK 43, CMD 44, D0-D3 39-42; I/O from on-chip LDO 4 at 3.3 V.
  **No card detect** (the socket's Detect pin is unconnected) and no card power switch. The 5.1k
  pull-ups (CLK's too) and the ESD clamps are on the fixed SOC_3.3V, not on LDO 4: **no UHS-I**
  (1.8 V signalling would meet 3.3 V pull-ups), so cards run at high speed, 3.3 V. Without a
  switch BMDS looks for a card at boot and on `sd rescan`, and takes a card that stops answering
  as pulled out.
- **USB-C:** USB-Serial/JTAG (GPIO24/25), console and flashing; also the charging input.
  **USB-A:** HS OTG (UTMI PHY) as host, VBUS by USB5V_EN.
- **Audio:** one I²S bus: MCLK 30, BCLK 27, LRCK 29, DOUT 26 (ES8388 playback), DIN 28 (ES7210
  4-channel TDM capture: two mics, a loopback of the left output for echo cancelling, the headset
  mic). Speaker through an NS4150B (SPK_EN); headphone jack HP_DET. **GPIO26/27 are the second
  full-speed USB PHY's pads**, so the console PHY swap (`usbDeviceOnConsole`) is impossible here.
- **BMI270 (IMU):** standby rail; INT1 only to the wake line. Display frame = chip (−x, +y, −z).
  The any-motion threshold word's bits 11-14 route its output: keep them (`devplan/imu.md` §2).
- **RX8130CE (RTC):** standby rail, backup cell BT1 charged through R38. Its alarm switches the
  board on from off (nIRQ held low); its wake-up timer doesn't (a pulse). Stored in UTC
  (`devplan/time.md` §10).
- **ES7210 (capture):** its mode register 0x08 needs bit 4 (0x10, as M5Unified writes; Espressif's
  driver writes 0x00): without it SDOUT1 carries samples in only 2 frames of every 16. TDM order
  on SDOUT1: MIC1, MIC3 (the left output's loopback), MIC2, MIC4 (the headset mic); the loopback
  reads 7 dB under the output at 0 dB of gain. Capture runs on I2S1 as a slave on I2S0's clocks
  (`devplan/audio.md` §28).
- **Power (measured 2026-11-24, devplan/power.md §1):** the INA226's shunt carries only the
  battery's current (USB powers the system through ideal diodes): from a laptop's USB port, 7.73 V
  and 0 to 1.5 mA, the battery idle at 58 % with charging on at 0.5 A (the port's current goes
  to the board); CHG_STAT (0x44 P6) high. Unplugged: 7.67 V, +265 mA (the board draws about 2.0 W
  with the display on and Wi-Fi joined), CHG_STAT still high: it isn't USB power present, as
  M5Stack's code takes it. On a wall charger at the 0.5 A setting: -299 mA into the battery (the
  setting is the IP2326's input current: 0.5 A at 5 V is about 0.3 A at 7.7 V). From a laptop's port
  it doesn't charge while the board runs.
- **Power-off (2026-11-24):** PWROFF_PULSE (three 100 ms pulses) cuts the supply even on USB: once
  it came straight back, once it stayed off until the power button. **Every start after a cut
  reports a watchdog reset** (`esp_reset_reason()`), even from the power button; BMDS tells its own
  power-offs apart by a note on `/flash` (devplan/power.md §4 step 3). CHG_STAT stays high while charging too (and on battery,
  and resting): what it says is unknown.
- **Power:** 2S Li-ion (NP-F550 style; full ~8.2 V, cut-off 6.0 V). IP2326 charger (CHG_EN,
  nCHG_QC_EN). INA226 (5 mΩ shunt) is the only battery voltage and current reading (charging reads
  negative). A small power MCU (PMS150G) owns the power button and the main supply: **the P4 can't
  read the power button**; it powers off by pulsing PWROFF_PULSE (the UserDemo: 3× 100 ms). RX8130
  alarm and BMI270 INT1 wake the board from off through that MCU. RTC on a standby rail with a
  backup cell (BT1).
- **Buttons, LEDs:** BOOT is GPIO35 (readable). One LED, on the power MCU. No buzzer.
- **Camera:** SC2356 (SC202CS) on MIPI-CSI (1-2 lanes), SCCB 0x36, CAM_RST. Its 24 MHz MCLK
  comes from its own oscillator (X2, always on); the GPIO36 path (R27/R109) is not fitted, so
  GPIO36 is only a strap with a pull-up (the vendors' LEDC clock on it does nothing).
- **Ports:** RS-485 (TX 20, RX 21, DIR 34), M-Bus 30-pin, Grove, side header, STAMP pads
  (Connectors, below). No Ethernet.
- **Vendor gotchas:** the UserDemo sets drive strength 0 on SDIO, SD, I²C, I²S and display pins;
  esp-bsp's `BSP_USB_POS/NEG` (GPIO20/19) are wrong.

## Power-on (the board definition's `powerOn`)

M5GFX's order (`tab5_power_on`): with the supplies set, the panel and touch held in reset for 10
ms, then let go: LCD_RST as an input to its pull-up, TP_RST driven high. BMDS does the same from
its `lines` boot stage, except that the speaker amplifier, the C6 and the camera stay off until
their drivers turn them on, and USB-A's power is the USB host's. Charging is on, at **0.5 A**:
at M5Stack's 1 A the charger takes more than a laptop's USB port gives (Development Connection).

## Pin Map

| GPIO | Use | Wired to | Notes |
|---|---|---|---|
| 0 | Device | Keyboard I2C SDA (side header J9 pin 7) | LP IO; the keyboard's 4.7k pull-up |
| 1 | Device | Keyboard I2C SCL (side header J9 pin 8) | LP IO; the keyboard's 4.7k pull-up |
| 2 | Free | M-Bus pin 21 |  |
| 3 | Free | M-Bus pin 19 |  |
| 4 | Free | M-Bus pin 20 |  |
| 5 | Free | M-Bus pin 11 (SCK), STAMP TP10 |  |
| 6 | Free | M-Bus pin 16, STAMP TP3 |  |
| 7 | Free | M-Bus pin 15 |  |
| 8 | Device | Wi-Fi SDIO D3 (ESP32-C6 IO23) | 22R series, 5.1k pull-up to the C6's 3.3 V |
| 9 | Device | Wi-Fi SDIO D2 (ESP32-C6 IO22) | 22R series, 5.1k pull-up to the C6's 3.3 V |
| 10 | Device | Wi-Fi SDIO D1 (ESP32-C6 IO21) | 22R series, 5.1k pull-up to the C6's 3.3 V |
| 11 | Device | Wi-Fi SDIO D0 (ESP32-C6 IO20) | 22R series, 5.1k pull-up to the C6's 3.3 V |
| 12 | Device | Wi-Fi SDIO CLK (ESP32-C6 IO19) | 22R series |
| 13 | Device | Wi-Fi SDIO CMD (ESP32-C6 IO18) | 22R series, 5.1k pull-up to the C6's 3.3 V |
| 14 | Device | ESP32-C6 IO2 | Through 1k; esp-hosted's (unconfirmed) |
| 15 | Device | ESP32-C6 reset (EN) | Active low, through 1k |
| 16 | Free | M-Bus pin 2 |  |
| 17 | Free | M-Bus pin 4 |  |
| 18 | Free | M-Bus pin 7 (MOSI), STAMP TP11 |  |
| 19 | Free | M-Bus pin 9 (MISO), STAMP TP12 |  |
| 20 | Free | RS-485 TX (SIT3088 DI) |  |
| 21 | Free | RS-485 RX (SIT3088 RO) |  |
| 22 | Device | LCD backlight (ME2212 boost EN) | PWM dims it; 5.1k pull-down |
| 23 | Device | Touch interrupt | Also held high while the touch controller resets |
| 24 | Fixed | USB-C D- (USB-Serial/JTAG) | The console; also the internal USB header J6 |
| 25 | Fixed | USB-C D+ (USB-Serial/JTAG) | The console; also the internal USB header J6 |
| 26 | Device | I2S DOUT (ES8388 DSDIN) | The second FS PHY's D- |
| 27 | Device | I2S BCLK (ES8388, ES7210) | The second FS PHY's D+ |
| 28 | Device | I2S DIN (ES7210 SDOUT1) |  |
| 29 | Device | I2S LRCK (ES8388, ES7210) |  |
| 30 | Device | I2S MCLK (ES8388, ES7210) |  |
| 31 | Device | System I2C SDA | 2.2k pull-up; also M-Bus pin 17, RS-485 pin 5, STAMP TP4 |
| 32 | Device | System I2C SCL | 2.2k pull-up; also M-Bus pin 18, RS-485 pin 6, STAMP TP5 |
| 33 | Free | STAMP TP6 (module SPI CS) |  |
| 34 | Free | RS-485 direction (SIT3088 DE and /RE) | Strapping pin |
| 35 | Device | BOOT button | 10k pull-up; also M-Bus pin 24 and the power MCU |
| 36 | Free |  | Strapping pin; 10k pull-up (the camera MCLK path to it isn't fitted) |
| 37 | Free | UART0 TX (M-Bus pin 14) |  |
| 38 | Free | UART0 RX (M-Bus pin 13) |  |
| 39 | Device | SD D0 | 5.1k pull-up |
| 40 | Device | SD D1 | 5.1k pull-up |
| 41 | Device | SD D2 | 5.1k pull-up |
| 42 | Device | SD D3 | 5.1k pull-up |
| 43 | Device | SD CLK |  |
| 44 | Device | SD CMD | 5.1k pull-up |
| 45 | Free | M-Bus pin 8 |  |
| 46 | Free | STAMP TP2 |  |
| 47 | Free | M-Bus pin 23 |  |
| 48 | Free | M-Bus pin 22 |  |
| 49 | Free | Side header J9 pin 9 |  |
| 50 | Device | Keyboard interrupt (side header J9 pin 10) | Active low; the keyboard's 10k pull-up |
| 51 | Free | M-Bus pin 26 |  |
| 52 | Free | M-Bus pin 10 |  |
| 53 | Device | Grove (Port A) I2C SDA |  |
| 54 | Device | Grove (Port A) I2C SCL |  |

## Connectors

- **M-Bus** (30 pins, M5Stack's CORE2 layout; "same as CORE2 with old GPIO map" on the
  schematic): 1/3/5 GND, 2 G16, 4 G17, 6 RST (CHIP_PU), 7 G18 (MOSI), 8 G45, 9 G19 (MISO), 10 G52,
  11 G5 (SCK), 12 3.3V, 13 G38 (U0RXD), 14 G37 (U0TXD), 15 G7, 16 G6, 17 G31 (SDA), 18 G32 (SCL),
  19 G3, 20 G4, 21 G2, 22 G48, 23 G47, 24 G35 (BOOT), 25/27/29 HPWR (SYS_VIN, 6-24 V), 26 G51, 28
  5V (switched: 0x43 P2), 30 BAT (VBAT_OUT, ~3.3 V).
- **Side header J9** (Ext.Port1, 2×5, 2.54 mm; the keyboard's): 1/3/4 GND, 2 SYS_VIN, 5 5V
  (switched), 6 3.3V, 7 G0, 8 G1, 9 G49, 10 G50.
- **Grove Port A** (HY2.0-4P): GND, 5V (switched), G53 (SDA), G54 (SCL).
- **RS-485** (J7, 1.25 mm, 6 pins): 1 GND, 2 SYS_VIN (in or out), 3 A, 4 B, 5 SDA (G31), 6 SCL
  (G32). A DIP switch (S2) puts 120 Ω across A-B.
- **STAMP pads** (for a STAMP module, not fitted): TP1 NC, TP2 G46, TP3 G6, TP4 G31, TP5 G32, TP6
  G33, TP7 SYS_INT5V, TP8 3V3, TP9 GND, TP10 G5, TP11 G18, TP12 G19.
- **Internal:** J6 (1.25 mm, 4 pins) is the USB-C's D+/D-/VBUS in parallel; J1 "C6_ISP" (6 pins:
  3.3V, TXD, RXD, EN, IO9, GND) programs the ESP32-C6; J15/J16 MMCX antenna connectors.

## Gotchas

- **LCD_RST** (0x43 P4): never drive it high; let it go (an input) and its pull-up raises it.
- **The expanders can't interrupt** (nINT not connected): HP_DET and CHG_STAT are read when asked.
- **The system I²C is on three connectors** (M-Bus, RS-485, STAMP): what the user plugs in shares
  the bus with touch, power and the expanders.
- **No card detect** on the microSD slot, and no switch for its power.
- **The P4 can't read the power button**: the power MCU (PMS150G, custom firmware) owns it and
  the main supply; the P4 asks it to turn off by pulsing PWROFF_PULSE.
- **GPIO26/27** carry I²S: the console's USB PHY can't be swapped to the OTG controller.
- esp-bsp's `BSP_USB_POS/NEG` (GPIO20/19) are wrong: those are RS-485 and M-Bus pins.

## Development Connection

USB-C is the console and the flashing port (USB-Serial/JTAG, `303a:1001`), and the charging input.
**Charging at 1 A from a computer's USB port drops the link every 3.6 s**: the charger takes more
than the port gives and VBUS sags (the battery keeps the board up). M5Stack's firmware charges at
1 A, so on a laptop it cycles from the moment it is plugged in; BMDS charges at 0.5 A
(`devplan/tab5.md` §2.6). The expanders keep their state through the chip's own resets (only
CHIP_PU resets them), so after M5Stack's firmware the link keeps cycling even in the ROM
bootloader: flash from a port or charger that gives enough, or once BMDS has set 0.5 A.
