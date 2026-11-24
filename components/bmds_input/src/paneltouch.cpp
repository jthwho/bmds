/**
 * @file      paneltouch.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * A touch screen as a pointer (devplan/tab5.md §5, step 9). The ST712x's protocol, from M5Stack's
 * drivers (esp_lcd_touch_st7121.c, M5GFX's Touch_ST7123): 16-bit registers, high byte first; at
 * 0x0010 a status byte (bit 3: points reported), at 0x0009 how many, at 0x0014 seven bytes a point
 * (bit 7 of the first: valid; x in its low 6 bits and the next byte, then y's two, area,
 * intensity, a byte reserved); at 0x0005 the coordinates' range.
 */

#include <driver/gpio.h>
#include <bmds/board.h>
#include <bmds/display.h>
#include <bmds/i2cbus.h>
#include <bmds/input.h>
#include <bmds/inputevent.h>
#include <bmds/log.h>
#include <bmds/paneltouch.h>
#include <bmds/placement.h>
#include <bmds/staticobject.h>
#include <bmds/system.h>
#include <bmds/uiscale.h>

BMDS_NAMESPACE_BEGIN

namespace {

        constexpr uint16_t RegVersion = 0x0000;
        constexpr uint16_t RegRange = 0x0005; // max x (2), max y (2), most points (1)
        constexpr uint16_t RegPoints = 0x0009;
        constexpr uint16_t RegStatus = 0x0010;
        constexpr uint16_t RegReports = 0x0014;
        constexpr uint8_t  StatusWithPoints = 0x08;
        constexpr size_t   PointBytes = 7;
        constexpr size_t   MaxPoints = 10;

        constexpr unsigned int BusTimeoutMs = 50;
        constexpr uint32_t     BusHz = 400'000;
        constexpr unsigned int AttachTries = 6; // its firmware starting with the panel's
        constexpr unsigned int AttachRetryMs = 50;
        constexpr int          SlopLogical = 8; // moved further than this: a drag

        constinit StaticObject<PanelTouch> touch;

        uint32_t nowMs() {
                return static_cast<uint32_t>(System::uptimeUs() / 1000);
        }

} // namespace

Error PanelTouch::init() {
        const BoardTouch &b = board().touch;
        if (b.chip != BoardTouchChip::St712x || touch.isCreated()) return Error::Ok;
        if (!b.interrupt.isGpio()) return Error::NotSupported; // its edges are what wake the driver
        touch.create();
        PanelTouch &t = *touch;
        const IoUse uses[] = {{Io::pad(b.interrupt.gpio), "touch interrupt"}};
        IoResource  blocked = NoIoResource;
        auto [claim, cerr] = Io::claim("touch", uses, 0, &blocked);
        if (cerr.isError()) {
                bmdsWarn("Touch: its interrupt line is taken: %s", cerr.desc());
                return cerr;
        }
        t._claim = std::move(claim);
        // Pulsed as each report is ready: its leading edge wakes the task (the board's pull-up).
        const auto    pin = static_cast<gpio_num_t>(b.interrupt.gpio);
        gpio_config_t io = {};
        const int     gpio = b.interrupt.gpio; // a GPIO (checked above); masked: a board without one's
        io.pin_bit_mask = 1ull << (gpio & 63);
        io.mode = GPIO_MODE_INPUT;
        io.intr_type = b.interrupt.activeLow ? GPIO_INTR_NEGEDGE : GPIO_INTR_POSEDGE;
        esp_err_t err = gpio_config(&io);
        if (err == ESP_OK) {
                err = gpio_install_isr_service(0);
                if (err == ESP_ERR_INVALID_STATE) err = ESP_OK; // installed by another driver
        }
        if (err == ESP_OK) err = gpio_isr_handler_add(pin, lineIsr, &t);
        if (err != ESP_OK) return Error::fromEspErr(err);
        Task::Config tc;
        tc.name = "touch";
        tc.stackBytes = 3072;
        tc.priority = 4; // as the keyboard's and the USB host's
        return t._task.start(tc, entry, &t);
}

