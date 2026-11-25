/**
 * @file      boarddef.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * Board definition: M5Stack Tab5 (C145/K145), with the Tab5 Keyboard (A164).
 *
 * Source: M5Stack's schematic (Tab5_Schematics_PDF, 5 pages, with a text layer),
 * cross-checked against M5Stack's and Espressif's code for the board
 * (M5Tab5-UserDemo, esp-bsp bsp/m5stack_tab5, M5GFX, M5Unified) and our unit
 * (devplan/tab5.md §2). See docs/boards/m5stack-tab5.md for details and
 * references. Do not include directly; use <bmds/board.h>.
 */

#pragma once

#include <esp_heap_caps.h>

// Included from the end of <bmds/board.h>, after the Board types are defined.

BMDS_NAMESPACE_BEGIN

namespace Detail {

        // Every pad the board connects (devplan/io.md §3.1), from the schematic; the board's
        // document's pin map says the same for people. Fixed pads are changed only by force;
        // Device pads are claimed by their drivers while they run; Free pads are the user's (on a
        // connector, or a board part nothing in BMDS drives yet: RS-485).
        inline constexpr BoardPin BoardPins[] = {
                {0, BoardPinUse::Device, "Keyboard I2C SDA (side header J9 pin 7)",
                 "LP IO; the keyboard's 4.7k pull-up"},
                {1, BoardPinUse::Device, "Keyboard I2C SCL (side header J9 pin 8)",
                 "LP IO; the keyboard's 4.7k pull-up"},
                {2, BoardPinUse::Free, "M-Bus pin 21", ""},
                {3, BoardPinUse::Free, "M-Bus pin 19", ""},
                {4, BoardPinUse::Free, "M-Bus pin 20", ""},
                {5, BoardPinUse::Free, "M-Bus pin 11 (SCK), STAMP TP10", ""},
                {6, BoardPinUse::Free, "M-Bus pin 16, STAMP TP3", ""},
                {7, BoardPinUse::Free, "M-Bus pin 15", ""},
                {8, BoardPinUse::Device, "Wi-Fi SDIO D3 (ESP32-C6 IO23)", "22R series, 5.1k pull-up to the C6's 3.3 V"},
                {9, BoardPinUse::Device, "Wi-Fi SDIO D2 (ESP32-C6 IO22)", "22R series, 5.1k pull-up to the C6's 3.3 V"},
                {10, BoardPinUse::Device, "Wi-Fi SDIO D1 (ESP32-C6 IO21)",
                 "22R series, 5.1k pull-up to the C6's 3.3 V"},
                {11, BoardPinUse::Device, "Wi-Fi SDIO D0 (ESP32-C6 IO20)",
                 "22R series, 5.1k pull-up to the C6's 3.3 V"},
                {12, BoardPinUse::Device, "Wi-Fi SDIO CLK (ESP32-C6 IO19)", "22R series"},
                {13, BoardPinUse::Device, "Wi-Fi SDIO CMD (ESP32-C6 IO18)",
                 "22R series, 5.1k pull-up to the C6's 3.3 V"},
                {14, BoardPinUse::Device, "ESP32-C6 IO2", "Through 1k; esp-hosted's (unconfirmed)"},
                {15, BoardPinUse::Device, "ESP32-C6 reset (EN)", "Active low, through 1k"},
                {16, BoardPinUse::Free, "M-Bus pin 2", ""},
                {17, BoardPinUse::Free, "M-Bus pin 4", ""},
                {18, BoardPinUse::Free, "M-Bus pin 7 (MOSI), STAMP TP11", ""},
                {19, BoardPinUse::Free, "M-Bus pin 9 (MISO), STAMP TP12", ""},
                {20, BoardPinUse::Free, "RS-485 TX (SIT3088 DI)", ""},
                {21, BoardPinUse::Free, "RS-485 RX (SIT3088 RO)", ""},
                {22, BoardPinUse::Device, "LCD backlight (ME2212 boost EN)", "PWM dims it; 5.1k pull-down"},
                {23, BoardPinUse::Device, "Touch interrupt", "Also held high while the touch controller resets"},
                {24, BoardPinUse::Fixed, "USB-C D- (USB-Serial/JTAG)", "The console; also the internal USB header J6"},
                {25, BoardPinUse::Fixed, "USB-C D+ (USB-Serial/JTAG)", "The console; also the internal USB header J6"},
                {26, BoardPinUse::Device, "I2S DOUT (ES8388 DSDIN)", "The second FS PHY's D-"},
                {27, BoardPinUse::Device, "I2S BCLK (ES8388, ES7210)", "The second FS PHY's D+"},
                {28, BoardPinUse::Device, "I2S DIN (ES7210 SDOUT1)", ""},
                {29, BoardPinUse::Device, "I2S LRCK (ES8388, ES7210)", ""},
                {30, BoardPinUse::Device, "I2S MCLK (ES8388, ES7210)", ""},
                {31, BoardPinUse::Device, "System I2C SDA", "2.2k pull-up; also M-Bus pin 17, RS-485 pin 5, STAMP TP4"},
                {32, BoardPinUse::Device, "System I2C SCL", "2.2k pull-up; also M-Bus pin 18, RS-485 pin 6, STAMP TP5"},
                {33, BoardPinUse::Free, "STAMP TP6 (module SPI CS)", ""},
                {34, BoardPinUse::Free, "RS-485 direction (SIT3088 DE and /RE)", "Strapping pin"},
                {35, BoardPinUse::Device, "BOOT button", "10k pull-up; also M-Bus pin 24 and the power MCU"},
                {36, BoardPinUse::Free, "", "Strapping pin; 10k pull-up (the camera MCLK path to it isn't fitted)"},
                {37, BoardPinUse::Free, "UART0 TX (M-Bus pin 14)", ""},
                {38, BoardPinUse::Free, "UART0 RX (M-Bus pin 13)", ""},
                {39, BoardPinUse::Device, "SD D0", "5.1k pull-up"},
                {40, BoardPinUse::Device, "SD D1", "5.1k pull-up"},
                {41, BoardPinUse::Device, "SD D2", "5.1k pull-up"},
                {42, BoardPinUse::Device, "SD D3", "5.1k pull-up"},
                {43, BoardPinUse::Device, "SD CLK", ""},
                {44, BoardPinUse::Device, "SD CMD", "5.1k pull-up"},
                {45, BoardPinUse::Free, "M-Bus pin 8", ""},
                {46, BoardPinUse::Free, "STAMP TP2", ""},
                {47, BoardPinUse::Free, "M-Bus pin 23", ""},
                {48, BoardPinUse::Free, "M-Bus pin 22", ""},
                {49, BoardPinUse::Free, "Side header J9 pin 9", ""},
                {50, BoardPinUse::Device, "Keyboard interrupt (side header J9 pin 10)",
                 "Active low; the keyboard's 10k pull-up"},
                {51, BoardPinUse::Free, "M-Bus pin 26", ""},
                {52, BoardPinUse::Free, "M-Bus pin 10", ""},
                {53, BoardPinUse::Device, "Grove (Port A) I2C SDA", ""},
                {54, BoardPinUse::Device, "Grove (Port A) I2C SCL", ""},
        };

