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

        // Its counters (devplan/sysmon.md §6), `touch0.*`: how often a finger is reported, and the
        // bus's share of it (devplan/tablet-shell.md step 2).
        using Stat::Kind;
        using Stat::Unit;
        enum : size_t {
                StatReads,
                StatReports,
                StatReadUs,
                StatCount
        };
        constexpr Stat::Desc TouchStats[] = {
                {"reads",
                 Unit::Count,
                 Kind::Total,
                 0,
                 {},
                 "",
                 "Reports read (the line's edges, and checks while held)"},
                {"reports", Unit::Count, Kind::Total, 0, {}, "", "Reports read with a finger in them"},
                {"read_us", Unit::Micros, Kind::Total, 0, {}, "", "Time reading them over I2C"},
        };
        static_assert(sizeof(TouchStats) / sizeof(TouchStats[0]) == StatCount);

} // namespace

PanelTouch::PanelTouch() : _stats(TouchStats, StatCount, readStats, this) {}

void PanelTouch::readStats(void *arg, Span<int64_t> v) {
        const auto &t = *static_cast<const PanelTouch *>(arg);
        v[StatReads] = t._reads;
        v[StatReports] = t._reports;
        v[StatReadUs] = int64_t(t._readUs);
        return;
}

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
        t._stats.setName("touch", 0);
        (void)Stats::add(t._stats); // without them, it still works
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
        Input::touchScreenAttached(true); // a tablet's (devplan/tablet-shell.md §4.1)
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
                Point  points[MaxContacts];
                size_t count = 0;
                const uint64_t start = System::uptimeUs();
                const Error    rerr = read(points, count);
                _readUs += System::uptimeUs() - start;
                ++_reads;
                if (rerr.isError()) continue; // the next edge, or check, reads again
                if (count != 0) ++_reports;
                // The contacts that went down or moved, then the pointer's gesture, then those that
                // lifted: a window taking touch knows of a gesture before its pointer events and
                // until after them (devplan/tablet.md §6).
                track(points, count, false);
                // The two oldest contacts still down are the pointer's fingers.
                const Contact *first = nullptr, *second = nullptr;
                for (const Contact &k : _contacts) {
                        if (!k.down || k.lifting) continue;
                        if (first == nullptr || k.order < first->order) {
                                second = first;
                                first = &k;
                        } else if (second == nullptr || k.order < second->order) {
                                second = &k;
                        }
                }
                Point  oldest[2];
                size_t n = 0;
                if (first != nullptr) oldest[n++] = first->at;
                if (second != nullptr) oldest[n++] = second->at;
                finger(oldest, n, nowMs());
                track(points, count, true);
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

// The valid points of its report, on the desktop (@p count 0: no finger).
Error PanelTouch::read(Point (&points)[MaxContacts], size_t &count) {
        count = 0;
        const uint8_t sreg[] = {uint8_t(RegStatus >> 8), uint8_t(RegStatus)};
        uint8_t       status = 0;
        Error         err = _device->writeRead(ByteSpan(sreg, 2), WritableByteSpan(&status, 1), BusTimeoutMs);
        if (err.isError() || (status & StatusWithPoints) == 0) return err;
        const uint8_t preg[] = {uint8_t(RegPoints >> 8), uint8_t(RegPoints)};
        uint8_t       n = 0;
        err = _device->writeRead(ByteSpan(preg, 2), WritableByteSpan(&n, 1), BusTimeoutMs);
        if (err.isError()) return err;
        if (n > MaxPoints) n = MaxPoints;
        if (n == 0) return Error::Ok;
        uint8_t       reports[MaxPoints * PointBytes];
        const uint8_t rreg[] = {uint8_t(RegReports >> 8), uint8_t(RegReports)};
        err = _device->writeRead(ByteSpan(rreg, 2), WritableByteSpan(reports, size_t(n) * PointBytes), BusTimeoutMs);
        if (err.isError()) return err;
        for (size_t i = 0; i < n && count < MaxContacts; ++i) {
                const uint8_t *p = reports + i * PointBytes;
                if ((p[0] & 0x80) == 0) continue;
                const uint32_t px = uint32_t(p[0] & 0x3f) << 8 | p[1];
                const uint32_t py = uint32_t(p[2]) << 8 | p[3];
                if (!toDesktop(px, py, points[count].x, points[count].y)) continue;
                points[count].area = p[4];
                points[count].pressure = p[5];
                ++count;
        }
        return Error::Ok;
}