BMDS_ISR_ATTR void PanelTouch::lineIsr(void *arg) {
        static_cast<PanelTouch *>(arg)->_wake.releaseFromIsr();
        return;
}

void PanelTouch::entry(void *arg) {
        static_cast<PanelTouch *>(arg)->run();
        for (;;) Task::sleep(WaitForever);
}

// Woken by the line's edges; while a finger is down, also by the long press's time and
// `HeldCheckMs` (a lift whose report went unseen).
void PanelTouch::run() {
        if (attach().isError()) {
                bmdsWarn("Touch: no controller answers at 0x%02x", unsigned(board().touch.address));
                return;
        }
        for (;;) {
                uint32_t wait = WaitForever;
                if (_gesture == Gesture::Down) {
                        const uint32_t held = nowMs() - _downMs;
                        wait = held >= LongPressMs ? 1 : LongPressMs - held;
                        if (wait > HeldCheckMs) wait = HeldCheckMs;
                } else if (_gesture != Gesture::None) {
                        wait = HeldCheckMs;
                }
                (void)_wake.acquire(wait);
                while (_wake.tryAcquire().isOk()) {} // one read sees them all
                bool     down = false;
                uint16_t x = 0, y = 0;
                if (read(down, x, y).isError()) continue; // the next edge, or check, reads again
                finger(down, x, y, nowMs());
        }
}

Error PanelTouch::attach() {
        const BoardTouch &b = board().touch;
        I2cBus           *bus = I2cBus::bus(b.i2c);
        if (bus == nullptr) return Error::NotExist;
        auto [device, derr] = bus->device(b.address, BusHz, BusTimeoutMs);
        if (derr.isError()) return derr;
        _device = device;
        Error   err;
        uint8_t version = 0, range[5] = {};
        for (unsigned int i = 0; i < AttachTries; ++i) {
                if (i != 0) Task::sleep(AttachRetryMs);
                const uint8_t vreg[] = {uint8_t(RegVersion >> 8), uint8_t(RegVersion)};
                const uint8_t rreg[] = {uint8_t(RegRange >> 8), uint8_t(RegRange)};
                err = _device->writeRead(ByteSpan(vreg, 2), WritableByteSpan(&version, 1), BusTimeoutMs);
                if (err.isOk()) err = _device->writeRead(ByteSpan(rreg, 2), WritableByteSpan(range, 5), BusTimeoutMs);
                if (err.isOk()) break;
        }
        if (err.isError()) return err;
        _maxX = uint16_t(range[0] << 8 | range[1]);
        _maxY = uint16_t(range[2] << 8 | range[3]);
        bmdsInfo("Touch: ST712x (firmware %u), %ux%u, %u points", unsigned(version), unsigned(_maxX), unsigned(_maxY),
                 unsigned(range[4]));
        return Error::Ok;
}

// The first valid point of its report, on the desktop (@p down false: no finger).
Error PanelTouch::read(bool &down, uint16_t &x, uint16_t &y) {
        down = false;
        const uint8_t sreg[] = {uint8_t(RegStatus >> 8), uint8_t(RegStatus)};
        uint8_t       status = 0;
        Error         err = _device->writeRead(ByteSpan(sreg, 2), WritableByteSpan(&status, 1), BusTimeoutMs);
        if (err.isError() || (status & StatusWithPoints) == 0) return err;
        const uint8_t preg[] = {uint8_t(RegPoints >> 8), uint8_t(RegPoints)};
        uint8_t       count = 0;
        err = _device->writeRead(ByteSpan(preg, 2), WritableByteSpan(&count, 1), BusTimeoutMs);
        if (err.isError()) return err;
        if (count > MaxPoints) count = MaxPoints;
        if (count == 0) return Error::Ok;
        uint8_t       reports[MaxPoints * PointBytes];
        const uint8_t rreg[] = {uint8_t(RegReports >> 8), uint8_t(RegReports)};
        err = _device->writeRead(ByteSpan(rreg, 2), WritableByteSpan(reports, size_t(count) * PointBytes),
                                 BusTimeoutMs);
        if (err.isError()) return err;
        for (size_t i = 0; i < count; ++i) {
                const uint8_t *p = reports + i * PointBytes;
                if ((p[0] & 0x80) == 0) continue;
                const uint32_t px = uint32_t(p[0] & 0x3f) << 8 | p[1];
                const uint32_t py = uint32_t(p[2]) << 8 | p[3];
                down = toDesktop(px, py, x, y);
                return Error::Ok;
        }
        return Error::Ok;
}

