/**
 * @file      es8388.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * The ES8388, played only (devplan/audio.md §28). Register names are the datasheet's (rev 5.0);
 * values it leaves out are Espressif's (esp_codec_dev's es8388.c), noted where written.
 */

#include <array>
#include <cstdio>
#include <bmds/boardlines.h>
#include <bmds/es8388.h>
#include <bmds/task.h>

BMDS_NAMESPACE_BEGIN

namespace R = Es8388Regs;

namespace {

        using Type = AudioControl::Type;

        // devplan/audio.md §28: names and values are the `audio ctl` interface.
        constexpr AudioControl Controls[Es8388::ControlCount] = {
                {"dac-volume", "DAC digital volume", Type::Decibel, R::MinVolumeCentiDb, R::MaxVolumeCentiDb, 50, ""},
                {"dac-mute", "Mute the DAC", Type::Bool, 0, 1, 1, ""},
                {"dac-ramp", "Volume soft ramp: 0.5 dB per 4, 32, 64 or 128 frames", Type::Enum, 0, 4, 1,
                 "off|4|32|64|128"},
                {"out-volume", "The outputs' (LOUT1, ROUT1) analog volume", Type::Decibel, R::MinOutCentiDb,
                 R::MaxOutCentiDb, 150, ""},
        };
        // dac-ramp 32: 0.5 dB per 32 frames, 60 dB in 80 ms at 48 kHz (as the ES8311's, §17).
        constexpr int32_t Defaults[Es8388::ControlCount] = {0, 0, 2, 0};

        // 0x00 to 0x34, then the DLL registers Espressif writes.
        constexpr std::array<uint8_t, R::LastRegister + 1 + 3> RegisterList = [] {
                std::array<uint8_t, R::LastRegister + 1 + 3> list{};
                for (size_t i = 0; i <= R::LastRegister; ++i) list[i] = static_cast<uint8_t>(i);
                list[R::LastRegister + 1] = R::Dll1;
                list[R::LastRegister + 2] = R::Dll2;
                list[R::LastRegister + 3] = R::Dll3;
                return list;
        }();

        constexpr uint8_t DacMuteBit = 0x04; // DACCONTROL3: DACMute
        constexpr uint8_t DacWord32 = 0x20;  // DACCONTROL1: DACWL 100 (32-bit), I2S format

        // DACCONTROL3's ramp bits for dac-ramp's value (0: off).
        uint8_t rampBits(int32_t v) {
                return v <= 0 ? 0x00 : static_cast<uint8_t>(((v - 1) & 3) << 6 | 0x20);
        }

} // namespace

Es8388::Es8388(I2cBus &bus, uint8_t address, BoardLine power) : _bus(bus), _power(power), _address(address) {
        for (size_t i = 0; i < ControlCount; ++i) _values[i] = Defaults[i];
}

Error Es8388::attach() {
        _fault = {};
        if (_power.isValid()) {
                const Error err = BoardLines::set(_power, true, TimeoutMs);
                if (err.isError()) {
                        _fault = {err, -1, 0, 0, "power line"};
                        return err;
                }
        }
        if (_device == nullptr) {
                auto [device, err] = _bus.device(_address, 0, TimeoutMs);
                if (err.isError()) {
                        _fault = {err, -1, 0, 0, "bus device"};
                        return err;
                }
                _device = device;
        }
        // No id register: an answer at its address is the chip.
        auto [c1, err] = _device->readRegister(R::Control1, TimeoutMs);
        if (err.isError()) {
                _fault = {err, R::Control1, 0, 0, "answer"};
                return err;
        }
        _control1 = c1;
        return Error::Ok;
}

void Es8388::identity(char *out, size_t size) const {
        std::snprintf(out, size, "no id register; answers at 0x%02x (CONTROL1 0x%02x)", unsigned(_address),
                      unsigned(_control1));
        return;
}

