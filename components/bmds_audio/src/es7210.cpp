/**
 * @file      es7210.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * The ES7210 (devplan/audio.md §28): Espressif's sequence (esp_codec_dev's es7210.c: open,
 * set_fs, enable) for a slave with all four inputs in TDM.
 */

#include <bmds/es7210.h>
#include <bmds/task.h>

BMDS_NAMESPACE_BEGIN

const CaptureLayout &Es7210::layout() const {
        return CaptureLayouts::Es7210;
}

namespace R = Es7210Regs;

Error Es7210::attach() {
        if (_device == nullptr) {
                auto [device, err] = _bus.device(_address, 0, TimeoutMs);
                if (err.isError()) return err;
                _device = device;
        }
        auto [hi, e1] = _device->readRegister(R::ChipId1, TimeoutMs);
        if (e1.isError()) return e1;
        auto [lo, e2] = _device->readRegister(R::ChipId0, TimeoutMs);
        if (e2.isError()) return e2;
        _chipId = static_cast<uint16_t>(hi << 8 | lo);
        return _chipId == R::ExpectedChipId ? Error::Ok : Error::DeviceError;
}

Error Es7210::put(uint8_t reg, uint8_t value) {
        Error err = _device->writeRegister(reg, value, TimeoutMs);
        if (err.isOk()) {
                auto [back, rerr] = _device->readRegister(reg, TimeoutMs);
                err = rerr.isError() ? rerr : back == value ? Error::Ok : Error::DeviceError;
        }
        if (err.isError()) _faultReg = reg;
        return err;
}

Error Es7210::start(uint32_t mclkHz, uint32_t rateHz) {
        _running = false;
        _faultReg = -1;
        if (_device == nullptr) return Error::InvalidState;
        auto [plan, perr] = R::clockPlan(mclkHz, rateHz);
        if (perr.isError()) return perr;
        // Reset (not read back: the bits clear themselves).
        if (Error err = _device->writeRegister(R::Reset, 0xff, TimeoutMs); err.isError()) return err;
        if (Error err = _device->writeRegister(R::Reset, 0x41, TimeoutMs); err.isError()) return err;
        struct Write {
                        uint8_t reg, value;
        };
        const Write setup[] = {
                {R::ClockOff, 0x3f},
                {R::TimeControl0, 0x30}, // Espressif: the state cycles
                {R::TimeControl1, 0x30},
                {R::Adc12Hpf2, 0x2a}, // Espressif: the high-pass filters' quick setup
                {R::Adc12Hpf1, 0x0a},
                {R::Adc34Hpf2, 0x0a},
                {R::Adc34Hpf1, 0x2a},
                {R::Mode, 0x10},      // slave; bit 4 (M5Unified's): without it SDOUT carries 2 frames in 16
                {R::Analog, 0x43},    // VDDA 3.3 V, VMID 5 kΩ start
                {R::Mic12Bias, 0x70}, // 2.87 V
                {R::Mic34Bias, 0x70},
                {R::Osr, plan.osr},
                {R::MainClock, plan.mainClock},
                {R::Sdp1, 0x60},     // 16-bit words, I2S
                {R::Sdp2, 0x02},     // 1×FS I2S TDM: the four on SDOUT1
                {R::ClockOff, 0x20}, // the four ADCs' clocks on
                {R::PowerDown, 0x00},
                {static_cast<uint8_t>(R::Mic1Power + 0), 0x08},
                {static_cast<uint8_t>(R::Mic1Power + 1), 0x08},
                {static_cast<uint8_t>(R::Mic1Power + 2), 0x08},
                {static_cast<uint8_t>(R::Mic1Power + 3), 0x08},
                {R::Mic12Power, 0x00},
                {R::Mic34Power, 0x00},
        };
        for (const Write &w : setup)
                if (Error err = put(w.reg, w.value); err.isError()) return err;
        for (size_t i = 0; i < Inputs; ++i)
                if (Error err = put(static_cast<uint8_t>(R::Mic1Gain + i), static_cast<uint8_t>(0x10 | _gain[i]));
                    err.isError())
                        return err;
        // The state machine started (Espressif's last two writes).
        if (Error err = _device->writeRegister(R::Reset, 0x71, TimeoutMs); err.isError()) return err;
        if (Error err = _device->writeRegister(R::Reset, 0x41, TimeoutMs); err.isError()) return err;
        _running = true;
        return Error::Ok;
}

Error Es7210::stop() {
        if (_device == nullptr) return Error::Ok;
        _running = false;
        // The inputs' power, bias, ADCs and PGAs off, then the analog side and the clocks.
        static constexpr uint8_t Regs[] = {0x47, 0x48, 0x49, 0x4a, 0x4b, 0x4c};
        for (const uint8_t reg : Regs)
                if (Error err = _device->writeRegister(reg, 0xff, TimeoutMs); err.isError()) return err;
        if (Error err = _device->writeRegister(R::Analog, 0xc0, TimeoutMs); err.isError()) return err;
        if (Error err = _device->writeRegister(R::ClockOff, 0x7f, TimeoutMs); err.isError()) return err;
        return _device->writeRegister(R::PowerDown, 0x07, TimeoutMs);
}

Error Es7210::setGain(size_t input, int32_t centiDb) {
        if (input >= Inputs) return Error::Invalid;
        _gain[input] = R::gainCode(centiDb);
        if (!_running) return Error::Ok;
        return put(static_cast<uint8_t>(R::Mic1Gain + input), static_cast<uint8_t>(0x10 | _gain[input]));
}

int32_t Es7210::gain(size_t input) const {
        return input < Inputs ? R::gainCentiDb(_gain[input]) : 0;
}

BMDS_NAMESPACE_END