// The panel's point (@p px, @p py: its controller's range) on the desktop: the picture is turned
// onto the panel by the display's turn, so the point is turned back. @return False if no display.
bool PanelTouch::toDesktop(uint32_t px, uint32_t py, uint16_t &x, uint16_t &y) const {
        auto [display, err] = Display::display(0);
        if (err.isError()) return false;
        Surface       &s = display->surface();
        const uint32_t w = s.width(), h = s.height();
        if (w == 0 || h == 0) return false;
        const Surface::Turn turn = display->turn();
        const bool          quarter = turn == Surface::Turn::Cw90 || turn == Surface::Turn::Ccw90;
        const uint32_t      pw = quarter ? h : w, ph = quarter ? w : h; // the panel's
        if (_maxX != 0) px = px * pw / _maxX;
        if (_maxY != 0) py = py * ph / _maxY;
        if (px >= pw) px = pw - 1;
        if (py >= ph) py = ph - 1;
        uint32_t dx = px, dy = py;
        switch (turn) {
                case Surface::Turn::None: break;
                case Surface::Turn::Cw90: // turned a quarter clockwise onto it: back counter-clockwise
                        dx = py;
                        dy = h - 1 - px;
                        break;
                case Surface::Turn::Half:
                        dx = w - 1 - px;
                        dy = h - 1 - py;
                        break;
                case Surface::Turn::Ccw90:
                        dx = w - 1 - py;
                        dy = px;
                        break;
        }
        x = uint16_t(dx);
        y = uint16_t(dy);
        return true;
}

// The finger @p down at (@p x, @p y), or lifted, as the pointer's tap, drag or long press.
void PanelTouch::finger(bool down, uint16_t x, uint16_t y, uint32_t now) {
        const int slop = UiScale::px(SlopLogical);
        if (!down) {
                if (_gesture == Gesture::Down) { // a tap: a click where it went down
                        send(_downX, _downY, PointerEvent::Left);
                        send(_downX, _downY, 0);
                } else if (_gesture == Gesture::Dragging) {
                        send(_lastX, _lastY, 0);
                }
                _gesture = Gesture::None;
                return;
        }
        if (_gesture == Gesture::None) {
                _gesture = Gesture::Down;
                _downX = _lastX = x;
                _downY = _lastY = y;
                _downMs = now;
                send(x, y, 0); // the pointer there: what it is over shows it
                return;
        }
        if (_gesture == Gesture::Held) return;
        if (_gesture == Gesture::Down) {
                const int ddx = int(x) - int(_downX), ddy = int(y) - int(_downY);
                if (ddx * ddx + ddy * ddy > slop * slop) {
                        send(_downX, _downY, PointerEvent::Left); // pressed where it went down
                        _gesture = Gesture::Dragging;
                } else if (now - _downMs >= LongPressMs) {
                        send(_downX, _downY, PointerEvent::Right);
                        send(_downX, _downY, 0);
                        _gesture = Gesture::Held;
                        return;
                } else {
                        return; // still: a tap or a long press yet
                }
        }
        _lastX = x;
        _lastY = y;
        send(x, y, PointerEvent::Left);
        return;
}

void PanelTouch::send(uint16_t x, uint16_t y, uint8_t buttons) {
        PointerEvent e;
        e.absolute = true;
        e.touch = true;
        e.x = x;
        e.y = y;
        e.buttons = buttons;
        Input::pointer(e);
        return;
}

BMDS_NAMESPACE_END