        // M-Bus (30 pins, M5Stack's CORE2 layout), the side header J9 (2x5, the keyboard's), the
        // Grove port, the RS-485 connector (1.25 mm, 6 pins) and the STAMP pads, from the schematic.
        inline constexpr BoardConnectorPin MBusPins[] = {
                {NoGpio, "GND"}, {16, ""}, {NoGpio, "GND"}, {17, ""},       {NoGpio, "GND"}, {NoGpio, "RST"},
                {18, ""},        {45, ""}, {19, ""},        {52, ""},       {5, ""},         {NoGpio, "3.3V"},
                {38, ""},        {37, ""}, {7, ""},         {6, ""},        {31, ""},        {32, ""},
                {3, ""},         {4, ""},  {2, ""},         {48, ""},       {47, ""},        {35, ""},
                {NoGpio, "VIN"}, {51, ""}, {NoGpio, "VIN"}, {NoGpio, "5V"}, {NoGpio, "VIN"}, {NoGpio, "BAT"},
        };

        inline constexpr BoardConnectorPin SideHeaderPins[] = {
                {NoGpio, "GND"},  {NoGpio, "VIN"}, {NoGpio, "GND"}, {NoGpio, "GND"}, {NoGpio, "5V"},
                {NoGpio, "3.3V"}, {0, ""},         {1, ""},         {49, ""},        {50, ""},
        };

