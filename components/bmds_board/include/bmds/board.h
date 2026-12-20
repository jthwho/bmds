/**
 * @file      board.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * Board description types and access to the selected board definition.
 *
 * All hardware truth (pins, peripheral instances, bus speeds, memory
 * mapping, which devices exist) lives in the board definition, a single
 * `constexpr Board` in `boards/<board>/bmds/boarddef.h`, selected by
 * Kconfig (`BMDS_BOARD`). Drivers take their configuration from
 * `bmds::board()`; they never hard-code a GPIO number.
 *
 * A field set to `NoGpio` (or a count of 0) means the board doesn't have
 * that signal or device. Control lines (`BoardLine`) are an SoC GPIO or a pin
 * of one of the board's IO expanders; `BoardLines` (bmds_drivers) drives both.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <bmds/config.h>
#include <bmds/memspace.h>
#include <bmds/span.h>

BMDS_NAMESPACE_BEGIN

/** @brief A GPIO number. */
using GpioNum = int8_t;

/** @brief "No GPIO": the signal is not connected to the SoC. */
inline constexpr GpioNum NoGpio = -1;

/** @brief "No LDO": the supply is not from an on-chip LDO channel. */
inline constexpr int8_t NoLdo = -1;

/** @brief "No expander": a line that isn't on an IO expander. */
inline constexpr uint8_t NoExpander = 0xff;

/**
 * @brief A digital control or sense line with a defined active level: an SoC
 *        GPIO (`gpio`), or pin `pin` of the board's IO expander `expander`
 *        (`Board::expanders`), never both.
 * Driven through `BoardLines` (bmds_drivers), which knows both kinds. A
 * driver that needs an SoC GPIO's interrupt (a card-detect switch) checks
 * `isGpio()`: an expander pin can only be read.
 */
struct BoardLine {
                GpioNum gpio = NoGpio;         ///< SoC GPIO number, or `NoGpio`.
                uint8_t expander = NoExpander; ///< Index in `Board::expanders`, or `NoExpander`.
                uint8_t pin = 0;               ///< The expander's pin (0-7), with `expander`.
                bool    activeLow = false;     ///< True if the signal is asserted by driving/reading low.
                bool    openDrain = false; ///< Not asserted: let go (an input; the board's pull sets it), not driven.

                /** @brief Returns true if the signal is connected. */
                constexpr bool isValid() const { return gpio != NoGpio || expander != NoExpander; }

                /** @brief Returns true if the signal is an SoC GPIO. */
                constexpr bool isGpio() const { return gpio != NoGpio; }

                /** @brief Returns true if the signal is an IO expander's pin. */
                constexpr bool isExpanderPin() const { return gpio == NoGpio && expander != NoExpander; }
};

/** @brief A line on IO expander @p expander's pin @p pin. */
constexpr BoardLine expanderLine(uint8_t expander, uint8_t pin, bool activeLow = false, bool openDrain = false) {
        BoardLine l;
        l.expander = expander;
        l.pin = pin;
        l.activeLow = activeLow;
        l.openDrain = openDrain;
        return l;
}

/** @brief How a MemSpace maps onto the ESP-IDF heap. */
struct BoardMemSpace {
                uint32_t heapCaps = 0; ///< `MALLOC_CAP_*` flags used to allocate from this space.
};

/**
 * @brief An I2C bus. The board's buses are numbered in the order `Board::i2c`
 *        lists them (`i2c0`, `i2c1`, ...); devices name theirs by that number.
 */
struct BoardI2cBus {
                uint8_t     port = 0;         ///< The controller: an HP I2C's index, or with `lowPower` an LP I2C's.
                bool        lowPower = false; ///< The controller is an LP I2C (its pins LP IOs).
                GpioNum     sda = NoGpio;     ///< SDA GPIO.
                GpioNum     scl = NoGpio;     ///< SCL GPIO.
                uint32_t    clockHz = 0;      ///< Bus clock.
                const char *purpose = "";     ///< What it is for, for people (`io`): "on-board devices".