Error Es8388::raw(uint8_t reg, uint8_t value, const char *what) {
        if (_device == nullptr) return Error::InvalidState;
        const Error err = _device->writeRegister(reg, value, TimeoutMs);
        if (err.isError()) _fault = {err, reg, value, 0, what};
        return err;
}

Error Es8388::put(uint8_t reg, uint8_t value, const char *what) {
        if (Error err = raw(reg, value, what); err.isError()) return err;
        if (reg <= R::LastRegister) {
                _shadow[reg] = value;
                _written[reg / 8] = static_cast<uint8_t>(_written[reg / 8] | (1u << (reg % 8)));
        }
        auto [back, rerr] = _device->readRegister(reg, TimeoutMs);
        if (rerr.isError()) {
                _fault = {rerr, reg, value, 0, what};
                return rerr;
        }
        if (back != value) {
                _fault = {Error::DeviceError, reg, value, back, what};
                return Error::DeviceError;
        }
        return Error::Ok;
}

Error Es8388::start(uint32_t mclkHz, uint32_t rateHz) {
        _running = false;
        _fault = {};
        auto [ratio, rerr] = R::clockRegister(mclkHz, rateHz);
        if (rerr.isError()) {
                _fault = {rerr, R::DacControl2, 0, 0, "clock ratio"};
                return rerr;
        }
        // M5Unified's order for this board (M5Unified.inl, _speaker_enabled_cb_tab5): reset, then
        // CONTROL1 with EnRef and SeqEn before anything is powered. The chip takes the reference
        // and the power-up sequence only as it powers up: Espressif's order (CONTROL1 = 0x12,
        // EnRef off, written after the power registers) left it silent, and so did writing
        // M5Unified's values while it ran (devplan/audio.md §28, 2026-11-24).
        // A chip left playing (a restart, a crash) goes down the same way first, MCLK running.
        if (Error err = powerDown("power down"); err.isError()) return err;
        if (Error err = raw(R::Control1, 0x80, "reset"); err.isError()) return err;
        if (Error err = raw(R::Control1, 0x00, "reset"); err.isError()) return err;
        for (uint8_t &b : _written) b = 0;
        if (Error err = raw(R::Control1, 0x0e, "start"); err.isError()) return err; // SeqEn, EnRef, VMID 500k
        if (Error err = raw(R::Control2, 0x00, "start"); err.isError()) return err; // bit 6 reads back set
        struct Write {
                        uint8_t reg, value;
        };
        const Write setup[] = {
                {R::ChipPower, 0x0a},  // the DAC side powered (the ADC's DLL and reference off)
                {R::AdcPower, 0xff},   // the ADC side off
                {R::DacPower, 0x3c},   // both DACs, LOUT1/ROUT1/LOUT2/ROUT2
                {0x05, 0x00},          // ChipLowPower1
                {0x06, 0x00},          // ChipLowPower2
                {0x07, 0x7c},          // VSEL
                {R::MasterMode, 0x00}, // slave
                {R::DacControl1, DacWord32},
                {R::DacControl2, ratio},
                {R::DacControl3, static_cast<uint8_t>(rampBits(_values[DacRamp]) | DacMuteBit)}, // muted
                {0x1c, 0x08}, // DACCONTROL6: click-free power up and down
                {0x1d, 0x00}, // DACCONTROL7
                {R::DacControl16, 0x00},
                {R::DacControl17, 0xb8}, // the left DAC to the left mixer
                {R::DacControl20, 0xb8}, // the right DAC to the right mixer
                {R::DacControl21, 0x08}, // the ADC's and the DAC's LRCK apart
                {R::DacControl23, 0x00}, // VROI 1.5 kΩ
                {R::Out2VolumeL, 0x21},
                {R::Out2VolumeR, 0x21},
        };
        for (const Write &w : setup)
                if (Error err = put(w.reg, w.value, "start"); err.isError()) return err;
        // The state machines reset and let go, set up (esp_codec_dev's es8388_start: CHIPPOWER 0xf0,
        // then 0x00). Without it the DAC's came up silent on every other start, the registers the
        // same either way: the reset in CONTROL1 doesn't reach it (devplan/audio.md §28).
        if (Error err = raw(R::ChipPower, 0xfa, "state machines"); err.isError()) return err;
        if (Error err = put(R::ChipPower, 0x0a, "state machines"); err.isError()) return err;
        for (size_t i = 0; i < ControlCount; ++i)
                if (Error err = apply(i); err.isError()) return err;
        _running = true;
        return Error::Ok;
}

