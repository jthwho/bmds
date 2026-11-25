/**
 * @file      display.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#include <cmath>
#include <utility>
#include <cstdlib>
#include <sdkconfig.h>
#include <bmds/board.h>
#include <bmds/display.h>
#include <bmds/i2cbus.h>
#include <bmds/imu.h>
#include <bmds/log.h>
#include <bmds/semaphore.h>
#include <bmds/task.h>
#include <bmds/staticobject.h>
#include <bmds/sysconf.h>
#include <bmds/system.h>
#include <bmds/uiscale.h>

BMDS_NAMESPACE_BEGIN

namespace {

        constinit StaticObject<Display> displays[Display::MaxDisplays];

        // The links the board's display can have (BoardDisplay::link): made with it.
        constinit StaticObject<Lt8912b>  lt8912b;
        constinit StaticObject<DsiPanel> dsiPanel;

        // The output's policy (devplan/vnc.md §5a, R3), followed live.
        BMDS_SYSCONF(displayOutput, "display/output", Config::Type::Enum, "on",
                     "The display's output: on, off with the desktop still running (a monitor sleeps, the "
                     "scan reads no PSRAM), or remote (off while a program watches the screen: a VNC viewer)",
                     0, 0, "on|off|remote", nullptr)
        BMDS_SYSCONF(displayOutputWake, "display/output-wake", Config::Type::Bool, "true",
                     "A key, button or pointer move on a local keyboard or mouse turns the output back on", 0, 0,
                     nullptr, nullptr)

        BMDS_SYSCONF(displayRotation, "display/rotation", Config::Type::Enum, "auto",
                     "A panel's picture turned clockwise (0, 90, 180, 270), auto: the board's (the Tab5: 270, "
                     "landscape), or held: as the board is held (its motion sensor; devplan/tablet.md). Applied "
                     "at once. No effect on HDMI",
                     0, 0, "auto|0|90|180|270|held", nullptr)

        constinit StaticObject<SysConf::Watcher> outputWatcher;

        BMDS_SYSCONF(displayScale, "display/scale", Config::Type::Enum, "auto",
                     "The UI scale in percent (everything the system draws: fonts, windows, menus, icons), "
                     "or auto: from the display's density (devplan/uiscale.md)",
                     0, 0, "auto|100|125|150|175|200|225|250|275|300", nullptr)

        BMDS_SYSCONF(displayTouchMode, "display/touch-mode", Config::Type::Enum, "auto",
                     "Sizes made for fingers (title bars, menus, buttons, scroll bars): auto (on at a touch, "
                     "off when a mouse moves; on at start where there is a touch screen), on, off "
                     "(devplan/tablet.md)",
                     0, 0, "auto|on|off", nullptr)

        constinit StaticObject<SysConf::Watcher> scaleWatcher;
        constinit StaticObject<SysConf::Watcher> touchWatcher;
        constinit StaticObject<SysConf::Watcher> rotationWatcher;

        // Auto-rotate (display/rotation held; devplan/tablet.md §2, phase 3): a task, made the first
        // time it's asked for, reads the accelerometer four times a second while the picture shows,
        // and asks for the turn once the same edge has been up for three readings. Otherwise it
        // waits, the sensor let go.
        constexpr uint32_t                RotateReadMs = 250;
        constexpr int                     RotateSteady = 3;
        constinit StaticObject<Task>      rotateTask;
        constinit StaticObject<Semaphore> rotateWake;
        constinit std::atomic<bool>       rotateOn{false};
        constinit bool                    rotateMade = false;

        bool rotationHeld() {
                String value;
                return SysConf::get(bmdsConf_displayRotation.key, value).isOk() && value.view() == "held";
        }

        void rotateRun(void *arg) {
                Display             &d = *static_cast<Display *>(arg);
                bool                 acquired = false;
                ImuMath::Orientation o = ImuMath::Orientation::Unknown, seen = ImuMath::Orientation::Unknown;
                int                  same = 0;
                for (;;) {
                        const bool on = rotateOn.load(std::memory_order_acquire);
                        if (!on || !d.isRunning() || !d.isOutputOn() || d.isIdleOff()) {
                                if (acquired) Imu::release(false);
                                acquired = false;
                                o = seen = ImuMath::Orientation::Unknown;
                                same = 0;
                                // Off: until asked again; the picture dark: a look each second.
                                (void)rotateWake->acquire(on ? 1000 : WaitForever);
                                continue;
                        }
                        if (!acquired) {
                                if (Error err = Imu::acquire(false); err.isError()) {
                                        bmdsWarn("display: no motion sensor to turn the picture by: %s", err.desc());
                                        rotateOn.store(false, std::memory_order_release);
                                        continue;
                                }
                                acquired = true;
                        }
                        if (auto [s, err] = Imu::read(); err.isOk()) {
                                o = ImuMath::orientation(s.accel, o);
                                same = o == seen ? same + 1 : 1;
                                seen = o;
                                if (same == RotateSteady && uint8_t(o) <= uint8_t(ImuMath::Orientation::Left))
                                        d.requestTurn(Surface::Turn(uint8_t(o)));
                        }
                        (void)rotateWake->acquire(RotateReadMs);
                }
        }

        void rotationChanged(void *arg) {
                auto      *d = static_cast<Display *>(arg);
                const bool held = rotationHeld() && Imu::exists();
                if (held && !rotateMade) {
                        rotateWake.create(4u, 0u);
                        rotateTask.create();
                        Task::Config tc;
                        tc.name = "rotate";
                        tc.stackBytes = 3072;
                        tc.priority = 2;
                        if (Error err = rotateTask->start(tc, rotateRun, d); err.isError()) {
                                bmdsWarn("display: no task to turn the picture by the motion sensor: %s", err.desc());
                                return;
                        }
                        rotateMade = true;
                }
                rotateOn.store(held, std::memory_order_release);
                if (rotateMade) rotateWake->release();
                if (!held) d->requestTurn(Display::rotation());
                return;
        }
        constinit bool                           touchStarted = false; // auto's start applied

        void scaleChanged(void *arg) {
                static_cast<Display *>(arg)->applyScale();
                return;
        }

        // @p t with its sides swapped: a quarter turn's view of it.
        VideoTiming swapped(const VideoTiming &t) {
                VideoTiming v = t;
                v.hActive = t.vActive;
                v.hFront = t.vFront;
                v.hSync = t.vSync;
                v.hBack = t.vBack;
                v.vActive = t.hActive;
                v.vFront = t.hFront;
                v.vSync = t.hSync;
                v.vBack = t.hBack;
                v.hSyncHigh = t.vSyncHigh;
                v.vSyncHigh = t.hSyncHigh;
                return v;
        }

        enum class OutputPolicy : uint8_t {
                On,
                Off,
                Remote
        };

        // display/output (on if it can't be read).
        OutputPolicy outputPolicy() {
                String value;
                if (SysConf::get(bmdsConf_displayOutput.key, value).isError()) return OutputPolicy::On;
                if (value.view() == "off") return OutputPolicy::Off;
                if (value.view() == "remote") return OutputPolicy::Remote;
                return OutputPolicy::On;
        }

        // Whether the output is on by display/output, with @p viewers watching the screen or not.
        bool outputByPolicy(bool viewers) {
                const OutputPolicy p = outputPolicy();
                return p == OutputPolicy::On || (p == OutputPolicy::Remote && !viewers);
        }

        // display/output changed: the display follows (without waiting: a watcher mustn't block).
        void outputChanged(void *arg) {
                auto *d = static_cast<Display *>(arg);
                (void)d->requestOutput(outputByPolicy(d->hasViewers()));
                return;
        }

        // The monitor's EDID on the DDC bus (the link's I2C).
        constexpr uint8_t      EdidAddress = 0x50;
        constexpr uint32_t     DdcHz = 100'000; // DDC's standard clock
        constexpr unsigned int DdcTimeoutMs = 100;
        constexpr unsigned int StartTimeoutMs = 1000; // start()'s change to dark: a few frames

        // The pixel clocks the DPI clock divides from (its PLLs), kHz.
        constexpr uint32_t Plls[] = {240'000, 160'000};

        // The display's counters (devplan/sysmon.md §6): names, units and labels are an interface
        // once shipped.
        using Stat::Health;
        using Stat::Kind;
        using Stat::Rule;
        using Stat::Unit;

        enum StatIndex : size_t {
                StatRunning,
                StatWidth,
                StatHeight,
                StatPixelHz,
                StatFrames,
                StatBlocks,
                StatBlocksPerFrame,
                StatSwaps,
                StatStalls,
                StatUnderruns,
                StatResyncs,
                StatRebuilds,
                StatFailures,
                StatIsrUs,
                StatIsrCyclesMax,
                StatDmaItem,
                StatBridgeFifo,
                StatPresents,
                StatShown,
                StatForwards,
                StatForwardPixels,
                StatForwardUs,
                StatForwardUsMax,
                StatWaitUs,
                StatWaitUsMax,
                StatSwitches,
                StatDamageTiles,
                StatDamageTilesMax,
                StatDamageRuns,
                StatTurnJobs,
                StatTurnPixels,
                StatTurnUs,
                StatTurnUsMax,
                StatCount
        };

        constexpr Stat::Desc DisplayStats[] = {
                {"running", Unit::Count, Kind::State, 0, {}, "no|yes", "Whether the display is scanning out"},
                {"width", Unit::Count, Kind::Info, 0, {}, "", "The picture's width in pixels"},
                {"height", Unit::Count, Kind::Info, 0, {}, "", "The picture's height in pixels"},
                {"pixel_hz", Unit::Hz, Kind::Info, 0, {}, "", "The pixel clock as set"},
                {"scanout.frames",
                 Unit::Count,
                 Kind::Total,
                 Stat::KeepHistory,
                 {},
                 "",
                 "Frames begun (a rate: the refresh rate)"},
                {"scanout.blocks", Unit::Count, Kind::Total, 0, {}, "", "Blocks the DMA sent"},
                {"scanout.blocks_per_frame", Unit::Count, Kind::Info, 0, {}, "", "A frame's blocks"},
                {"scanout.swaps", Unit::Count, Kind::Total, 0, {}, "", "Double-buffer swaps made"},
                {"scanout.stalls",
                 Unit::Count,
                 Kind::Total,
                 0,
                 {Rule::Zero, Health::Critical},
                 "",
                 "The DMA met an invalid descriptor"},
                {"scanout.underruns",
                 Unit::Count,
                 Kind::Total,
                 0,
                 {Rule::Zero, Health::Critical},
                 "",
                 "The DSI bridge ran dry (the picture broke up)"},
                {"scanout.resyncs",
                 Unit::Count,
                 Kind::Total,
                 0,
                 {Rule::Zero, Health::Warning},
                 "",
                 "Restarts of the stream"},
                {"scanout.rebuilds",
                 Unit::Count,
                 Kind::Total,
                 0,
                 {Rule::Zero, Health::Warning},
                 "",
                 "Rebuilds of the whole DSI path (a stuck stream's)"},
                {"scanout.failures",
                 Unit::Count,
                 Kind::Total,
                 0,
                 {Rule::Zero, Health::Critical},
                 "",
                 "Restarts that failed"},
                {"scanout.isr_us",
                 Unit::Micros,
                 Kind::Total,
                 Stat::KeepHistory,
                 {},
                 "",
                 "Time in the block interrupt (charged to whichever task it interrupted)"},
                {"scanout.isr_cycles_max", Unit::Cycles, Kind::Peak, 0, {}, "", "The slowest block interrupt"},
                {"scanout.dma_item", Unit::Count, Kind::Level, 0, {}, "", "The block the DMA is on"},
                {"scanout.bridge_fifo", Unit::Count, Kind::Level, 0, {}, "", "The DSI bridge's FIFO depth"},
                {"surface.presents", Unit::Count, Kind::Total, Stat::KeepHistory, {}, "", "Presents asked for"},
                {"surface.shown", Unit::Count, Kind::Total, 0, {}, "", "Presents shown"},
                {"surface.forwards",
                 Unit::Count,
                 Kind::Total,
                 0,
                 {},
                 "",
                 "Rectangles copied into the other buffer after swaps"},
                {"surface.forward_pixels", Unit::Count, Kind::Total, 0, {}, "", "Their pixels"},
                {"surface.forward_us", Unit::Micros, Kind::Total, 0, {}, "", "Time copying them"},
                {"surface.forward_us_max",
                 Unit::Micros,
                 Kind::Peak,
                 Stat::Adjusted,
                 {Rule::Above, Health::Warning},
                 "",
                 "The longest copy (judged against two frames and four)"},
                {"surface.wait_us", Unit::Micros, Kind::Total, 0, {}, "", "Drawing waiting for a pending swap"},
                {"surface.wait_us_max",
                 Unit::Micros,
                 Kind::Peak,
                 Stat::Adjusted,
                 {Rule::Above, Health::Warning},
                 "",
                 "The longest wait (judged against two frames and four)"},
                {"scanout.switches",
                 Unit::Count,
                 Kind::Total,
                 0,
                 {},
                 "",
                 "Pictures switched to (a full screen, back to the desktop): the link rebuilt for each"},
                {"surface.damage_tiles",
                 Unit::Count,
                 Kind::Total,
                 0,
                 {},
                 "",
                 "Tiles (32x16) presents changed, the pointer's included"},
                {"surface.damage_tiles_max", Unit::Count, Kind::Peak, 0, {}, "", "The most tiles one present changed"},
                {"surface.damage_runs",
                 Unit::Count,
                 Kind::Total,
                 0,
                 {},
                 "",
                 "Runs of changed tiles along their rows (the pieces a copy of the changes takes)"},
                {"surface.turn_jobs",
                 Unit::Count,
                 Kind::Total,
                 0,
                 {},
                 "",
                 "PPA jobs turning presents' changes onto a turned panel (display/rotation)"},
                {"surface.turn_pixels", Unit::Count, Kind::Total, 0, {}, "", "Their pixels"},
                {"surface.turn_us", Unit::Micros, Kind::Total, 0, {}, "", "Time turning them, the presenter waiting"},
                {"surface.turn_us_max",
                 Unit::Micros,
                 Kind::Peak,
                 Stat::Adjusted,
                 {Rule::Above, Health::Warning},
                 "",
                 "The longest present's turning (judged against two frames and four)"},
        };
        static_assert(sizeof(DisplayStats) / sizeof(DisplayStats[0]) == StatCount);

} // namespace

Result<Display *> Display::display(size_t number) {
        const BoardDisplay &d = board().display;
        if (number >= MaxDisplays || d.link == BoardDisplayLink::None) return makeError<Display *>(Error::NotSupported);
        StaticObject<Display> &slot = displays[number];
        if (!slot.isCreated()) {
                I2cBus *bus = I2cBus::bus(d.i2c);
                if (bus == nullptr) return makeError<Display *>(Error::NotExist);
                DisplayLink *link = nullptr;
                switch (d.link) {
                        case BoardDisplayLink::None: return makeError<Display *>(Error::NotSupported);
                        case BoardDisplayLink::Lt8912b:
                                lt8912b.create(*bus, d.i2cAddr);
                                link = &*lt8912b;
                                break;
                        case BoardDisplayLink::Panel:
                                dsiPanel.create(*bus);
                                link = &*dsiPanel;
                                break;
                }
                slot.create(*link, static_cast<uint8_t>(number));
                if (number == 0) {
                        outputWatcher.create();
                        const Error werr = outputWatcher->start(bmdsConf_displayOutput.key, outputChanged, &*slot);
                        if (werr.isError()) bmdsWarn("display/output isn't followed: %s", werr.desc());
                        scaleWatcher.create();
                        const Error serr = scaleWatcher->start(bmdsConf_displayScale.key, scaleChanged, &*slot);
                        if (serr.isError()) bmdsWarn("display/scale isn't followed: %s", serr.desc());
                        touchWatcher.create();
                        const Error terr = touchWatcher->start(bmdsConf_displayTouchMode.key, scaleChanged, &*slot);
                        if (terr.isError()) bmdsWarn("display/touch-mode isn't followed: %s", terr.desc());
                        rotationWatcher.create();
                        const Error rerr =
                                rotationWatcher->start(bmdsConf_displayRotation.key, rotationChanged, &*slot);
                        if (rerr.isError()) bmdsWarn("display/rotation isn't followed: %s", rerr.desc());
                }
                slot->_stats.setName("display", int(number));
                const Error err = Stats::add(slot->_stats);
                if (err.isError()) bmdsWarn("display%u's counters aren't shown: %s", unsigned(number), err.desc());
        }
        if (!slot->_attached) { // tried again until the link's chip answers
                const Error err = slot->_link.attach();
                if (err.isError()) return makeError<Display *>(err);
                slot->_attached = true;
        }
        return makeResult(&*slot);
}

Display::Display(DisplayLink &link, uint8_t number)
    : _link(link), _scanout(0), _number(number), _stats(DisplayStats, StatCount, readStats, this, adjustStats) {}

Lt8912b *Display::bridge() {
        // The board says what the link is (no RTTI): the LT8912B is the only bridge.
        if (_link.kind() != DisplayLink::Kind::HdmiBridge || board().display.link != BoardDisplayLink::Lt8912b)
                return nullptr;
        return static_cast<Lt8912b *>(&_link);
}

DsiPanel *Display::panel() {
        if (_link.kind() != DisplayLink::Kind::Panel || board().display.link != BoardDisplayLink::Panel) return nullptr;
        return static_cast<DsiPanel *>(&_link);
}

void Display::readStats(void *arg, Span<int64_t> v) {
        Display             &d = *static_cast<Display *>(arg);
        const Scanout::Stats o = d._scanout.stats();
        const Surface::Stats f = d._surface.stats();
        v[StatRunning] = d.isRunning() ? 1 : 0;
        v[StatWidth] = d._surface.width();
        v[StatHeight] = d._surface.height();
        v[StatPixelHz] = o.pixelHz;
        v[StatFrames] = o.frames;
        v[StatBlocks] = o.blocks;
        v[StatBlocksPerFrame] = o.blocksPerFrame;
        v[StatSwaps] = o.swaps;
        v[StatStalls] = o.stalls;
        v[StatUnderruns] = o.underruns;
        v[StatResyncs] = o.resyncs;
        v[StatRebuilds] = o.rebuilds;
        v[StatSwitches] = o.switches;
        v[StatFailures] = o.failures;
        // The interrupt's 32-bit cycle count widened here (it wraps in 12 s of interrupts alone).
        if (o.isrCycles < d._isrCyclesSeen) d._isrCyclesSeen = 0; // a restart cleared it
        d._isrCyclesTotal += o.isrCycles - d._isrCyclesSeen;
        d._isrCyclesSeen = o.isrCycles;
        v[StatIsrUs] = int64_t(d._isrCyclesTotal / CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ); // no frequency scaling
        v[StatIsrCyclesMax] = o.isrCyclesMax;
        v[StatDmaItem] = o.dmaItem;
        v[StatBridgeFifo] = o.bridgeFifo;
        v[StatPresents] = f.presents;
        v[StatShown] = d._surface.shownPresents();
        v[StatForwards] = f.forwards;
        v[StatForwardPixels] = int64_t(f.forwardPixels);
        v[StatForwardUs] = int64_t(f.forwardUs);
        v[StatForwardUsMax] = f.forwardUsMax;
        v[StatWaitUs] = int64_t(f.waitUs);
        v[StatWaitUsMax] = f.waitUsMax;
        v[StatDamageTiles] = int64_t(f.damageTiles);
        v[StatDamageTilesMax] = f.damageTilesMax;
        v[StatDamageRuns] = int64_t(f.damageRuns);
        v[StatTurnJobs] = f.turnJobs;
        v[StatTurnPixels] = int64_t(f.turnPixels);
        v[StatTurnUs] = int64_t(f.turnUs);
        v[StatTurnUsMax] = f.turnUsMax;
        return;
}

void Display::adjustStats(void *arg, size_t index, Stat::Limits &limits) {
        if (index != StatForwardUsMax && index != StatWaitUsMax && index != StatTurnUsMax) return;
        const VideoTiming &t = static_cast<Display *>(arg)->_timing;
        const uint64_t     pixels = uint64_t(t.hTotal()) * t.vTotal();
        const int64_t      frameUs = t.pixelKhz == 0 ? 0 : int64_t(pixels * 1000 / t.pixelKhz);
        // A whole screen copied or waited for takes about a frame and a half: two frames warn.
        limits.warn = frameUs == 0 ? Stat::NoLevel : 2 * frameUs;
        limits.crit = frameUs == 0 ? Stat::NoLevel : 4 * frameUs;
        return;
}

Result<VideoTiming> Display::fitMode(const VideoTiming &mode) {
        return fitMode(mode, 0, 0);
}

Result<VideoTiming> Display::fitMode(const VideoTiming &mode, uint8_t lanes, uint32_t minKhz) {
        // The link carries 24 bits a pixel, 1.5 Gbps a lane at most.
        const uint32_t maxKhz = (lanes != 0 ? lanes : board().display.dsiLanes) * 1'500'000u / 24u;
        auto [fitted, err] = VideoModes::fitToClock(mode, Plls, sizeof(Plls) / sizeof(Plls[0]), minKhz, maxKhz);
        if (err.isError()) return makeError<VideoTiming>(Error::NotSupported);
        return makeResult(fitted);
}

Error Display::start(const VideoTiming &mode, Surface::Buffering buffering, uint32_t laneMbps) {
        stop();
        const VideoTiming *fixed = _link.fixedTiming(); // a panel's: whatever was asked
        auto [timing, ferr] = fitMode(fixed != nullptr ? *fixed : mode);
        if (ferr.isError()) return ferr;
        const BoardDisplay &d = board().display;
        Scanout::Config     c;
        c.timing = timing;
        c.lanes = d.dsiLanes;
        c.phyLdo = d.phyLdo;
        c.phyLdoMv = d.phyLdoMv;
        c.onRestart = onLinkRestart;
        c.onRestartArg = this;
        c.onDark = onDark;
        c.onLinkUp = onLinkUp;
        c.laneMbps = laneMbps;
        _timing = timing;
        // A panel turned (display/rotation): surface 0 is the picture as seen, scanned turned.
        const Surface::Turn turn = fixed != nullptr ? rotation() : Surface::Turn::None;
        const bool          quarter = turn == Surface::Turn::Cw90 || turn == Surface::Turn::Ccw90;
        _view = quarter ? swapped(timing) : timing;
        // Its size on the glass: a panel's model says (as the scan stands, swapped as the view is),
        // a monitor's EDID (its centimetres), else unknown.
        _widthMm = _heightMm = 0;
        if (DsiPanel *p = panel(); p != nullptr && p->model() != nullptr) {
                _widthMm = quarter ? p->model()->heightMm : p->model()->widthMm;
                _heightMm = quarter ? p->model()->widthMm : p->model()->heightMm;
        } else if (auto [edid, eerr] = monitor(); eerr.isOk()) {
                _widthMm = uint16_t(edid.widthCm * 10);
                _heightMm = uint16_t(edid.heightCm * 10);
        }
        if (_number == 0) _outputOn = outputByPolicy(_viewers.load(std::memory_order_acquire));
        _wantedTurn.store(turn, std::memory_order_release);
        // A panel's turnable (devplan/tablet.md, phase 3): turned later in place (setTurn()).
        Error err = _surface.start(_view.hActive, _view.vActive, buffering, Memory::Lifetime::System, turn, 0,
                                   fixed != nullptr);
        if (err.isOk()) err = _link.prepare(timing, d.dsiLanes);
        if (err.isOk()) err = _scanout.start(c, _surface);
        if (err.isOk()) err = _link.started();
        if (err.isOk() && !_outputOn) err = setOutput(false, StartTimeoutMs); // as it was before
        if (err.isError()) stop();
        if (err.isOk()) applyScale();
        if (err.isOk() && _number == 0 && fixed != nullptr) rotationChanged(this); // held: the sensor's
        return err;
}

void Display::setTurnHandler(TurnHandler handler, void *arg) {
        _turnHandlerArg = arg;
        _turnHandler.store(handler, std::memory_order_release);
        return;
}

void Display::requestTurn(Surface::Turn turn) {
        if (!_surface.isTurned()) return; // a monitor's: never turned
        if (_wantedTurn.exchange(turn, std::memory_order_acq_rel) == turn) return;
        const TurnHandler handler = _turnHandler.load(std::memory_order_acquire);
        if (handler != nullptr) handler(_turnHandlerArg);
        return;
}

Error Display::setTurn(Surface::Turn turn) {
        const Surface::Turn was = _surface.turn();
        const Error         err = _surface.setTurn(turn);
        if (err.isError()) return err;
        const bool quarter = turn == Surface::Turn::Cw90 || turn == Surface::Turn::Ccw90;
        const bool wasQuarter = was == Surface::Turn::Cw90 || was == Surface::Turn::Ccw90;
        _view = quarter ? swapped(_timing) : _timing;
        if (quarter != wasQuarter) std::swap(_widthMm, _heightMm);
        bmdsInfo("display%u: turned %u degrees (%ux%u)", unsigned(_number), unsigned(turn) * 90,
                 unsigned(_view.hActive), unsigned(_view.vActive));
        return Error::Ok;
}

Surface::Turn Display::landscapeTurn() {
        const Surface::Turn t = rotation();
        if (t == Surface::Turn::Cw90 || t == Surface::Turn::Ccw90) return t;
        const int degrees = board().display.rotation;
        return degrees == 90 ? Surface::Turn::Cw90 : Surface::Turn::Ccw90;
}

uint16_t Display::ppi() const {
        if (_widthMm == 0 || _heightMm == 0 || _view.hActive == 0) return 0;
        // Along the diagonal: the same either way the picture is turned.
        const double pixels = std::sqrt(double(_view.hActive) * _view.hActive + double(_view.vActive) * _view.vActive);
        const double inches = std::sqrt(double(_widthMm) * _widthMm + double(_heightMm) * _heightMm) / 25.4;
        return uint16_t(pixels / inches + 0.5);
}

void Display::applyScale() {
        // Touch mode (devplan/tablet.md §2) first: one layout for both when they change together.
        String mode;
        (void)SysConf::get(bmdsConf_displayTouchMode.key, mode);
        if (mode.view() == "on") {
                UiScale::setTouchMode(UiScale::TouchMode::On);
        } else if (mode.view() == "off") {
                UiScale::setTouchMode(UiScale::TouchMode::Off);
        } else {
                UiScale::setTouchMode(UiScale::TouchMode::Auto);
                // At the start: on where the board has a touch screen (fingers before a mouse).
                if (!touchStarted) UiScale::setTouch(board().touch.chip != BoardTouchChip::None);
        }
        touchStarted = true;
        String value;
        if (SysConf::get(bmdsConf_displayScale.key, value).isError() || value.view() == "auto") {
                UiScale::set(UiScale::automatic(ppi(), isHandheld()));
        } else {
                UiScale::set(uint16_t(std::atoi(value.cStr())));
        }
        return;
}

Surface::Turn Display::rotation() {
        String value;
        int    degrees = board().display.rotation;
        if (SysConf::get(bmdsConf_displayRotation.key, value).isOk() && value.view() != "auto")
                degrees = std::atoi(value.cStr());
        switch (degrees) {
                case 90: return Surface::Turn::Cw90;
                case 180: return Surface::Turn::Half;
                case 270: return Surface::Turn::Ccw90;
                default: return Surface::Turn::None;
        }
}

// Turned on by anything but idle's wake(): idle starts again (its timer armed).
void Display::idleEnded() {
        if (!_idleOff.exchange(false, std::memory_order_acq_rel)) return;
        const Woken fn = _woken.load(std::memory_order_acquire);
        if (fn != nullptr) fn(_wokenArg);
        return;
}

Error Display::setOutput(bool on, unsigned int timeoutMs) {
        if (on) idleEnded();
        _outputOn = on;
        if (!_scanout.isRunning()) return Error::Ok; // applied by start()
        return _scanout.setDark(!on, timeoutMs);
}

Error Display::requestOutput(bool on) {
        if (on) idleEnded();
        _outputOn = on;
        if (!_scanout.isRunning()) return Error::Ok;
        return _scanout.requestDark(!on);
}

void Display::setViewers(bool any) {
        if (_viewers.exchange(any, std::memory_order_acq_rel) == any) return;
        // Only display/output = remote follows them; the first viewer turns it off even after a
        // wake, the last one leaving turns it on.
        if (outputPolicy() == OutputPolicy::Remote) (void)requestOutput(!any);
        return;
}

bool Display::wake() {
        const uint32_t now = uint32_t(System::uptimeUs() / 1000);
        _lastInputMs.store(now != 0 ? now : 1, std::memory_order_release);
        const bool idleOffWas = _idleOff.exchange(false, std::memory_order_acq_rel);
        const bool fromIdle = _dimmed.load(std::memory_order_acquire) || idleOffWas;
        if (_dimmed.load(std::memory_order_acquire)) setDimmed(false);
        bool woke = false;
        if (!_outputOn && _scanout.isRunning()) {
                // Idle's off always wakes; display/output = off only as display/output-wake says.
                bool allowed = idleOffWas;
                if (!allowed) {
                        const Result<bool> setting = SysConf::getBool(StringView(bmdsConf_displayOutputWake.key));
                        allowed = !setting.isOk() || setting.value();
                }
                if (allowed) {
                        (void)requestOutput(true);
                        woke = true;
                }
        }
        if (fromIdle) {
                const Woken fn = _woken.load(std::memory_order_acquire);
                if (fn != nullptr) fn(_wokenArg);
        }
        return woke;
}

void Display::setDimmed(bool dimmed) {
        if (_dimmed.exchange(dimmed, std::memory_order_acq_rel) == dimmed) return;
        (void)_link.setDimmed(dimmed);
        return;
}

bool Display::idleOff() {
        if (!_outputOn || !_scanout.isRunning() || outputPolicy() != OutputPolicy::On) return false;
        _idleOff.store(true, std::memory_order_release);
        (void)requestOutput(false);
        return true;
}

// The scan dark or lit (the scanout's task): the link's output follows, off while dark so a
// monitor sleeps.
void Display::onDark(void *arg, bool dark) {
        (void)static_cast<Display *>(arg)->_link.setOutput(!dark);
        return;
}

Error Display::show(Surface &surface, const VideoTiming &mode, uint8_t lanes, uint32_t minKhz, unsigned int timeoutMs) {
        const uint8_t      n = lanes != 0 ? lanes : board().display.dsiLanes;
        const VideoTiming *fixed = _link.fixedTiming();
        if (fixed != nullptr && (mode.hActive != fixed->hActive || mode.vActive != fixed->vActive))
                return Error::NotSupported; // a panel's own size only (devplan/tab5.md step 6)
        auto [timing, err] = fitMode(fixed != nullptr ? *fixed : mode, n, minKhz);
        if (err.isError()) return err;
        return _scanout.show(surface, timing, n, timeoutMs);
}

Error Display::showDesktop(unsigned int timeoutMs) {
        return _scanout.show(_surface, _timing, board().display.dsiLanes, timeoutMs);
}

Error Display::readEdidBlock(I2cBus &bus, uint8_t n, uint8_t (&block)[Edid::BlockBytes]) {
        auto [ddc, err] = bus.device(EdidAddress, DdcHz, DdcTimeoutMs);
        if (err.isError()) return err;
        const uint8_t offset = static_cast<uint8_t>(n * Edid::BlockBytes);
        return ddc->writeRead(ByteSpan(&offset, 1), WritableByteSpan(block, sizeof(block)), DdcTimeoutMs);
}

Result<Edid> Display::monitor() {
        I2cBus *ddc = board().display.hasDdc ? _link.ddcBus() : nullptr;
        if (ddc == nullptr) return makeError<Edid>(Error::NotSupported);
        uint8_t     block[Edid::BlockBytes];
        const Error err = readEdidBlock(*ddc, 0, block);
        if (err.isError()) return makeError<Edid>(err);
        auto [edid, perr] = Edid::parse(ByteSpan(block, sizeof(block)));
        if (perr.isError()) return makeError<Edid>(perr);
        if (edid.extensions > 0 && readEdidBlock(*ddc, 1, block).isOk())
                (void)edid.parseExtension(ByteSpan(block, sizeof(block)));
        return makeResult(edid);
}

void Display::stop() {
        const bool running = _scanout.isRunning();
        _scanout.stop();
        if (running) _link.stopped();
        _surface.stop();
        return;
}

Error Display::claim(const char *owner) {
        if (_owner != nullptr && _owner != owner) return Error::Busy;
        _owner = owner;
        return Error::Ok;
}

// The DSI link up, the video not yet: the link's commands (a panel's setup).
Error Display::onLinkUp(void *arg, bool rebuilt) {
        auto &self = *static_cast<Display *>(arg);
        return self._link.linkUp(self._scanout, rebuilt);
}

// A rebuilt DSI link: the link's chip set up again, as at the start (after a
// link drop a bridge's receiver alone doesn't always lock), at the timing now
// sent (a program's full-screen mode, or surface 0's).
void Display::onLinkRestart(void *arg) {
        auto &self = *static_cast<Display *>(arg);
        if (self._link.prepare(self._scanout.timing(), self._scanout.lanes()).isOk()) {
                (void)self._link.started();
                if (self._scanout.isDark()) (void)self._link.setOutput(false); // prepare() turned it on
        }
        return;
}

BMDS_NAMESPACE_END