                /** @brief Returns true if the bus exists. */
                constexpr bool isValid() const { return sda != NoGpio && scl != NoGpio; }
};

/** @brief The most I2C buses a board can list (the chip's two HP controllers and its LP one). */
inline constexpr size_t MaxI2cBuses = 3;

/** @brief IO expander chips. */
enum class BoardExpanderChip : uint8_t {
        Pi4ioe5v6408, ///< Diodes PI4IOE5V6408: 8 pins, I2C, no interrupt needed.
};

/** @brief What an IO expander's pin is wired to (`BoardExpander::pins`), for people (`ioexp`). */
struct BoardExpanderPin {
                uint8_t     pin = 0;    ///< The expander's pin (0-7).
                const char *label = ""; ///< What it is wired to (`LCD reset`).
                const char *note = "";  ///< Its level's meaning, parts on it, caveats; or "".
};

/** @brief An IO expander on one of the board's I2C buses: its pins are `BoardLine`s. */
struct BoardExpander {
                BoardExpanderChip            chip = BoardExpanderChip::Pi4ioe5v6408; ///< The chip.
                uint8_t                      i2c = 0;     ///< Its bus (`Board::i2c`'s index).
                uint8_t                      address = 0; ///< Its 7-bit address.
                Span<const BoardExpanderPin> pins;        ///< The pins it has wired, by pin.
};

/** @brief The most IO expanders a board can list. */
inline constexpr size_t MaxExpanders = 4;

/** @brief One step of the board's power-on sequence (`Board::powerOn`). */
struct BoardLineStep {
                BoardLine line = {};        ///< The line.
                bool      asserted = false; ///< Set asserted, or not.
                uint16_t  waitMs = 0;       ///< Then wait this long.
};

/** @brief Serial console UART (in addition to the USB-Serial/JTAG console). */
struct BoardUart {
                uint8_t port = 0;    ///< UART controller index.
                GpioNum tx = NoGpio; ///< TX GPIO.
                GpioNum rx = NoGpio; ///< RX GPIO.
};

/** @brief microSD card on the SDMMC host. */
struct BoardSdCard {
                uint8_t  slot = 0;        ///< SDMMC host slot.
                uint8_t  busWidth = 0;    ///< Data lines (1 or 4); 0 = no SD card.
                GpioNum  clk = NoGpio;    ///< CLK GPIO.
                GpioNum  cmd = NoGpio;    ///< CMD GPIO.
                GpioNum  d0 = NoGpio;     ///< D0 GPIO.
                GpioNum  d1 = NoGpio;     ///< D1 GPIO.
                GpioNum  d2 = NoGpio;     ///< D2 GPIO.
                GpioNum  d3 = NoGpio;     ///< D3 GPIO.
                BoardLine cardDetect = {}; ///< Card-detect switch (asserted = card present).
                BoardLine powerOn = {};    ///< Card VDD switch (asserted = card powered).
                int8_t   ioLdo = NoLdo;   ///< On-chip LDO channel supplying the SD IO domain.
                uint16_t ioLdoMv = 0;     ///< IO LDO voltage in mV.
                bool      uhs = false; ///< UHS-I (1.8 V signalling) is safe: the lines' pull-ups are on `ioLdo` too.
};

/**
 * @brief What the MIPI-DSI link drives (`DisplayLink`): an HDMI bridge chip
 *        (modes, a monitor's EDID) or a panel (devplan/tab5.md §3.4).
 */
enum class BoardDisplayLink : uint8_t {
        None,    ///< No display.
        Lt8912b, ///< Lontium LT8912B MIPI-DSI to HDMI.
        Panel,   ///< A MIPI-DSI panel, one of `BoardDisplay::panels` (devplan/tab5.md §3.4).
};

/** @brief MIPI-DSI panels BMDS can drive (their init sequences and timings: `DsiPanel`). */
enum class BoardPanel : uint8_t {
        Ili9881c, ///< Ilitek ILI9881C, 720×1280.
        St7123,   ///< Sitronix ST7123 (touch built in), 720×1280.
        St7121,   ///< Sitronix ST7121 (touch built in), 720×1280.
};

