/**
 * @file      m5tab5keyboard.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * M5Stack's Tab5 Keyboard (devplan/tab5.md step 7, docs/boards/m5stack-tab5.md "The keyboard"):
 * its I²C protocol (M5Stack's Tab5_Keyboard-I2C-Protocol V1.0) in normal mode, BMDS's own keymap
 * from its legends (M5Stack's firmware's table, user_keyboard_handle.c, for what each key means).
 */

#include <driver/gpio.h>
#include <bmds/board.h>
#include <bmds/i2cbus.h>
#include <bmds/input.h>
#include <bmds/log.h>
#include <bmds/m5tab5keyboard.h>
#include <bmds/placement.h>
#include <bmds/staticobject.h>
#include <bmds/system.h>

BMDS_NAMESPACE_BEGIN

namespace {

        // Its registers.
        constexpr uint8_t RegIntConfig = 0x00; // bit 0: normal mode's events raise the line
        constexpr uint8_t RegIntStatus = 0x01; // written 0: the line let go
        constexpr uint8_t RegEventCount = 0x02;
        constexpr uint8_t RegMode = 0x10;     // 0: normal (raw keys)
        constexpr uint8_t RegLedMode = 0x11;  // 1: the LEDs ours (0: the keyboard's own)
        constexpr uint8_t RegKeyEvent = 0x20; // bit 7 pressed, 6:4 row, 3:0 column; 0xff: none
        constexpr uint8_t RegLeds = 0x60;     // LED 0 B, G, R, a byte unused, LED 1 B, G, R
        constexpr uint8_t RegVersion = 0xfe;
        constexpr uint8_t NoEvent = 0xff;

        constexpr unsigned int BusTimeoutMs = 50;
        constexpr uint32_t     BusHz = 100'000;
        constexpr unsigned int AttachTries = 10; // its MCU starting as it is plugged in
        constexpr unsigned int AttachRetryMs = 50;
        constexpr size_t       MaxDrains = 8; // passes while the line stays low (events arriving)

        constexpr uint32_t TapMs = 300;       // Aa down and up within this: a tap
        constexpr uint32_t DoubleTapMs = 400; // two taps' starts within this: Caps Lock

        // The LEDs: LED 0 (by Aa) Caps Lock, dimmer for a shift waiting; LED 1 sym held.
        constexpr uint32_t CapsRgb = 0x00c040;
        constexpr uint32_t OneShotRgb = 0x002010;
        constexpr uint32_t SymRgb = 0x2040ff;

        constexpr uint8_t Rows = 5, Columns = 14;

        // HID usages (the boot report's).
        constexpr uint8_t CapsLockUsage = 0x39;
        constexpr uint8_t ModLeftCtrl = 0x01, ModLeftShift = 0x02, ModLeftAlt = 0x04;

        // A key's meaning: its usage and whether it types shifted, plain and with sym.
        struct KeyDef {
                        uint8_t usage;
                        bool    shift;
                        uint8_t symUsage;
                        bool    symShift;
        };
        constexpr KeyDef Same(uint8_t usage, bool shift = false) {
                return {usage, shift, usage, shift};
        }
        constexpr KeyDef None = {0, false, 0, false}; // sym, Aa, ctrl, alt: handled apart

        // The 5×14 matrix by the legends (row 0 at the top). Shifted where the legend is.
        constexpr KeyDef Keys[Rows][Columns] = {
                // esc 1..0 - + del; sym: F1-F12, Insert
                {Same(0x29),
                 {0x1e, false, 0x3a, false},
                 {0x1f, false, 0x3b, false},
                 {0x20, false, 0x3c, false},
                 {0x21, false, 0x3d, false},
                 {0x22, false, 0x3e, false},
                 {0x23, false, 0x3f, false},
                 {0x24, false, 0x40, false},
                 {0x25, false, 0x41, false},
                 {0x26, false, 0x42, false},
                 {0x27, false, 0x43, false},
                 {0x2d, false, 0x44, false},
                 {0x2e, true, 0x45, false},
                 {0x4c, false, 0x49, false}},
                // `~ !? @ # $ % ^ & */ (< )> [{ ]} \|
                {{0x35, false, 0x35, true},
                 {0x1e, true, 0x38, true},
                 Same(0x1f, true),
                 Same(0x20, true),
                 Same(0x21, true),
                 Same(0x22, true),
                 Same(0x23, true),
                 Same(0x24, true),
                 {0x25, true, 0x38, false},
                 {0x26, true, 0x36, true},
                 {0x27, true, 0x37, true},
                 {0x2f, false, 0x2f, true},
                 {0x30, false, 0x30, true},
                 {0x31, false, 0x31, true}},
                // tab q w e r t y u i o p ;: '" backspace
                {Same(0x2b),
                 Same(0x14),
                 Same(0x1a),
                 Same(0x08),
                 Same(0x15),
                 Same(0x17),
                 Same(0x1c),
                 Same(0x18),
                 Same(0x0c),
                 Same(0x12),
                 Same(0x13),
                 {0x33, false, 0x33, true},
                 {0x34, false, 0x34, true},
                 Same(0x2a)},
                // sym Aa a s d f g h j k l up(PgUp) _= enter
                {None,
                 None,
                 Same(0x04),
                 Same(0x16),
                 Same(0x07),
                 Same(0x09),
                 Same(0x0a),
                 Same(0x0b),
                 Same(0x0d),
                 Same(0x0e),
                 Same(0x0f),
                 {0x52, false, 0x4b, false},
                 {0x2d, true, 0x2e, false},
                 Same(0x28)},
                // ctrl alt z x c v b n m ., left(Home) down(PgDn) right(End) space
                {None,
                 None,
                 Same(0x1d),
                 Same(0x1b),
                 Same(0x06),
                 Same(0x19),
                 Same(0x05),
                 Same(0x11),
                 Same(0x10),
                 {0x37, false, 0x36, false},
                 {0x50, false, 0x4a, false},
                 {0x51, false, 0x4e, false},
                 {0x4f, false, 0x4d, false},
                 Same(0x2c)},
        };

