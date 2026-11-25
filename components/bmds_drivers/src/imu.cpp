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
#include <bmds/imu.h>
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
        constexpr uint8_t ChipId = 0x00, AccData = 0x0c, IntStatus0 = 0x1c, InternalStatus = 0x21, Temperature = 0x22;
        constexpr uint8_t FeatPage = 0x2f, Features = 0x30, AccConf = 0x40, AccRange = 0x41, GyrConf = 0x42,
                          GyrRange = 0x43, Int1IoCtrl = 0x53, IntLatch = 0x55, Int1MapFeat = 0x56, InitCtrl = 0x59,
                          InitAddr0 = 0x5b, InitData = 0x5e, PwrConf = 0x7c, PwrCtrl = 0x7d, Cmd = 0x7e;
        constexpr uint8_t ExpectedChipId = 0x24;
        constexpr uint8_t AnyMotionBit = 0x40; // INT_STATUS_0 and INT1_MAP_FEAT
        // ±4 g in 16 bits, ±1000 °/s in 16 bits.
        constexpr float        AccScale = 4.0f / 32768.0f, GyrScale = 1000.0f / 32768.0f;
        constexpr unsigned int BusMs = 50;
        constexpr size_t       Chunk = 64; // the configuration's bytes a write (even, as the chip wants)

        constinit I2cDevice          *device = nullptr;
        constinit StaticObject<Mutex> lockObject;
        constinit Imu::Wake           woke = Imu::Wake::None;
        constinit uint32_t            users = 0;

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
        return Error::Ok;
}

bool Imu::exists() {
        return device != nullptr;
}

Imu::Wake Imu::bootWake() {
        return woke;
}

Error Imu::acquire() {
        if (device == nullptr) return Error::NotSupported;
        Mutex::Locker locker(*lockObject, WaitForever);
        if (users++ != 0) return Error::Ok;
        Error err = loadConfigLocked();
        if (err.isOk()) err = wakeRegisters();
        if (err.isOk()) err = put(AccConf, 0xa8);  // 100 Hz, normal filter, performance mode
        if (err.isOk()) err = put(AccRange, 0x01); // ±4 g
        if (err.isOk()) err = put(GyrConf, 0xa9);  // 200 Hz, normal filter, performance mode
        if (err.isOk()) err = put(GyrRange, 0x01); // ±1000 °/s
        if (err.isOk()) err = put(PwrCtrl, 0x0e);  // accelerometer, gyroscope, temperature
        if (err.isError()) {
                --users;
                return err;
        }
        Task::sleep(50); // the gyroscope's start-up
        return Error::Ok;
}

void Imu::release() {
        if (device == nullptr) return;
        Mutex::Locker locker(*lockObject, WaitForever);
        if (users == 0 || --users != 0) return;
        (void)sleepLocked();
        return;
}

Result<Imu::Sample> Imu::read() {
        if (device == nullptr) return makeError<Sample>(Error::NotSupported);
        Mutex::Locker locker(*lockObject, WaitForever);
        if (users == 0) return makeError<Sample>(Error::InvalidState);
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
        s.accel = ImuMath::remap(acc, axes, AccScale);
        s.gyro = ImuMath::remap(gyr, axes, GyrScale);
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