/** @brief How a board tells which of its panels is fitted, before the DSI link is up. */
struct BoardPanelProbe {
                /** @brief Kinds of probe. */
                enum class Kind : uint8_t {
                        Always,     ///< Taken if reached (the last choice).
                        I2cAnswers, ///< A chip answers at `address` on the display's bus.
                        I2cReg16,   ///< The byte at 16-bit register `reg` of `address` is `value`.
                };
                Kind     kind = Kind::Always; ///< The probe.
                uint8_t  address = 0;         ///< The chip's 7-bit address (a touch controller's).
                uint16_t reg = 0;             ///< Its register (`I2cReg16`).
                uint8_t  value = 0;           ///< The value that means this panel (`I2cReg16`).
};

/** @brief One panel a board may have: tried in order, the first whose probe matches. */
struct BoardPanelChoice {
                BoardPanel      panel = BoardPanel::St7121; ///< The panel.
                BoardPanelProbe probe = {};                 ///< How to tell it is this one.
};

/** @brief Display output. */
struct BoardDisplay {
                BoardDisplayLink link = BoardDisplayLink::None; ///< What the DSI link drives.
                uint8_t          i2c = 0;        ///< Bus the link's chip is controlled on (`Board::i2c`'s index).
                uint8_t          i2cAddr = 0;    ///< The chip's 7-bit I2C address (a bridge's main page).
                uint8_t          dsiLanes = 0;   ///< MIPI-DSI data lanes.
                uint16_t         laneMbps = 0;   ///< DSI lane bit rate.
                int8_t           phyLdo = NoLdo; ///< On-chip LDO channel for the DSI PHY.
                uint16_t         phyLdoMv = 0;   ///< DSI PHY LDO voltage in mV.
                BoardLine        reset = {};     ///< The chip's reset (asserted = in reset).
                bool             hasDdc = false; ///< HDMI DDC (EDID) reachable on `i2c`.
                Span<const BoardPanelChoice> panels = {};    ///< A panel link's possible panels, probed in order.
                BoardLine backlight = {};   ///< A panel's backlight (asserted = lit): a GPIO dims it by PWM.
                uint32_t  backlightHz = 0;  ///< Its PWM frequency (0: on or off only).
                uint8_t   backlightPwm = 0; ///< The PWM channel it takes (`io/pwmN`'s, then the board's).
                uint16_t  backlightMin = 0; ///< The PWM share (per mille) under which it gets no darker.
                uint16_t  rotation = 0;     ///< A panel's picture turned clockwise by default: 0, 90, 180, 270.
};

/** @brief Keyboards on a board's bus (not USB): their protocols. */
enum class BoardKeyboardChip : uint8_t {
        None,           ///< No such keyboard.
        M5Tab5Keyboard, ///< M5Stack's Tab5 Keyboard (A164): an STM32 on I²C, a 5×14 key matrix.
};

/** @brief A keyboard on one of the board's I²C buses (devplan/tab5.md step 7). */
struct BoardKeyboard {
                BoardKeyboardChip chip = BoardKeyboardChip::None; ///< Its protocol.
                uint8_t           i2c = 0;                        ///< Its bus (`Board::i2c`'s index).
                uint8_t           address = 0;                    ///< Its 7-bit address.
                BoardLine         interrupt = {}; ///< Asserted while it has events (a GPIO: its edges wake the driver).
};

/** @brief Touch controllers: their protocols. */
enum class BoardTouchChip : uint8_t {
        None,   ///< No touch screen.
        St712x, ///< Sitronix ST7121/ST7123 (TDDI: the panel's own), 16-bit registers, ten points.
};

/** @brief A touch screen over the display (devplan/tab5.md step 9): its controller on a bus. */
struct BoardTouch {
                BoardTouchChip chip = BoardTouchChip::None; ///< Its protocol.
                uint8_t        i2c = 0;                     ///< Its bus (`Board::i2c`'s index).
                uint8_t        address = 0;                 ///< Its 7-bit address.
                BoardLine      interrupt = {}; ///< Pulsed as it has a report (a GPIO: its edges wake the driver).
};