        constexpr uint8_t SymRow = 3, SymCol = 0, AaRow = 3, AaCol = 1, CtrlRow = 4, CtrlCol = 0, AltRow = 4,
                          AltCol = 1;

        constinit StaticObject<M5Tab5Keyboard> keyboard;

        uint32_t nowMs() {
                return static_cast<uint32_t>(System::uptimeUs() / 1000);
        }

} // namespace

Error M5Tab5Keyboard::init() {
        const BoardKeyboard &b = board().keyboard;
        if (b.chip != BoardKeyboardChip::M5Tab5Keyboard || keyboard.isCreated()) return Error::Ok;
        if (!b.interrupt.isGpio()) return Error::NotSupported; // its edges are what wake the driver
        keyboard.create();
        M5Tab5Keyboard &k = *keyboard;
        const IoUse     uses[] = {{Io::pad(b.interrupt.gpio), "keyboard interrupt"}};
        IoResource      blocked = NoIoResource;
        auto [claim, cerr] = Io::claim("keyboard", uses, 0, &blocked);
        if (cerr.isError()) {
                bmdsWarn("Keyboard: its interrupt line is taken: %s", cerr.desc());
                return cerr;
        }
        k._claim = std::move(claim);
        // Low while events wait, and (pulled down) while the keyboard is away: every edge wakes the
        // task, which reads the line to tell which.
        const auto    pin = static_cast<gpio_num_t>(b.interrupt.gpio);
        gpio_config_t io = {};
        const int     gpio = b.interrupt.gpio; // a GPIO (checked above); masked: a board without one's
        io.pin_bit_mask = 1ull << (gpio & 63); // -1 is a constant the compiler would shift by
        io.mode = GPIO_MODE_INPUT;
        io.pull_down_en = GPIO_PULLDOWN_ENABLE;
        io.intr_type = GPIO_INTR_ANYEDGE;
        esp_err_t err = gpio_config(&io);
        if (err == ESP_OK) {
                err = gpio_install_isr_service(0);
                if (err == ESP_ERR_INVALID_STATE) err = ESP_OK; // installed by another driver
        }
        if (err == ESP_OK) err = gpio_isr_handler_add(pin, lineIsr, &k);
        if (err != ESP_OK) return Error::fromEspErr(err);
        (void)Input::addLocksListener(locksChanged, &k);
        k._locks.store(Input::locks(), std::memory_order_release);
        Task::Config tc;
        tc.name = "keyboard";
        tc.stackBytes = 3072;
        tc.priority = 4; // as the USB host's
        return k._task.start(tc, entry, &k);
}

BMDS_ISR_ATTR void M5Tab5Keyboard::lineIsr(void *arg) {
        static_cast<M5Tab5Keyboard *>(arg)->_wake.releaseFromIsr();
        return;
}

void M5Tab5Keyboard::locksChanged(void *arg, uint8_t locks) {
        auto *self = static_cast<M5Tab5Keyboard *>(arg);
        self->_locks.store(locks, std::memory_order_release);
        self->_locksChanged.store(true, std::memory_order_release);
        self->_wake.release();
        return;
}

void M5Tab5Keyboard::emit(void *, const KeyEvent &event) {
        Input::key(event);
        return;
}

