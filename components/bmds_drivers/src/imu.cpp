/**
 * @file      imu.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * The inertial sensor (devplan/imu.md): the Tab5's BMI270, by its registers (the datasheet's
 * names; the any-motion layout from Bosch's bmi270.c); Bosch's configuration file vendored
 * (thirdparty/bosch-bmi270).
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <bmds/board.h>
#include <bmds/command.h>
#include <bmds/i2cbus.h>
#include <bmds/clock.h>
#include <bmds/imu.h>
#include <bmds/imufile.h>
#include <bmds/semaphore.h>
#include <bmds/log.h>
#include <bmds/mutex.h>
#include <bmds/shell.h>
#include <bmds/staticobject.h>
#include <bmds/task.h>

extern "C" {
extern const uint8_t  bmi270_config_file[];
extern const unsigned bmi270_config_file_size;
}

BMDS_NAMESPACE_BEGIN

namespace {

        // The BMI270's registers.
        constexpr uint8_t ChipId = 0x00, AccData = 0x0c, SensorTime = 0x18, IntStatus0 = 0x1c, InternalStatus = 0x21,
                          Temperature = 0x22, FifoLength = 0x24, FifoData = 0x26, FifoConfig0 = 0x48,
                          FifoConfig1 = 0x49;
        constexpr uint8_t FeatPage = 0x2f, Features = 0x30, AccConf = 0x40, AccRange = 0x41, GyrConf = 0x42,
                          GyrRange = 0x43, Int1IoCtrl = 0x53, IntLatch = 0x55, Int1MapFeat = 0x56, InitCtrl = 0x59,
                          InitAddr0 = 0x5b, InitData = 0x5e, PwrConf = 0x7c, PwrCtrl = 0x7d, Cmd = 0x7e;
        constexpr uint8_t      ExpectedChipId = 0x24;
        constexpr uint8_t      AnyMotionBit = 0x40; // INT_STATUS_0 and INT1_MAP_FEAT
        constexpr unsigned int BusMs = 50;
        constexpr float        Gravity = 9.80665f;       // m/s² a g
        constexpr float        Radians = 0.01745329252f; // a degree
        constexpr uint32_t     DrainMs = 100;            // the FIFO read this often while streams run
        constexpr size_t       MaxStreams = 4;
        constexpr size_t       Chunk = 64; // the configuration's bytes a write (even, as the chip wants)

        constinit I2cDevice          *device = nullptr;
        constinit StaticObject<Mutex> lockObject;
        constinit Imu::Wake           woke = Imu::Wake::None;
        constinit uint32_t            users = 0;      // acquire()'s, both sensors
        constinit uint32_t            accelUsers = 0; // acquire(false)'s: the accelerometer, 25 Hz

        // What the chip runs now (applyLocked()), for everyone reading it.
        struct ChipState {
                        uint32_t rateHz = 0, accelRangeG = 4, gyroRangeDps = 1000;
                        bool     gyro = false, fifo = false;
        };
        constinit ChipState               now;
        constinit ImuFile                *streams[MaxStreams] = {};
        constinit StaticObject<Task>      drainTask;
        constinit StaticObject<Semaphore> drainWake;

        uint8_t odrCode(uint32_t hz) {
                return hz >= 400 ? 0x0a : hz >= 200 ? 0x09 : hz >= 100 ? 0x08 : hz >= 50 ? 0x07 : 0x06;
        }

        Error put(uint8_t reg, uint8_t value) {
                return device == nullptr ? Error::NotSupported : device->writeRegister(reg, value, BusMs);
        }

        Error get(uint8_t reg, uint8_t *out, size_t n) {
                if (device == nullptr) return Error::NotSupported;
                return device->writeRead(ByteSpan(&reg, 1), WritableByteSpan(out, n), BusMs);
        }

        Error putBytes(uint8_t reg, const uint8_t *data, size_t n) {
                if (device == nullptr) return Error::NotSupported;
                uint8_t buf[1 + Chunk];
                if (n > Chunk) return Error::Invalid;
                buf[0] = reg;
                std::memcpy(buf + 1, data, n);
                return device->write(ByteSpan(buf, 1 + n), BusMs);
        }

        // Advanced power save off: registers take writes back to back (it wants 450 µs).
        Error wakeRegisters() {
                const Error err = put(PwrConf, 0x00);
                Task::sleep(1);
                return err;
        }

        // Its configuration loaded, unless it kept it (the sensor stays powered while the board is
        // off: after a power-off it usually has).
        Error loadConfigLocked(bool fresh = false) {
                uint8_t status = 0;
                Error   err = get(InternalStatus, &status, 1);
                if (!fresh && err.isOk() && (status & 0x0f) == 0x01) return Error::Ok; // "init ok"
                if (fresh && err.isOk()) {
                        // A soft reset first (Bosch: 2 ms), as a power-up would leave it.
                        err = put(Cmd, 0xb6);
                        Task::sleep(3);
                }
                if (err.isOk()) err = wakeRegisters();
                if (err.isOk()) err = put(InitCtrl, 0x00);
                for (size_t at = 0; err.isOk() && at < bmi270_config_file_size; at += Chunk) {
                        // The address in words, its low 4 bits and the rest.
                        const uint8_t addr[2] = {static_cast<uint8_t>((at / 2) & 0x0f),
                                                 static_cast<uint8_t>((at / 2) >> 4)};
                        err = putBytes(InitAddr0, addr, 2);
                        const size_t n = bmi270_config_file_size - at < Chunk ? bmi270_config_file_size - at : Chunk;
                        if (err.isOk()) err = putBytes(InitData, bmi270_config_file + at, n);
                }
                if (err.isOk()) err = put(InitCtrl, 0x01);
                for (int i = 0; err.isOk() && i < 30; ++i) {
                        Task::sleep(5);
                        err = get(InternalStatus, &status, 1);
                        if (err.isOk() && (status & 0x0f) == 0x01) {
                                bmdsInfo("imu: its configuration loaded");
                                return Error::Ok;
                        }
                }
                bmdsWarn("imu: its configuration didn't take (status 0x%02x)", unsigned(status));
                return err.isError() ? err : Error::DeviceError;
        }

        // Off: nothing measured, the lowest current (it stays powered while the board is off).
        Error sleepLocked() {
                Error err = put(PwrCtrl, 0x00);
                if (err.isOk()) err = put(PwrConf, 0x03); // advanced power save, FIFO self-wake
                return err;
        }

} // namespace

Error Imu::init() {
        const BoardImu &imu = board().imu;
        if (imu.chip != BoardImuChip::Bmi270) return Error::Ok;
        I2cBus *bus = I2cBus::bus(imu.i2c);
        if (bus == nullptr) return Error::NotExist;
        auto [d, derr] = bus->device(imu.address, 400'000, BusMs);
        if (derr.isError()) return derr;
        auto [id, ierr] = d->readRegister(ChipId, BusMs);
        if (ierr.isError() || id != ExpectedChipId) {
                bmdsWarn("imu: no BMI270 at 0x%02x (%s)", unsigned(imu.address),
                         ierr.isError() ? ierr.desc() : "another chip");
                return Error::NotExist;
        }
        lockObject.create();
        Mutex::Locker locker(*lockObject, WaitForever);
        device = d;
        // A latched any-motion (read: cleared) is what switched the board on; its interrupt
        // unmapped and its pin off, so the wake line is let go while the board runs.
        uint8_t status = 0;
        Error   err = wakeRegisters();
        if (err.isOk()) err = get(IntStatus0, &status, 1);
        if (err.isOk() && (status & AnyMotionBit) != 0) woke = Wake::Motion;
        if (err.isOk()) err = put(Int1MapFeat, 0x00);
        if (err.isOk()) err = put(Int1IoCtrl, 0x00);
        if (err.isOk()) err = sleepLocked();
        if (err.isError()) bmdsWarn("imu: setting it up: %s", err.desc());
        if (woke == Wake::Motion)
                bmdsInfo("imu: it had felt motion (the board's wake-up, unless the button was first)");
        // Programs' streams (devplan/imu.md §3).
        if (const Error ferr = ImuFile::addFiles(); ferr.isError()) bmdsWarn("imu: no /dev/imu0: %s", ferr.desc());
        return Error::Ok;
}

bool Imu::exists() {
        return device != nullptr;
}

Imu::Wake Imu::bootWake() {
        return woke;
}

namespace {

        // The chip set for everyone reading it: acquire()'s users (100 Hz, ±4 g, ±1000 °/s, both
        // sensors) and the streams (the fastest rate, the widest ranges, the gyroscope if one
        // wants it, the FIFO); off with none.
        Error applyLocked() {
                size_t   n = 0;
                uint32_t rate = users != 0 ? 100 : (accelUsers != 0 ? 25 : 0);
                uint32_t acc = users + accelUsers != 0 ? 4 : 2, gyr = users != 0 ? 1000 : 125;
                bool     gyro = users != 0;
                for (ImuFile *f : streams) {
                        if (f == nullptr) continue;
                        const ImuFile::Config c = f->config();
                        ++n;
                        rate = c.rateHz > rate ? c.rateHz : rate;
                        acc = c.accelRangeG > acc ? c.accelRangeG : acc;
                        gyr = c.gyroRangeDps > gyr ? c.gyroRangeDps : gyr;
                        gyro = gyro || (c.flags & ImuFile::Gyro) != 0;
                }
                if (users == 0 && accelUsers == 0 && n == 0) {
                        now = ChipState{};
                        return sleepLocked();
                }
                const bool wasGyro = now.gyro && now.rateHz != 0;
                Error      err = loadConfigLocked();
                if (err.isOk()) err = wakeRegisters();
                const uint8_t accCode = acc >= 16 ? 3 : acc >= 8 ? 2 : acc >= 4 ? 1 : 0;
                const uint8_t gyrCode = gyr >= 2000 ? 0 : gyr >= 1000 ? 1 : gyr >= 500 ? 2 : gyr >= 250 ? 3 : 4;
                // Normal filter, performance mode; both at the same rate (whole FIFO frames).
                if (err.isOk()) err = put(AccConf, static_cast<uint8_t>(0xa0 | odrCode(rate)));
                if (err.isOk()) err = put(AccRange, accCode);
                if (err.isOk()) err = put(GyrConf, static_cast<uint8_t>(0xa0 | odrCode(rate)));
                if (err.isOk()) err = put(GyrRange, gyrCode);
                if (err.isOk()) err = put(PwrCtrl, static_cast<uint8_t>(0x0c | (gyro ? 0x02 : 0))); // acc, temp (gyr)
                // The FIFO, headerless, the newest kept when full, emptied for the new frames.
                if (err.isOk()) err = put(FifoConfig0, 0x00);
                if (err.isOk()) err = put(FifoConfig1, n == 0 ? 0x00 : static_cast<uint8_t>(0x40 | (gyro ? 0x80 : 0)));
                if (err.isError()) return err;
                if (gyro && !wasGyro) Task::sleep(50); // the gyroscope's start-up
                // Emptied once the sensors have settled: no frame from before (the gyroscope's
                // first read full scale).
                if (n != 0) {
                        const Error ferr = put(Cmd, 0xb0);
                        if (ferr.isError()) return ferr;
                }
                now = ChipState{rate, acc, gyr, gyro, n != 0};
                return Error::Ok;
        }

        // The FIFO's frames since the last drain, dated and in SI, to every stream.
        void drainLocked() {
                if (!now.fifo || now.rateHz == 0) return;
                const size_t   frameBytes = now.gyro ? 12 : 6;
                const uint32_t periodTicks = 25600 / now.rateHz; // the sensor time's 39.0625 µs ticks
                // The FIFO's length between two readings of the sensor time on the same sample grid
                // point: its newest frame is the sample there.
                uint8_t  t1[3] = {}, t2[3] = {}, len[2] = {};
                int64_t  atNs = 0;
                uint32_t st = 0;
                for (int tries = 0; tries < 3; ++tries) {
                        atNs = Clock::monotonicNs();
                        if (get(SensorTime, t1, 3).isError() || get(FifoLength, len, 2).isError() ||
                            get(SensorTime, t2, 3).isError())
                                return;
                        st = uint32_t(t1[0] | t1[1] << 8 | t1[2] << 16);
                        const uint32_t st2 = uint32_t(t2[0] | t2[1] << 8 | t2[2] << 16);
                        if (st / periodTicks == st2 / periodTicks) break;
                }
                const size_t frames = (size_t(len[0] | (len[1] & 0x3f) << 8)) / frameBytes;
                if (frames == 0) return;
                uint8_t temp[2] = {};
                (void)get(Temperature, temp, 2);
                const float         celsius = 23.0f + static_cast<int16_t>(temp[0] | temp[1] << 8) / 512.0f;
                const int64_t       periodNs = 1'000'000'000LL / now.rateHz;
                const int64_t       newestNs = atNs - int64_t(st % periodTicks) * 39'062'500LL / 1000;
                const BoardImu     &b = board().imu;
                const ImuMath::Axes axes{b.axes[0], b.axes[1], b.axes[2]};
                const float         accScale = float(now.accelRangeG) / 32768.0f * Gravity;
                const float         gyrScale = float(now.gyroRangeDps) / 32768.0f * Radians;
                // A chunk at a time: 21 frames of both, 42 of one.
                constexpr size_t ChunkBytes = 252;
                uint8_t          buf[ChunkBytes];
                ImuFile::Record  records[ChunkBytes / 6];
                for (size_t done = 0; done < frames;) {
                        const size_t take =
                                frames - done < ChunkBytes / frameBytes ? frames - done : ChunkBytes / frameBytes;
                        if (get(FifoData, buf, take * frameBytes).isError()) return;
                        for (size_t i = 0; i < take; ++i) {
                                const uint8_t *f = buf + i * frameBytes;
                                auto           word = [](const uint8_t *p, size_t k) {
                                        return static_cast<int16_t>(p[2 * k] | p[2 * k + 1] << 8);
                                };
                                // Headerless, both: the gyroscope's three words, then the accelerometer's.
                                const uint8_t *accBytes = now.gyro ? f + 6 : f;
                                const int16_t  acc[3] = {word(accBytes, 0), word(accBytes, 1), word(accBytes, 2)};
                                const int16_t  gyr[3] = {now.gyro ? word(f, 0) : int16_t(0),
                                                        now.gyro ? word(f, 1) : int16_t(0),
                                                        now.gyro ? word(f, 2) : int16_t(0)};
                                const ImuMath::Vector av = ImuMath::remap(acc, axes, accScale);
                                const ImuMath::Vector gv = ImuMath::remap(gyr, axes, gyrScale);
                                ImuFile::Record      &r = records[i];
                                r.ns = newestNs - int64_t(frames - 1 - (done + i)) * periodNs;
                                r.accel[0] = av.x;
                                r.accel[1] = av.y;
                                r.accel[2] = av.z;
                                r.gyro[0] = gv.x;
                                r.gyro[1] = gv.y;
                                r.gyro[2] = gv.z;
                                r.celsius = celsius;
                                r.flags = 0;
                        }
                        for (ImuFile *s : streams)
                                if (s != nullptr) s->push(records, take, now.rateHz);
                        done += take;
                }
                return;
        }

        void drainEntry(void *) {
                for (;;) {
                        bool any = false;
                        {
                                Mutex::Locker locker(*lockObject, WaitForever);
                                any = now.fifo;
                                if (any) drainLocked();
                        }
                        // Nothing streams: it waits to be told; else it drains again soon.
                        (void)drainWake->acquire(any ? DrainMs : WaitForever);
                }
        }

} // namespace

Error Imu::acquire(bool gyro) {
        if (device == nullptr) return Error::NotSupported;
        Mutex::Locker locker(*lockObject, WaitForever);
        uint32_t     &count = gyro ? users : accelUsers;
        ++count;
        const Error err = applyLocked();
        if (err.isError()) --count;
        return err;
}

void Imu::release(bool gyro) {
        if (device == nullptr) return;
        Mutex::Locker locker(*lockObject, WaitForever);
        uint32_t     &count = gyro ? users : accelUsers;
        if (count == 0) return;
        --count;
        (void)applyLocked();
        return;
}

Error Imu::addStream(ImuFile &file) {
        if (device == nullptr) return Error::NotSupported;
        Mutex::Locker locker(*lockObject, WaitForever);
        ImuFile     **free = nullptr;
        for (ImuFile *&f : streams)
                if (f == &file)
                        return applyLocked();
                else if (f == nullptr && free == nullptr)
                        free = &f;
        if (free == nullptr) return Error::Busy;
        *free = &file;
        Error err = applyLocked();
        if (err.isOk() && !drainTask.isCreated()) {
                drainWake.create(1, 0);
                drainTask.create();
                Task::Config tc;
                tc.name = "imu";
                tc.stackBytes = 3072;
                tc.priority = 3;
                err = drainTask->start(tc, drainEntry, nullptr);
        }
        if (err.isError()) {
                *free = nullptr;
                (void)applyLocked();
                return err;
        }
        drainWake->release();
        return Error::Ok;
}

void Imu::removeStream(ImuFile &file) {
        if (device == nullptr) return;
        Mutex::Locker locker(*lockObject, WaitForever);
        bool          found = false;
        for (ImuFile *&f : streams)
                if (f == &file) {
                        f = nullptr;
                        found = true;
                }
        if (found) (void)applyLocked();
        return;
}

Imu::Running Imu::running() {
        if (device == nullptr) return Running{};
        Mutex::Locker locker(*lockObject, WaitForever);
        return Running{now.rateHz, now.accelRangeG, now.gyroRangeDps};
}

Result<Imu::Sample> Imu::read() {
        if (device == nullptr) return makeError<Sample>(Error::NotSupported);
        Mutex::Locker locker(*lockObject, WaitForever);
        if (users + accelUsers == 0) return makeError<Sample>(Error::InvalidState);
        uint8_t raw[12], temp[2];
        Error   err = get(AccData, raw, sizeof(raw));
        if (err.isOk()) err = get(Temperature, temp, sizeof(temp));
        if (err.isError()) return makeError<Sample>(err);
        const BoardImu     &b = board().imu;
        const ImuMath::Axes axes{b.axes[0], b.axes[1], b.axes[2]};
        auto                word = [&](size_t i) {
                return static_cast<int16_t>(raw[2 * i] | raw[2 * i + 1] << 8);
        };
        const int16_t acc[3] = {word(0), word(1), word(2)}, gyr[3] = {word(3), word(4), word(5)};
        Sample        s;
        // In g and °/s at the ranges running (a stream may have widened them).
        s.accel = ImuMath::remap(acc, axes, float(now.accelRangeG) / 32768.0f);
        s.gyro = ImuMath::remap(gyr, axes, float(now.gyroRangeDps) / 32768.0f);
        s.celsius = 23.0f + static_cast<int16_t>(temp[0] | temp[1] << 8) / 512.0f;
        return makeResult(s);
}

// Any-motion armed: the accelerometer alone at 50 Hz, the detector's settings (feature page 1 at
// 0x0c: its duration in 20 ms samples and the axes, then its threshold in 0.48 mg and its enable),
// mapped to INT1 with the pin driven (@p pin) or not (`imu motion`: the status alone).
Error Imu::armMotion(bool pin, uint16_t threshold, uint16_t samples, uint8_t accConf) {
        if (device == nullptr) return Error::NotSupported;
        Mutex::Locker locker(*lockObject, WaitForever);
        // Reset and loaded afresh: the feature settings as the configuration starts them (the chip
        // keeps whatever was last written across power-offs).
        Error err = loadConfigLocked(true);
        if (err.isOk()) err = wakeRegisters();
        if (err.isOk()) err = put(PwrCtrl, 0x04); // the accelerometer alone
        if (err.isOk()) err = put(AccConf, accConf);
        uint8_t status = 0;
        uint8_t page[16];
        if (err.isOk()) err = put(FeatPage, 1);
        if (err.isOk()) err = get(Features, page, sizeof(page));
        if (err.isOk()) {
                // Its output's routing (bits 11-14 of the second word: 7 as the configuration starts
                // them) kept: without it the detector fires into nothing.
                const uint16_t was = static_cast<uint16_t>(page[0x0e] | page[0x0f] << 8);
                const uint16_t word0 = (samples & 0x1fff) | 0xe000;
                const uint16_t word1 = (was & 0x7800) | (threshold & 0x7ff) | 0x8000;
                page[0x0c] = word0 & 0xff;
                page[0x0d] = word0 >> 8;
                page[0x0e] = word1 & 0xff;
                page[0x0f] = word1 >> 8;
                err = putBytes(Features, page, sizeof(page));
        }
        uint8_t back[16] = {};
        if (err.isOk()) err = get(Features, back, sizeof(back));
        if (err.isOk() && std::memcmp(back, page, sizeof(page)) != 0) {
                bmdsWarn("imu: any-motion's settings didn't take (0x%02x%02x 0x%02x%02x read back)", back[0x0d],
                         back[0x0c], back[0x0f], back[0x0e]);
                err = Error::DeviceError;
        }
        if (err.isOk()) err = put(Int1IoCtrl, pin ? 0x0a : 0x00); // output on, push-pull, active high
        if (err.isOk()) err = put(IntLatch, 0x01);                // latched until read
        if (err.isOk()) err = put(Int1MapFeat, AnyMotionBit);
        if (err.isOk()) err = get(IntStatus0, &status, 1); // anything from before cleared
        if (err.isOk() && pin) err = put(PwrConf, 0x03);   // advanced power save while it waits
        users = 0;
        for (ImuFile *&f : streams) f = nullptr; // the streams have no data from here
        now = ChipState{};
        return err;
}

Error Imu::wakeOnMotion() {
        if (device == nullptr || !board().imu.wakesBoard) return Error::NotSupported;
        // Bosch's defaults: 100 ms over about 82 mg; 50 Hz averaged, low power.
        return armMotion(true, 0xaa, 5, 0x17);
}

Result<bool> Imu::takeMotion() {
        if (device == nullptr) return makeError<bool>(Error::NotSupported);
        Mutex::Locker locker(*lockObject, WaitForever);
        uint8_t       status = 0;
        const Error   err = get(IntStatus0, &status, 1);
        if (err.isError()) return makeError<bool>(err);
        return makeResult((status & AnyMotionBit) != 0);
}

void Imu::disarmMotion() {
        if (device == nullptr) return;
        Mutex::Locker locker(*lockObject, WaitForever);
        (void)put(Int1MapFeat, 0x00);
        (void)put(Int1IoCtrl, 0x00);
        (void)sleepLocked();
        return;
}

namespace {

        // `imu [watch]`: a reading (or five a second until Ctrl+C) and which edge is up.
        // `imu motion [SECONDS]`: the any-motion detector armed (the wake line left alone), each
        // time it fires told.
        int runMotion(CommandContext &ctx, uint32_t seconds, uint16_t threshold, uint8_t accConf) {
                if (const Error err = Imu::armMotion(false, threshold, threshold < 0xaa ? 1 : 5, accConf);
                    err.isError()) {
                        ctx.eprintf("imu: %s\n", err.desc());
                        return Shell::ExitFailure;
                }
                ctx.printf("Move it: any-motion armed for %lu s\n", static_cast<unsigned long>(seconds));
                uint32_t fired = 0;
                int      status = Shell::ExitSuccess;
                for (uint32_t i = 0; i < seconds * 10; ++i) {
                        if (ctx.shell().interrupt().sleep(100).isError()) {
                                status = Shell::ExitInterrupted;
                                break;
                        }
                        auto [moved, err] = Imu::takeMotion();
                        if (err.isOk() && moved)
                                ctx.printf("motion (%lu.%lu s)\n", static_cast<unsigned long>(i / 10),
                                           static_cast<unsigned long>(i % 10));
                        fired += err.isOk() && moved;
                }
                Imu::disarmMotion();
                ctx.printf("%lu detections\n", static_cast<unsigned long>(fired));
                return status;
        }

        int runImu(CommandContext &ctx) {
                const auto args = ctx.args();
                if (args.size() >= 2 && std::strcmp(args[1], "motion") == 0) {
                        unsigned long seconds = args.size() >= 3 ? std::strtoul(args[2], nullptr, 10) : 10;
                        // A test aid: the threshold (0.48 mg) and ACC_CONF, Bosch's 0xaa and 0x17 if not given.
                        const unsigned long threshold = args.size() >= 4 ? std::strtoul(args[3], nullptr, 0) : 0xaa;
                        const unsigned long accConf = args.size() >= 5 ? std::strtoul(args[4], nullptr, 0) : 0x17;
                        if (args.size() > 5 || seconds == 0 || seconds > 600 || threshold > 0x7ff || accConf > 0xff)
                                return ctx.usage();
                        if (!Imu::exists()) {
                                ctx.eprintf("imu: this board has no motion sensor\n");
                                return Shell::ExitFailure;
                        }
                        return runMotion(ctx, static_cast<uint32_t>(seconds), static_cast<uint16_t>(threshold),
                                         static_cast<uint8_t>(accConf));
                }
                const bool watch = args.size() == 2 && std::strcmp(args[1], "watch") == 0;
                if (args.size() > 2 || (args.size() == 2 && !watch)) return ctx.usage();
                if (!Imu::exists()) {
                        ctx.eprintf("imu: this board has no motion sensor\n");
                        return Shell::ExitFailure;
                }
                if (const Error err = Imu::acquire(); err.isError()) {
                        ctx.eprintf("imu: %s\n", err.desc());
                        return Shell::ExitFailure;
                }
                ImuMath::Orientation up = ImuMath::Orientation::Unknown;
                int                  status = Shell::ExitSuccess;
                for (;;) {
                        auto [s, err] = Imu::read();
                        if (err.isError()) {
                                ctx.eprintf("imu: %s\n", err.desc());
                                status = Shell::ExitFailure;
                                break;
                        }
                        up = ImuMath::orientation(s.accel, up);
                        ctx.printf("accel %+6.3f %+6.3f %+6.3f g  gyro %+7.1f %+7.1f %+7.1f dps  %4.1f C  %s\n",
                                   double(s.accel.x), double(s.accel.y), double(s.accel.z), double(s.gyro.x),
                                   double(s.gyro.y), double(s.gyro.z), double(s.celsius), ImuMath::orientationName(up));
                        if (!watch) break;
                        if (ctx.shell().interrupt().sleep(200).isError()) {
                                status = Shell::ExitInterrupted;
                                break;
                        }
                }
                Imu::release();
                if (!watch && Imu::bootWake() == Imu::Wake::Motion) ctx.printf("At boot: it had felt motion\n");
                return status;
        }

} // namespace

BMDS_SHELL_COMMAND(imu, runImu, "[watch | motion [SECONDS]]",
                   "The motion sensor: acceleration (g), rotation (degrees a second), temperature and which edge "
                   "of the screen is up; watch: five a second until Ctrl+C; motion: its wake-on-motion detector, "
                   "armed (the board stays on), each time it fires")

BMDS_NAMESPACE_END