/** @brief Wi-Fi coprocessors: their protocols. */
enum class BoardWifiChip : uint8_t {
        None,   ///< No Wi-Fi.
        Hosted, ///< An ESP32-C6 or C5 running Espressif's esp-hosted slave, on SDIO (devplan/network.md §38).
};

/** @brief A Wi-Fi coprocessor on the SDMMC host's other slot (devplan/tab5.md step 10). */
struct BoardWifi {
                BoardWifiChip chip = BoardWifiChip::None; ///< Its protocol.
                uint8_t       slot = 1;                   ///< SDMMC host slot.
                uint8_t       busWidth = 4;               ///< Data lines (1 or 4).
                uint32_t      maxKhz = 40'000;            ///< The bus clock, at most.
                GpioNum       clk = NoGpio;               ///< CLK GPIO.
                GpioNum       cmd = NoGpio;               ///< CMD GPIO.
                GpioNum       d0 = NoGpio;                ///< D0 GPIO.
                GpioNum       d1 = NoGpio;                ///< D1 GPIO.
                GpioNum       d2 = NoGpio;                ///< D2 GPIO.
                GpioNum       d3 = NoGpio;                ///< D3 GPIO.
                BoardLine     reset = {};                 ///< Its reset (EN; asserted = in reset).
                BoardLine     power = {};                 ///< Its supply (asserted = powered).
                BoardLine     antenna = {}; ///< Its antenna switch (asserted = the external one); none: one antenna.
                /** The coprocessor's chip as ESP-IDF numbers it (`esp_chip_id_t`: 13 the ESP32-C6): its
                    firmware images must be for it (devplan/update.md §22). */
                uint16_t chipId = 0;
};

/** @brief A battery gauge's chip (`BoardPower::gauge`). */
enum class BoardGauge : uint8_t {
        None,   ///< No battery reading.
        Ina226, ///< TI INA226: the pack's voltage and the current through a shunt.
};

/** @brief Inertial sensors (devplan/imu.md). */
enum class BoardImuChip : uint8_t {
        None,   ///< None.
        Bmi270, ///< Bosch BMI270: accelerometer and gyroscope.
};

/** @brief An inertial sensor. */
struct BoardImu {
                BoardImuChip chip = BoardImuChip::None;
                uint8_t      i2c = 0;            ///< Its bus (`Board::i2c`'s index).
                uint8_t      address = 0;        ///< Its 7-bit address.
                bool         wakesBoard = false; ///< Its INT1 switches the board on from off.
                int8_t axes[3] = {1, 2, 3}; ///< The chip's axis for the display's x, y, z (1-3; negative: flipped).
};

/** @brief Real-time clock chips (devplan/time.md §10). */
enum class BoardRtcChip : uint8_t {
        None,   ///< None (the chip's RTC domain keeps time only across resets).
        Rx8130, ///< Epson RX8130CE, battery-backed.
};

/** @brief A battery-backed real-time clock. */
struct BoardRtc {
                BoardRtcChip chip = BoardRtcChip::None;
                uint8_t      i2c = 0;            ///< Its bus (`Board::i2c`'s index).
                uint8_t      address = 0;        ///< Its 7-bit address.
                bool         wakesBoard = false; ///< Its interrupt switches the board on from off.
};

/**
 * @brief The board's power (devplan/power.md): its battery's gauge and pack, the charger's
 *        lines, the power-off line, switchable supplies. Absent where it isn't.
 */