        inline constexpr BoardConnectorPin GrovePins[] = {
                {NoGpio, "GND"},
                {NoGpio, "5V"},
                {53, ""},
                {54, ""},
        };

        inline constexpr BoardConnectorPin Rs485Pins[] = {
                {NoGpio, "GND"}, {NoGpio, "VIN"}, {NoGpio, "A"}, {NoGpio, "B"}, {31, ""}, {32, ""},
        };

        inline constexpr BoardConnectorPin StampPins[] = {
                {NoGpio, "NC"}, {46, ""},         {6, ""},         {31, ""}, {32, ""}, {33, ""},
                {NoGpio, "5V"}, {NoGpio, "3.3V"}, {NoGpio, "GND"}, {5, ""},  {18, ""}, {19, ""},
        };

        inline constexpr BoardConnector BoardConnectors[] = {
                {"M-Bus", "M-Bus: M5Stack's 30-pin bus (CORE2 layout)", 2, true, MBusPins},
                {"J9", "Side header (Ext.Port1): the Tab5 Keyboard's", 2, true, SideHeaderPins},
                {"Grove", "Grove Port A (HY2.0-4P): I2C, 5 V", 1, true, GrovePins},
                {"RS-485", "RS-485 (1.25 mm, 6 pins): the bus, power in, the system I2C", 1, true, Rs485Pins},
                {"STAMP", "STAMP module pads TP1-TP12", 3, false, StampPins},
        };