void M5Tab5Keyboard::entry(void *arg) {
        static_cast<M5Tab5Keyboard *>(arg)->run();
        for (;;) Task::sleep(WaitForever);
}

bool M5Tab5Keyboard::isLineAsserted() const {
        const BoardLine &l = board().keyboard.interrupt;
        return (gpio_get_level(static_cast<gpio_num_t>(l.gpio)) != 0) != l.activeLow;
}

// Woken by the line's edges, Input's lock changes and the next key repeat: nothing else.
void M5Tab5Keyboard::run() {
        // At the start, tried whatever the line says: low is a keyboard with keys already queued
        // (Esc held at power on) as well as no keyboard; the bus tells them apart.
        if (attach().isOk() && isLineAsserted() && drain().isError()) detach();
        for (;;) {
                const uint32_t repeatIn = _attached ? _decoder.repeat(nowMs(), emit, this) : KeyboardDecoder::NoRepeat;
                (void)_wake.acquire(repeatIn == KeyboardDecoder::NoRepeat ? WaitForever : repeatIn);
                while (_wake.tryAcquire().isOk()) {} // all of them seen below
                if (_locksChanged.exchange(false, std::memory_order_acq_rel)) {
                        _decoder.setLocks(_locks.load(std::memory_order_acquire));
                        showLeds();
                }
                if (!_attached) {
                        // Its pull-up: it came; keys it queued as it started, keyed at once.
                        if (!isLineAsserted() && attach().isOk() && isLineAsserted() && drain().isError()) detach();
                        continue;
                }
                if (isLineAsserted() && drain().isError()) detach(); // no answer: it went
        }
}

Error M5Tab5Keyboard::attach() {
        const BoardKeyboard &b = board().keyboard;
        I2cBus              *bus = I2cBus::bus(b.i2c);
        if (bus == nullptr) return Error::NotExist;
        if (_device == nullptr) {
                auto [device, err] = bus->device(b.address, BusHz, BusTimeoutMs);
                if (err.isError()) return err;
                _device = device;
        }
        Error   err;
        uint8_t version = 0;
        for (unsigned int i = 0; i < AttachTries; ++i) {
                if (i != 0) Task::sleep(AttachRetryMs);
                auto [v, verr] = _device->readRegister(RegVersion, BusTimeoutMs);
                err = verr;
                if (err.isOk()) {
                        version = v;
                        break;
                }
        }
        // Normal mode (raw keys; its default: set only if it isn't, as a switch empties the queue,
        // and a key held as it started must reach the AttachKey handler), only its events raising
        // the line, the LEDs ours. Its queue is kept: drained by the caller.
        if (err.isOk()) {
                auto [mode, merr] = _device->readRegister(RegMode, BusTimeoutMs);
                err = merr;
                if (err.isOk() && mode != 0) err = _device->writeRegister(RegMode, 0, BusTimeoutMs);
        }
        if (err.isOk()) err = _device->writeRegister(RegIntConfig, 0x01, BusTimeoutMs);
        if (err.isOk()) err = _device->writeRegister(RegLedMode, 1, BusTimeoutMs);
        if (err.isError()) return err;
        const bool was = _attached;
        _attached = true;
        _attachedMs = nowMs();
        _ctrl = _alt = _aa = _aaUsed = _oneShot = _sym = false;
        for (Down &d : _down) d = Down();
        _decoder.setLocks(_locks.load(std::memory_order_acquire));
        _ledsShown = 0xff;
        showLeds();
        bmdsInfo("Keyboard: Tab5 Keyboard attached (firmware %u)", unsigned(version));
        if (!was) Input::keyboardAttached(true);
        return Error::Ok;
}

void M5Tab5Keyboard::detach() {
        if (_attached) Input::keyboardAttached(false);
        _attached = false;
        _decoder.releaseAll(emit, this);
        for (Down &d : _down) d = Down();
        bmdsInfo("Keyboard: Tab5 Keyboard detached");
        return;
}

// The events waiting, each keyed; the line let go; again while it stays low.
Error M5Tab5Keyboard::drain() {
        for (size_t pass = 0; pass < MaxDrains; ++pass) {
                auto [count, err] = _device->readRegister(RegEventCount, BusTimeoutMs);
                if (err.isError()) return err;
                for (uint8_t i = 0; i < count; ++i) {
                        auto [event, eerr] = _device->readRegister(RegKeyEvent, BusTimeoutMs);
                        if (eerr.isError()) return eerr;
                        if (event == NoEvent) break;
                        key(uint8_t((event >> 4) & 0x07), uint8_t(event & 0x0f), (event & 0x80) != 0);
                }
                const Error cerr = _device->writeRegister(RegIntStatus, 0, BusTimeoutMs);
                if (cerr.isError()) return cerr;
                if (!isLineAsserted()) break;
        }
        return Error::Ok;
}