struct BoardPower {
                BoardGauge gauge = BoardGauge::None;
                uint8_t    i2c = 0;                ///< The gauge's bus (`Board::i2c`).
                uint8_t    address = 0;            ///< Its 7-bit address.
                uint16_t   shuntMicroOhm = 0;      ///< Its shunt: the current is the shunt's voltage over this.
                bool       chargeNegative = false; ///< The shunt reads charging as negative current.
                uint8_t    cells = 0;              ///< Li-ion cells in series (0: no battery).
                uint16_t   packMilliOhm = 0;       ///< The pack's resistance (the rest voltage's correction).
                BoardLine  chargeOn = {};          ///< The charger enabled (asserted = charging allowed).
                BoardLine  chargeFast = {};        ///< Its higher current (asserted = the higher).
                uint16_t   chargeMa = 0;           ///< Its input current without `chargeFast` (what it takes from USB).
                uint16_t   chargeFastMa = 0;       ///< With it.
                /** The charger's input is the console's USB port: `auto` takes the higher current only
                    when no computer is on it (a charger), devplan/power.md §2. */
                bool       chargesFromConsolePort = false;
                BoardLine  chargeStatus = {};      ///< The charger's status pin (an input; its meaning the board's).
                BoardLine  powerOff = {};          ///< Pulsed to turn the board off.
                uint8_t    powerOffPulses = 0;     ///< How many pulses.
                uint16_t   powerOffPulseMs = 0;    ///< Each pulse's high and low time.
                BoardLine  usbA = {};              ///< The USB-A port's 5 V (asserted = on).
                BoardLine  ext5v = {};             ///< External 5 V outputs (asserted = on).
};

/** @brief USB host port (USB 2.0 HS OTG, possibly behind a hub). */
struct BoardUsbHost {
                uint8_t  portCount = 0;  ///< User-facing ports; 0 = no USB host.
                bool     hasHub = false; ///< Ports are behind an on-board hub.
                BoardLine hubReset = {};  ///< Hub reset (asserted = in reset).
                BoardLine vbusOn = {};    ///< VBUS enable, if the board switches it (asserted = powered).
};

/** @brief Ethernet PHY chips. */
enum class BoardEthPhy : uint8_t {
        None,    ///< No Ethernet.
        Ip101gr, ///< IC+ IP101GR(R) 10/100.
};

/** @brief RMII Ethernet. */
struct BoardEthernet {
                BoardEthPhy phy = BoardEthPhy::None; ///< PHY chip.
                uint8_t     phyAddr = 0;             ///< PHY MDIO address.
                BoardLine   phyReset = {};           ///< PHY reset (asserted = in reset).
                GpioNum     mdc = NoGpio;            ///< MDC GPIO.
                GpioNum     mdio = NoGpio;           ///< MDIO GPIO.
                GpioNum     refClk = NoGpio;         ///< 50 MHz RMII reference clock GPIO.
                bool        refClkIn = true;         ///< True if REF_CLK is supplied by the PHY (input to SoC).
                GpioNum     txEn = NoGpio;           ///< TX_EN GPIO.
                GpioNum     txd0 = NoGpio;           ///< TXD0 GPIO.
                GpioNum     txd1 = NoGpio;           ///< TXD1 GPIO.
                GpioNum     crsDv = NoGpio;          ///< CRS_DV GPIO.
                GpioNum     rxd0 = NoGpio;           ///< RXD0 GPIO.
                GpioNum     rxd1 = NoGpio;           ///< RXD1 GPIO.
                GpioNum     ppsOut = NoGpio;         ///< The 1588 clock's PPS output (1 Hz, rising on the second).
};

/** @brief Audio codec chips. */
enum class BoardAudioCodec : uint8_t {
        None,   ///< No audio.
        Es8311, ///< Everest ES8311 mono codec.
        Es8388, ///< Everest ES8388 stereo codec (played only: its inputs aren't the board's capture).
};

/** @brief What the board captures with, on its I2S data-in line. */
enum class BoardAudioAdc : uint8_t {
        None,   ///< Nothing (the board doesn't capture).
        Es7210, ///< Everest ES7210 beside the codec: four inputs in TDM.
        Es8311, ///< The ES8311 codec's own ADC: one analog mic input (`devplan/audio.md` §29).
};