Error Es8388::powerDown(const char *what) {
        // M5Unified's order (its Tab5 speaker callback): muted, the DACs and outputs down, then the
        // chip, with MCLK still running. Left powered as MCLK stops (only muted, as this driver
        // first did), the chip played silence from its next start on: the reset in start() didn't
        // bring it back, a reboot neither, this sequence did (devplan/audio.md §28, 2026-11-29).
        if (Error err = put(R::DacControl3, static_cast<uint8_t>(_shadow[R::DacControl3] | DacMuteBit), what);
            err.isError())
                return err;
        if (Error err = put(R::DacPower, 0xc0, what); err.isError()) return err;
        return put(R::ChipPower, 0xff, what);
}

Error Es8388::stop() {
        if (_device == nullptr) return Error::Ok;
        _running = false;
        // The engine has faded the streams out and the amplifier is off, MCLK still runs.
        return powerDown("stop");
}

Span<const AudioControl> Es8388::controls() const {
        return Span<const AudioControl>(Controls);
}

int32_t Es8388::controlValue(size_t index) const {
        return index < ControlCount ? _values[index] : 0;
}

Error Es8388::setControl(size_t index, int32_t value) {
        if (index >= ControlCount) return Error::Invalid;
        _values[index] = value;
        return _running ? apply(index) : Error::Ok;
}

Error Es8388::setVolume(int32_t centiDb) {
        const AudioControl &c = Controls[DacVolume];
        return setControl(DacVolume, centiDb < c.min ? c.min : (centiDb > c.max ? c.max : centiDb));
}

Error Es8388::apply(size_t index) {
        const int32_t v = _values[index];
        switch (index) {
                case DacVolume: {
                        const uint8_t reg = R::volumeRegister(v);
                        const Error   err = put(R::DacVolumeL, reg, "dac-volume");
                        return err.isError() ? err : put(R::DacVolumeR, reg, "dac-volume");
                }
                case DacMute:
                case DacRamp:
                        return put(R::DacControl3,
                                   static_cast<uint8_t>(rampBits(_values[DacRamp]) |
                                                        (_values[DacMute] != 0 ? DacMuteBit : 0)),
                                   Controls[index].name);
                case OutVolume: {
                        const uint8_t reg = R::outVolumeRegister(v);
                        const Error   err = put(R::Out1VolumeL, reg, "out-volume");
                        return err.isError() ? err : put(R::Out1VolumeR, reg, "out-volume");
                }
                default: return Error::Invalid;
        }
}

Span<const uint8_t> Es8388::registerList() const {
        return Span<const uint8_t>(RegisterList.data(), RegisterList.size());
}

Result<uint8_t> Es8388::readRegister(uint8_t reg) {
        if (_device == nullptr) return makeError<uint8_t>(Error::InvalidState);
        return _device->readRegister(reg, TimeoutMs);
}

Error Es8388::writeRegister(uint8_t reg, uint8_t value) {
        return put(reg, value, "raw write");
}

int16_t Es8388::expectedRegister(uint8_t reg) const {
        if (reg > R::LastRegister || (_written[reg / 8] & (1u << (reg % 8))) == 0) return -1;
        return _shadow[reg];
}

BMDS_NAMESPACE_END