// The report's points as contacts (devplan/tablet.md §6). Not @p lifts: each point matched to the
// nearest contact down (nearest pairs first, within a quarter of the screen's longer side), the
// moved told, the rest new (told down); the contacts left over marked lifting. @p lifts: those
// told up.
void PanelTouch::track(const Point (&points)[MaxContacts], size_t count, bool lifts) {
        if (lifts) {
                for (Contact &c : _contacts) {
                        if (!c.down || !c.lifting) continue;
                        c.down = c.lifting = false;
                        --_down;
                        contact(PointerEvent::Contact::Up, c);
                }
                return;
        }
        int reach = 0;
        if (auto [display, err] = Display::display(0); err.isOk()) {
                const Surface &s = display->surface();
                reach = (s.width() > s.height() ? s.width() : s.height()) / 4;
        }
        bool taken[MaxContacts] = {};   // the report's points matched
        bool matched[MaxContacts] = {}; // the contacts matched
        for (;;) {
                int      bestC = -1, bestP = -1;
                uint32_t best = uint32_t(reach) * uint32_t(reach) + 1;
                for (size_t ci = 0; ci < MaxContacts; ++ci) {
                        if (!_contacts[ci].down || matched[ci]) continue;
                        for (size_t pi = 0; pi < count; ++pi) {
                                if (taken[pi]) continue;
                                const int      dx = int(points[pi].x) - int(_contacts[ci].at.x);
                                const int      dy = int(points[pi].y) - int(_contacts[ci].at.y);
                                const uint32_t d = uint32_t(dx * dx + dy * dy);
                                if (d < best) {
                                        best = d;
                                        bestC = int(ci);
                                        bestP = int(pi);
                                }
                        }
                }
                if (bestC < 0) break;
                matched[bestC] = true;
                taken[bestP] = true;
                Contact     &c = _contacts[bestC];
                const Point &p = points[bestP];
                if (p.x != c.at.x || p.y != c.at.y || p.pressure != c.at.pressure || p.area != c.at.area) {
                        c.at = p;
                        contact(PointerEvent::Contact::Move, c);
                }
        }
        for (size_t ci = 0; ci < MaxContacts; ++ci)
                if (_contacts[ci].down && !matched[ci]) _contacts[ci].lifting = true;
        for (size_t pi = 0; pi < count; ++pi) {
                if (taken[pi]) continue;
                Contact *slot = nullptr;
                for (Contact &c : _contacts)
                        if (!c.down) {
                                slot = &c;
                                break;
                        }
                if (slot == nullptr) break; // as many as the report holds
                // A number no contact down has.
                bool used = true;
                while (used) {
                        used = false;
                        for (const Contact &c : _contacts) used = used || (c.down && c.id == _nextId);
                        if (used) ++_nextId;
                }
                slot->id = _nextId++;
                slot->at = points[pi];
                slot->order = ++_order;
                slot->down = true;
                slot->lifting = false;
                ++_down;
                contact(PointerEvent::Contact::Down, *slot);
        }
        return;
}