/** @brief I2S audio codec. */
struct BoardAudio {
                BoardAudioCodec codec = BoardAudioCodec::None; ///< Codec chip.
                uint8_t         i2c = 0; ///< Bus the codec is controlled on (`Board::i2c`'s index).
                uint8_t         i2cAddr = 0;                   ///< Codec 7-bit I2C address.
                GpioNum         mclk = NoGpio;                 ///< I2S MCLK GPIO.
                GpioNum         bclk = NoGpio;                 ///< I2S BCLK GPIO.
                GpioNum         ws = NoGpio;                   ///< I2S WS / LRCK GPIO.
                GpioNum         dout = NoGpio;                 ///< I2S data out of the SoC (to the DAC).
                GpioNum         din = NoGpio;                  ///< I2S data into the SoC (from the ADC).
                BoardLine       powerOn = {};                  ///< Codec supply enable (asserted = powered).
                BoardLine       speakerOn = {};                ///< The speaker's amplifier enable (on while it plays).
                BoardLine       headphoneDetect = {};          ///< Asserted with headphones in (the speaker off then).
                bool            speakerLeftOnly = false; ///< The amplifier takes the left output: mixed down for it.
                BoardAudioAdc   adc = BoardAudioAdc::None; ///< A capture chip on `din`.
                uint8_t         adcAddr = 0;               ///< Its 7-bit I2C address (on `i2c`).
};

/**
 * @brief Reads the board's serial number into @p out (@p size bytes, NUL ended):
 *        each board says where its own is (`devplan/notifications.md` §2).
 * @return Its length (0: none).
 */
using BoardSerialReader = size_t (*)(char *out, size_t size);

/**
 * @brief The chip's factory MAC address from its eFuses, as 12 lower-case hex
 *        digits: a board's serial reader when the chip's identity is the board's.
 */
size_t chipMacSerial(char *out, size_t size);

/** @brief A board without a serial number: "" (the default reader). */
inline size_t noSerial(char *out, size_t size) {
        if (out != nullptr && size > 0) out[0] = '\0';
        return 0;
}

/**
 * @brief What a pad is to the board (`devplan/io.md` §3.1-§3.3).
 */
enum class BoardPinUse : uint8_t {
        Fixed,  ///< Wired to something a change would break (a crystal, the USB console): changed only by force.
        Device, ///< Wired to an on-board device, whose driver claims it while it runs.
        Free,   ///< Brought out to a connector or unused on the board: the user's.
};

/** @brief A pad the board connects (`Board::pins`). */
struct BoardPin {
                GpioNum     gpio = NoGpio;           ///< The GPIO.
                BoardPinUse use = BoardPinUse::Free; ///< What it is to the board.
                const char *label = "";              ///< What it is wired to (`UEXT UART0 TX`), or "".
                const char *note = "";               ///< On-board parts on it, jumpers, caveats; or "".
                uint8_t     analogDivider = 0;       ///< It reads what it senses divided by this (VBAT/2: 2), or 0.
};

/** @brief A pin of a connector (`BoardConnector::pins`), in the connector's numbering from 1. */
struct BoardConnectorPin {
                GpioNum     gpio = NoGpio; ///< The GPIO on it, or `NoGpio` for a supply or another signal.
                const char *label = "";    ///< For a pin without a GPIO: `3.3V`, `GND`, `EN`.
};

/** @brief A connector the board brings pads out to (`Board::connectors`). */
struct BoardConnector {
                const char                   *name = "";        ///< Its silkscreen name (`UEXT`).
                const char                   *description = ""; ///< What it is, for people.
                uint8_t                       columns = 1;      ///< Rows of pins: pin 1 first, across a row.
                bool                          fitted = true;    ///< False for a footprint without the header.
                Span<const BoardConnectorPin> pins;             ///< Pin 1 first.
};