        inline constexpr BoardI2cBus BoardI2cBuses[] = {
                // i2c0, the system bus: ES8388 (0x10), GT911 (0x14, early panels), RX8130CE
                // (0x32), the camera (0x36), ES7210 (0x40), INA226 (0x41), the expanders (0x43,
                // 0x44), the ST712x touch (0x55), BMI270 (0x68). 2.2k pull-ups; out on the M-Bus,
                // the RS-485 connector and the STAMP pads too.
                {.port = 0, .sda = 31, .scl = 32, .clockHz = 400'000, .purpose = "on-board devices"},
                // i2c1: Grove Port A.
                {.port = 1, .sda = 53, .scl = 54, .clockHz = 100'000, .purpose = "Grove port"},
                // i2c2: the Tab5 Keyboard (0x6D; its loader 0x54) on the side header, LP IOs 0 and 1:
                // the LP controller (the two HP ones have the buses above).
                {.port = 0, .lowPower = true, .sda = 0, .scl = 1, .clockHz = 100'000, .purpose = "keyboard"},
        };

        // The two PI4IOE5V6408s (devplan/tab5.md §2.1): reset with the chip (CHIP_PU), no
        // interrupt line.
        inline constexpr uint8_t Exp0 = 0; // 0x43
        inline constexpr uint8_t Exp1 = 1; // 0x44

        inline constexpr BoardExpanderPin Exp0Pins[] = {
                {0, "Antenna select", "High: the MMCX connector, low: the internal antenna"},
                {1, "Speaker amplifier enable", "NS4150B CTRL"},
                {2, "5 V out enable", "Grove, M-Bus and side header 5 V (LPW5209)"},
                {4, "LCD reset", "Active low; released as an input (no pull-up on the panel's side)"},
                {5, "Touch reset", "Active low"},
                {6, "Camera reset", "Active low"},
                {7, "Headphone detect", "Input: high with a plug in"},
        };

        inline constexpr BoardExpanderPin Exp1Pins[] = {
                {0, "Wi-Fi power", "The ESP32-C6's supply (LPW5209)"},
                {3, "USB-A power", "MT9700 switch, current limited"},
                {4, "Power off", "Pulses to the power MCU turn the board off"},
                {5, "Charge current", "Active low: low 1 A, high 0.5 A (IP2326)"},
                {6, "Charge status",
                 "Input: CHG_STAT, the IP2326's BAT_STAT (high on USB and on battery: likely low while charging)"},
                {7, "Charge enable", "IP2326 EN"},
        };

        inline constexpr BoardExpander BoardExpanders[] = {
                {.chip = BoardExpanderChip::Pi4ioe5v6408, .i2c = 0, .address = 0x43, .pins = Exp0Pins},
                {.chip = BoardExpanderChip::Pi4ioe5v6408, .i2c = 0, .address = 0x44, .pins = Exp1Pins},
        };

        // The lines the power-on steps set (and their drivers will).
        inline constexpr BoardLine AntennaExternal = expanderLine(Exp0, 0);
        inline constexpr BoardLine SpeakerOn = expanderLine(Exp0, 1);
        inline constexpr BoardLine HeadphoneDetect = expanderLine(Exp0, 7); // HP_DET: high with a plug in
        inline constexpr BoardLine Ext5vOn = expanderLine(Exp0, 2);
        inline constexpr BoardLine LcdReset = expanderLine(Exp0, 4, true, true); // open drain: let go
        inline constexpr BoardLine TouchReset = expanderLine(Exp0, 5, true);
        inline constexpr BoardLine CameraReset = expanderLine(Exp0, 6, true);
        inline constexpr BoardLine WifiPower = expanderLine(Exp1, 0);
        inline constexpr BoardLine UsbAPower = expanderLine(Exp1, 3);
        inline constexpr BoardLine PowerOff = expanderLine(Exp1, 4);
        inline constexpr BoardLine ChargeFast = expanderLine(Exp1, 5, true);
        inline constexpr BoardLine ChargeOn = expanderLine(Exp1, 7);
        inline constexpr BoardLine ChargeStatus =
                expanderLine(Exp1, 6); // CHG_STAT: high on USB and battery alike (not USB power)

        // M5GFX's order (pmic_ops.hpp, tab5_power_on): the panel and touch held in reset with the
        // supplies set, 10 ms, then let go. Unlike M5Stack's, the speaker amplifier, the C6 and
        // the camera stay off (no drivers yet: audio, Wi-Fi, the camera turn them on), and USB-A's
        // power is the USB host's to switch. The power-off line first, so nothing pulses it. Charging
        // at 0.5 A, not M5Stack's 1 A: from a laptop's USB port 1 A (boosted to 2S) takes more than
        // the port gives, VBUS sags and the USB link drops every 3.6 s (devplan/tab5.md §2.6).
        // The panel fitted, told by its touch controller (docs/boards/m5stack-tab5.md, "Display and
        // touch"): the old panel's GT911 at 0x14 or 0x5D (by GPIO23's level as it left reset), else
        // the touch firmware's version at 0x55 (ST7123: 3, ST7121: 1). Nothing matching: no display.
        inline constexpr BoardPanelChoice Panels[] = {
                {BoardPanel::Ili9881c, {BoardPanelProbe::Kind::I2cAnswers, 0x14, 0, 0}},
                {BoardPanel::Ili9881c, {BoardPanelProbe::Kind::I2cAnswers, 0x5d, 0, 0}},
                {BoardPanel::St7123, {BoardPanelProbe::Kind::I2cReg16, 0x55, 0x0000, 3}},
                {BoardPanel::St7121, {BoardPanelProbe::Kind::I2cReg16, 0x55, 0x0000, 1}},
        };

        inline constexpr BoardLineStep PowerOnSteps[] = {
                {PowerOff, false, 0},        {ChargeOn, true, 0},    {ChargeFast, false, 0}, {WifiPower, false, 0},
                {AntennaExternal, false, 0}, {SpeakerOn, false, 0},  {Ext5vOn, true, 0},     {CameraReset, true, 0},
                {LcdReset, true, 0},         {TouchReset, true, 10}, {LcdReset, false, 0},   {TouchReset, false, 0},
        };

        inline constexpr Board BoardDefinition = {
                .name = "M5Stack Tab5",
                .xtalHz = 40'000'000,
                .flashBytes = 16u * 1024u * 1024u, // XM25QH128C
                .psramBytes = 32u * 1024u * 1024u, // In-package (ESP32-P4NRW32)
                .memSpaces =
                        {
                                // As the Olimex board's (the same chip): see its boarddef.h.
                                {.heapCaps = MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT},
                                {.heapCaps = MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT},
                                {.heapCaps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT},
                                {.heapCaps = MALLOC_CAP_SPIRAM | MALLOC_CAP_DMA | MALLOC_CAP_CACHE_ALIGNED},
                                {.heapCaps = MALLOC_CAP_SPM},
                        },
                .i2c = BoardI2cBuses,
                .expanders = BoardExpanders,
                .powerOn = PowerOnSteps,
                .usbSerialJtag = true,                   // USB-C (GPIO24/25)
                .usbDeviceOnConsole = false,             // the other FS PHY's pads (GPIO26/27) carry I2S
                .uart = {.port = 0, .tx = 37, .rx = 38}, // M-Bus pins 14/13
                .statusLed = {},                         // its LED is the power MCU's
                .userButton = {.gpio = 35, .activeLow = true},
                .sdCard =
                        {
                                .slot = 0, // Dedicated IOMUX pins
                                .busWidth = 4,
                                .clk = 43,
                                .cmd = 44,
                                .d0 = 39,
                                .d1 = 40,
                                .d2 = 41,
                                .d3 = 42,
                                .cardDetect = {}, // none: the slot has no switch
                                .powerOn = {},    // none: on the 3.3 V supply
                                .ioLdo = 4,
                                .ioLdoMv = 3300,
                                .uhs = false, // the pull-ups and ESD clamps are on the fixed 3.3 V
                        },
                // The panel: ST7121 on ours, ST7123 or ILI9881C + GT911 on others (Panels).
                .display =
                        {
                                .link = BoardDisplayLink::Panel,
                                .i2c = 0, // the touch controllers that tell the panels apart
                                .i2cAddr = 0,
                                .dsiLanes = 2,
                                .laneMbps = 0, // the panel's
                                .phyLdo = 3,
                                .phyLdoMv = 2500,
                                .reset = LcdReset,
                                .hasDdc = false,
                                .panels = Panels,
                                .backlight = {.gpio = 22}, // the ME2212 boost's EN
                                .backlightHz = 44100,      // M5Stack's firmware's (M5GFX)
                                .backlightPwm = 7,
                                // Under ~4 % it gets no darker, at 200 Hz to 5 kHz alike, and M5Stack's
                                // firmware can't dim further either (devplan/tab5.md step 5).
                                .backlightMin = 40,
                                // Landscape, as the keyboard holds it: the glass's bottom on the left
                                // (90 showed it upside down, step 6).
                                .rotation = 270,
                        },
                .usbHost =
                        {
                                .portCount = 1, // USB-A, on the HS OTG controller
                                .hasHub = false,
                                .hubReset = {},
                                .vbusOn = UsbAPower,
                        },
                .ethernet = {}, // none
                // ES8388 playback on one I2S bus with the ES7210's capture (devplan/audio.md §28):
                // LOUT1/ROUT1 to the jack; the amplifier (NS4150B, SPK_EN) takes the left alone.
                .audio =
                        {
                                .codec = BoardAudioCodec::Es8388,
                                .i2c = 0,
                                .i2cAddr = 0x10,
                                .mclk = 30,
                                .bclk = 27,
                                .ws = 29,
                                .dout = 26,
                                .din = 28,
                                .powerOn = {},
                                .speakerOn = SpeakerOn,
                                .headphoneDetect = HeadphoneDetect,
                                .speakerLeftOnly = true,
                                .adc = BoardAudioAdc::Es7210,
                                .adcAddr = 0x40,
                        },
                // No serial number of its own: the chip's factory MAC address.
                .serial = chipMacSerial,
                .pins = BoardPins,
                .connectors = BoardConnectors,
                .jpegCodecs = 1,
                // The Tab5 Keyboard on the side header, on LP I2C; GPIO50 low while it has events
                // (and while it is away: the driver's pull-down then holds it low).
                .keyboard =
                        {
                                .chip = BoardKeyboardChip::M5Tab5Keyboard,
                                .i2c = 2,
                                .address = 0x6d,
                                .interrupt = {.gpio = 50, .activeLow = true},
                        },
                // The ST7121's (and ST7123's) touch, the panel's own controller, on the system bus;
                // GPIO23 pulsed low as each report is ready (M5Stack's driver: its falling edge).
                .touch =
                        {
                                .chip = BoardTouchChip::St712x,
                                .i2c = 0,
                                .address = 0x55,
                                .interrupt = {.gpio = 23, .activeLow = true},
                        },
                // The ESP32-C6 (esp-hosted, M5Stack's V1.4.1 slave) on SDMMC slot 1 through the GPIO
                // matrix, 4-bit at 40 MHz as the vendors run it; EN on GPIO15 (active low).
                .wifi =
                        {
                                .chip = BoardWifiChip::Hosted,
                                .slot = 1,
                                .busWidth = 4,
                                .maxKhz = 40'000,
                                .clk = 12,
                                .cmd = 13,
                                .d0 = 11,
                                .d1 = 10,
                                .d2 = 9,
                                .d3 = 8,
                                .reset = {.gpio = 15, .activeLow = true},
                                .power = WifiPower,
                                .antenna = AntennaExternal, // the MMCX connector; the internal one by default
                                .chipId = 13,               // ESP32-C6
                        },
                // The 2S pack through the INA226's 5 mOhm shunt (devplan/power.md §1): charging reads
                // negative; with USB in the system runs from USB and the shunt carries only the
                // battery's current. The IP2326 charges at 0.5 A, or 1 A with nCHG_QC_EN low.
                .power =
                        {
                                .gauge = BoardGauge::Ina226,
                                .i2c = 0,
                                .address = 0x41,
                                .shuntMicroOhm = 5000,
                                .chargeNegative = true,
                                .cells = 2,
                                .packMilliOhm = 150,
                                .chargeOn = ChargeOn,
                                .chargeFast = ChargeFast,
                                .chargeMa = 500,
                                .chargeFastMa = 1000,
                                .chargesFromConsolePort = true, // USB-C: the console and the charger's input
                                .chargeStatus = ChargeStatus,
                                .powerOff = PowerOff,
                                .powerOffPulses = 3,
                                .powerOffPulseMs = 100, // M5Stack's (bsp_generate_poweroff_signal)
                                .usbA = UsbAPower,
                                .ext5v = Ext5vOn,
                        },
                // The RX8130CE on the standby rail with a backup cell (charged through R38); nIRQ
                // switches the board on through the power MCU (E_TRG).
                .rtc = {.chip = BoardRtcChip::Rx8130, .i2c = 0, .address = 0x32, .wakesBoard = true},
                // The BMI270 on the standby rail; INT1 only to the wake line (E_TRG). Its axes in
                // the panel's (portrait) frame: measured, devplan/imu.md.
                .imu = {.chip = BoardImuChip::Bmi270,
                        .i2c = 0,
                        .address = 0x68,
                        .wakesBoard = true,
                        .axes = {-1, 2, -3}},
        };

} // namespace Detail

BMDS_NAMESPACE_END