void M5Tab5Keyboard::key(uint8_t row, uint8_t col, bool pressed) {
        if (row >= Rows || col >= Columns) return;
        const uint32_t now = nowMs();
        if (row == SymRow && col == SymCol) {
                _sym = pressed;
                showLeds();
                return;
        }
        if (row == CtrlRow && col == CtrlCol) {
                _ctrl = pressed;
                send();
                return;
        }
        if (row == AltRow && col == AltCol) {
                _alt = pressed;
                send();
                return;
        }
        if (row == AaRow && col == AaCol) {
                if (pressed) {
                        _aa = true;
                        _aaUsed = false;
                        _aaDownMs = now;
                        send();
                        return;
                }
                _aa = false;
                send();
                if (!_aaUsed && now - _aaDownMs < TapMs) {
                        // A tap: the next key shifted; a second tap soon after: Caps Lock instead.
                        if (_aaTapMs != 0 && _aaDownMs - _aaTapMs < DoubleTapMs) {
                                _oneShot = false;
                                _aaTapMs = 0;
                                tapLock(CapsLockUsage);
                        } else {
                                _oneShot = true;
                                _aaTapMs = _aaDownMs;
                        }
                } else {
                        _aaTapMs = 0;
                }
                showLeds();
                return;
        }
        const KeyDef &def = Keys[row][col];
        if (def.usage == 0) return;
        if (pressed) {
                if (_aa) _aaUsed = true;
                _aaTapMs = 0;
                Down *slot = nullptr;
                for (Down &d : _down)
                        if (d.usage == 0) {
                                slot = &d;
                                break;
                        }
                if (slot == nullptr) return; // six keys down already: a boot report's most
                // The layer as the key goes down: its release ends what its press began.
                slot->row = row;
                slot->col = col;
                slot->usage = _sym ? def.symUsage : def.usage;
                slot->shift = (_sym ? def.symShift : def.shift) || _oneShot;
                // Held as it came (or as the system started): Esc there starts recovery.
                if (nowMs() - _attachedMs < Input::AttachKeyMs) Input::attachKey(slot->usage);
                if (_oneShot) {
                        _oneShot = false;
                        showLeds();
                }
        } else {
                for (Down &d : _down)
                        if (d.row == row && d.col == col) d = Down();
        }
        send();
        return;
}

// The keys down as a boot report: the modifiers held (Shift with Aa, or for a key typed
// shifted), then up to six usages.
void M5Tab5Keyboard::send() {
        uint8_t report[8] = {};
        uint8_t mods = 0;
        if (_ctrl) mods |= ModLeftCtrl;
        if (_alt) mods |= ModLeftAlt;
        if (_aa) mods |= ModLeftShift;
        size_t n = 2;
        for (const Down &d : _down) {
                if (d.usage == 0) continue;
                if (d.shift) mods |= ModLeftShift;
                report[n++] = d.usage;
        }
        report[0] = mods;
        if (_decoder.report(Span<const uint8_t>(report, sizeof(report)), nowMs(), emit, this)) {
                _locks.store(_decoder.locks(), std::memory_order_release);
                Input::setLocks(_decoder.locks()); // every keyboard's (this one's LEDs from its listener)
        }
        return;
}

// A lock key pressed and let go at once, with whatever else is down.
void M5Tab5Keyboard::tapLock(uint8_t usage) {
        for (Down &d : _down)
                if (d.usage == 0) {
                        d.usage = usage;
                        d.row = d.col = 0xfe; // no key of the matrix
                        send();
                        d = Down();
                        send();
                        return;
                }
        return;
}

void M5Tab5Keyboard::showLeds() {
        if (!_attached) return;
        const bool    caps = (_locks.load(std::memory_order_acquire) & KeyEvent::CapsLock) != 0;
        const uint8_t state = uint8_t((caps ? 1 : 0) | (_oneShot ? 2 : 0) | (_sym ? 4 : 0));
        if (state == _ledsShown) return;
        const uint32_t led0 = caps ? CapsRgb : (_oneShot ? OneShotRgb : 0);
        const uint32_t led1 = _sym ? SymRgb : 0;
        const uint8_t  data[] = {RegLeds, uint8_t(led0), uint8_t(led0 >> 8), uint8_t(led0 >> 16),
                                 0,       uint8_t(led1), uint8_t(led1 >> 8), uint8_t(led1 >> 16)};
        if (_device->write(ByteSpan(data, sizeof(data)), BusTimeoutMs).isOk()) _ledsShown = state;
        return;
}

BMDS_NAMESPACE_END