/** @brief A complete board description. */
struct Board {
                const char   *name = "";                     ///< Human-readable board name.
                uint32_t      xtalHz = 0;                    ///< Main crystal frequency.
                uint32_t      flashBytes = 0;                ///< Flash size.
                uint32_t      psramBytes = 0;                ///< PSRAM size (0 = none).
                BoardMemSpace memSpaces[MemSpaceCount] = {}; ///< Indexed by `MemSpace`.
                Span<const BoardI2cBus>   i2c;           ///< The I2C buses, `i2c0` first (at most `MaxI2cBuses`).
                Span<const BoardExpander> expanders;     ///< IO expanders (at most `MaxExpanders`).
                Span<const BoardLineStep> powerOn;       ///< Lines set at boot, in order, before any driver starts.
                bool          usbSerialJtag = false; ///< USB-Serial/JTAG is wired to a connector (the console port).
                bool              usbDeviceOnConsole = false; ///< The OTG FS controller can take the console port.
                BoardUart     uart = {};             ///< Auxiliary serial UART.
                BoardLine         statusLed = {};        ///< User LED (asserted = lit).
                BoardLine         userButton = {};       ///< User button (asserted = pressed).
                BoardSdCard   sdCard = {};           ///< microSD.
                BoardDisplay  display = {};          ///< Display output.
                BoardUsbHost  usbHost = {};          ///< USB host.
                BoardEthernet ethernet = {};         ///< Ethernet.
                BoardAudio    audio = {};            ///< Audio.
                BoardSerialReader serial = noSerial;     ///< Reads its serial number.
                Span<const BoardPin>       pins; ///< Every pad the board connects, by GPIO (`devplan/io.md` §3.1).
                Span<const BoardConnector> connectors;            ///< Where pads are brought out.
                uint8_t           jpegCodecs = 0;        ///< JPEG codec blocks (`devplan/images.md` §3c): `jpeg0`...
                BoardKeyboard              keyboard = {};         ///< A keyboard on a bus (attachable), if any.
                BoardTouch                 touch = {};            ///< A touch screen, if any.
                BoardWifi                  wifi = {};             ///< A Wi-Fi coprocessor, if any.
                BoardPower                 power = {};            ///< Its battery and power lines, if any.
                BoardRtc                   rtc = {};              ///< A battery-backed clock, if any.
                BoardImu                   imu = {};              ///< An inertial sensor, if any.

                /** @brief Returns the heap mapping for @p space. */
                constexpr const BoardMemSpace &memSpace(MemSpace space) const {
                        return memSpaces[static_cast<size_t>(space)];
                }
};

BMDS_NAMESPACE_END

// The selected board's definition (found via the board include directory).
#include <bmds/boarddef.h>

BMDS_NAMESPACE_BEGIN

/**
 * @brief Returns the selected board's definition.
 * @nonblocking @isrsafe
 */
constexpr const Board &board() {
        return Detail::BoardDefinition;
}

namespace Detail {

        // The board's pin table against the rest of its definition (devplan/io.md §3.1): checked
        // at compile time, so the table the I/O view shows can't drift from what drivers use.

        constexpr bool boardHasPin(const Board &b, GpioNum gpio) {
                if (gpio == NoGpio) return true;
                for (const BoardPin &p : b.pins)
                        if (p.gpio == gpio) return true;
                return false;
        }

        constexpr bool boardPinsSorted(const Board &b) {
                for (size_t i = 0; i < b.pins.size(); ++i) {
                        if (b.pins[i].gpio == NoGpio) return false;
                        if (i > 0 && b.pins[i].gpio <= b.pins[i - 1].gpio) return false;
                }
                return true;
        }