// Contact @p c's news, with the contacts down after it as its receiver counts them (each from its
// down to its up).
void PanelTouch::contact(PointerEvent::Contact action, const Contact &c) {
        PointerEvent e;
        e.absolute = true;
        e.touch = true;
        e.x = c.at.x;
        e.y = c.at.y;
        e.contact = action;
        e.contactId = c.id;
        e.contacts = _down;
        e.pressure = c.at.pressure;
        e.area = c.at.area;
        Input::pointer(e);
        return;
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

// The fingers as the pointer (devplan/tablet.md §2): a tap clicks; a drag is a finger's drag
// (what is under it may scroll); held still, it is the right button if it lifts, a selection
// (the left button's drag) if it moves; two fingers tapped are the right button, moved they
// scroll what is under them.
void PanelTouch::finger(const Point (&points)[2], size_t count, uint32_t now) {
        const int slop = UiScale::px(SlopLogical);
        auto      far = [&](int x0, int y0, int x1, int y1) {
                const int dx = x1 - x0, dy = y1 - y0;
                return dx * dx + dy * dy > slop * slop;
        };
        if (count == 0) {
                switch (_gesture) {
                        case Gesture::Down: // a tap: a click where it went down
                                send(_downX, _downY, PointerEvent::Left);
                                send(_downX, _downY, 0);
                                break;
                        case Gesture::Held: // held and lifted: the right button there
                                send(_downX, _downY, PointerEvent::Right);
                                send(_downX, _downY, 0);
                                break;
                        case Gesture::Dragging:
                        case Gesture::Selecting: send(_lastX, _lastY, 0); break;
                        case Gesture::Two: // two tapped: the right button between them
                                if (now - _downMs < LongPressMs) {
                                        send(_lastX, _lastY, PointerEvent::Right);
                                        send(_lastX, _lastY, 0);
                                }
                                break;
                        default: break;
                }
                _gesture = Gesture::None;
                return;
        }
        if (count >= 2) {
                const uint16_t mx = uint16_t((points[0].x + points[1].x) / 2);
                const uint16_t my = uint16_t((points[0].y + points[1].y) / 2);
                switch (_gesture) {
                        case Gesture::None:
                        case Gesture::Down:
                        case Gesture::Held: // a second finger: a two-finger gesture, nothing sent yet
                                _gesture = Gesture::Two;
                                _downX = _lastX = mx;
                                _downY = _lastY = my;
                                _downMs = now;
                                return;
                        case Gesture::Two:
                                if (!far(_downX, _downY, mx, my)) return;
                                _gesture = Gesture::TwoScrolling;
                                [[fallthrough]];
                        case Gesture::TwoScrolling:
                                send(mx, my, 0, false, int(mx) - int(_lastX), int(my) - int(_lastY));
                                _lastX = mx;
                                _lastY = my;
                                return;
                        default: break; // a drag or a selection goes on with the first finger
                }
        }
        const uint16_t x = points[0].x, y = points[0].y;
        switch (_gesture) {
                case Gesture::None:
                        _gesture = Gesture::Down;
                        _downX = _lastX = x;
                        _downY = _lastY = y;
                        _downMs = now;
                        send(x, y, 0); // the pointer there: what it is over shows it
                        return;
                case Gesture::Down:
                        if (far(_downX, _downY, x, y)) {
                                send(_downX, _downY, PointerEvent::Left,
                                     true); // a finger's drag, from where it went down
                                _gesture = Gesture::Dragging;
                                break;
                        }
                        if (now - _downMs >= LongPressMs) _gesture = Gesture::Held;
                        return;
                case Gesture::Held:
                        if (!far(_downX, _downY, x, y)) return;
                        send(_downX, _downY, PointerEvent::Left); // a selection, from where it was held
                        _gesture = Gesture::Selecting;
                        break;
                case Gesture::Dragging:
                case Gesture::Selecting: break;
                default:
                        // One of two lifted: the gesture is over until both are.
                        _gesture = Gesture::TwoDone;
                        return;
        }
        _lastX = x;
        _lastY = y;
        send(x, y, PointerEvent::Left);
        return;
}

void PanelTouch::send(uint16_t x, uint16_t y, uint8_t buttons, bool touchDrag, int scrollX, int scrollY) {
        PointerEvent e;
        e.absolute = true;
        e.touch = true;
        e.touchDrag = touchDrag;
        e.scrollX = static_cast<int16_t>(scrollX);
        e.scrollY = static_cast<int16_t>(scrollY);
        e.x = x;
        e.y = y;
        e.buttons = buttons;
        Input::pointer(e);
        return;
}

BMDS_NAMESPACE_END