        constexpr bool boardDevicePinsListed(const Board &b) {
                for (const BoardI2cBus &bus : b.i2c)
                        if (!boardHasPin(b, bus.sda) || !boardHasPin(b, bus.scl)) return false;
                for (const BoardLineStep &step : b.powerOn)
                        if (!boardHasPin(b, step.line.gpio)) return false;
                const GpioNum used[] = {
                        b.uart.tx,
                        b.uart.rx,
                        b.statusLed.gpio,
                        b.userButton.gpio,
                        b.sdCard.clk,
                        b.sdCard.cmd,
                        b.sdCard.d0,
                        b.sdCard.d1,
                        b.sdCard.d2,
                        b.sdCard.d3,
                        b.sdCard.cardDetect.gpio,
                        b.sdCard.powerOn.gpio,
                        b.display.reset.gpio,
                        b.display.backlight.gpio,
                        b.keyboard.interrupt.gpio,
                        b.usbHost.hubReset.gpio,
                        b.usbHost.vbusOn.gpio,
                        b.ethernet.phyReset.gpio,
                        b.ethernet.mdc,
                        b.ethernet.mdio,
                        b.ethernet.refClk,
                        b.ethernet.txEn,
                        b.ethernet.txd0,
                        b.ethernet.txd1,
                        b.ethernet.crsDv,
                        b.ethernet.rxd0,
                        b.ethernet.rxd1,
                        b.ethernet.ppsOut,
                        b.audio.mclk,
                        b.audio.bclk,
                        b.audio.ws,
                        b.audio.dout,
                        b.audio.din,
                        b.audio.powerOn.gpio,
                };
                for (GpioNum g : used)
                        if (!boardHasPin(b, g)) return false;
                return true;
        }

        constexpr bool boardConnectorPinsListed(const Board &b) {
                for (const BoardConnector &c : b.connectors)
                        for (const BoardConnectorPin &p : c.pins)
                                if (!boardHasPin(b, p.gpio)) return false;
                return true;
        }

        // A line names a GPIO or an expander the board lists, not both.
        constexpr bool boardLineValid(const Board &b, const BoardLine &l) {
                if (l.gpio != NoGpio && l.expander != NoExpander) return false;
                if (l.expander != NoExpander && (l.expander >= b.expanders.size() || l.pin > 7)) return false;
                return true;
        }

        constexpr bool boardLinesValid(const Board &b) {
                const BoardLine lines[] = {
                        b.statusLed,
                        b.userButton,
                        b.sdCard.cardDetect,
                        b.sdCard.powerOn,
                        b.display.reset,
                        b.display.backlight,
                        b.keyboard.interrupt,
                        b.usbHost.hubReset,
                        b.usbHost.vbusOn,
                        b.ethernet.phyReset,
                        b.audio.powerOn,
                        b.audio.speakerOn,
                        b.audio.headphoneDetect,
                };
                for (const BoardLine &l : lines)
                        if (!boardLineValid(b, l)) return false;
                for (const BoardLineStep &step : b.powerOn)
                        if (!step.line.isValid() || !boardLineValid(b, step.line)) return false;
                return true;
        }

        // Buses and expanders within their limits; every device's bus one the board lists.
        constexpr bool boardBusesValid(const Board &b) {
                if (b.i2c.size() > MaxI2cBuses || b.expanders.size() > MaxExpanders) return false;
                for (const BoardExpander &e : b.expanders) {
                        if (e.i2c >= b.i2c.size()) return false;
                        for (const BoardExpanderPin &p : e.pins)
                                if (p.pin > 7) return false;
                }
                if (b.display.link != BoardDisplayLink::None && b.display.i2c >= b.i2c.size()) return false;
                if (b.display.link == BoardDisplayLink::Panel && b.display.panels.size() == 0) return false;
                if (b.keyboard.chip != BoardKeyboardChip::None && b.keyboard.i2c >= b.i2c.size()) return false;
                if (b.audio.codec != BoardAudioCodec::None && b.audio.i2c >= b.i2c.size()) return false;
                if (b.audio.adc == BoardAudioAdc::Es8311 && b.audio.codec != BoardAudioCodec::Es8311) return false;
                return true;
        }

} // namespace Detail

static_assert(Detail::boardPinsSorted(board()), "the board's pins must be listed once each, by GPIO number");
static_assert(Detail::boardLinesValid(board()),
              "a board line names both a GPIO and an expander, or an expander the board hasn't");
static_assert(Detail::boardBusesValid(board()),
              "too many buses or expanders, a device on a bus the board hasn't, or an ES8311 ADC with another codec");
static_assert(Detail::boardDevicePinsListed(board()), "a GPIO the board's devices use is missing from its pins");
static_assert(Detail::boardConnectorPinsListed(board()), "a connector's GPIO is missing from the board's pins");

BMDS_NAMESPACE_END
