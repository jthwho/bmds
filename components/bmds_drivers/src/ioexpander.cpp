/**
 * @file      ioexpander.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#include <bmds/i2cbus.h>
#include <bmds/ioexpander.h>

BMDS_NAMESPACE_BEGIN

namespace {

        // PI4IOE5V6408 registers (its datasheet, table 6).
        constexpr uint8_t RegId = 0x01;         // bits 7:5 the manufacturer (0b101), 4:2 the revision
        constexpr uint8_t RegDirection = 0x03;  // 1: output
        constexpr uint8_t RegOutput = 0x05;     // the level driven
        constexpr uint8_t RegHighZ = 0x07;      // 1: the output not driven
        constexpr uint8_t RegPullEnable = 0x0b; // 1: the pull on
        constexpr uint8_t RegPullSelect = 0x0d; // 1: up, 0: down
        constexpr uint8_t RegInput = 0x0f;      // the pins' levels

        constexpr uint8_t ManufacturerMask = 0xe0;
        constexpr uint8_t Manufacturer = 0xa0;

        constexpr uint32_t BusHz = 400'000; // the chip's fastest; the bus's clock if slower

        uint8_t withBit(uint8_t value, uint8_t pin, bool set) {
                const uint8_t bit = uint8_t(1u << pin);
                return set ? uint8_t(value | bit) : uint8_t(value & ~bit);
        }

} // namespace

Error Pi4ioe5v6408::attach(unsigned int timeoutMs) {
        Mutex::Locker lock(_lock, timeoutMs);
        if (!lock.isLocked()) return Error::Timeout;
        if (_device == nullptr) {
                const uint32_t hz = _bus.clockHz() < BusHz ? _bus.clockHz() : BusHz;
                auto [device, err] = _bus.device(_address, hz, timeoutMs);
                if (err.isError()) return err;
                _device = device;
        }
        auto [id, err] = _device->readRegister(RegId, timeoutMs);
        if (err.isError()) return err == Error::IoError ? Error::NotFound : err; // no answer
        if ((id & ManufacturerMask) != Manufacturer) return Error::NotFound;
        // The registers as the chip has them: a restart without a reset leaves the pins as they were.
        const uint8_t regs[] = {RegDirection, RegOutput, RegHighZ, RegPullEnable, RegPullSelect};
        uint8_t      *copies[] = {&_direction, &_output, &_highZ, &_pullEnable, &_pullUp};
        for (size_t i = 0; i < sizeof(regs); ++i) {
                auto [value, rerr] = _device->readRegister(regs[i], timeoutMs);
                if (rerr.isError()) return rerr;
                *copies[i] = value;
        }
        return Error::Ok;
}

Error Pi4ioe5v6408::write(uint8_t reg, uint8_t value, uint8_t &cached, unsigned int timeoutMs) {
        if (value == cached) return Error::Ok;
        const Error err = _device->writeRegister(reg, value, timeoutMs);
        if (err.isOk()) cached = value;
        return err;
}

Error Pi4ioe5v6408::setOutput(uint8_t pin, bool high, unsigned int timeoutMs) {
        if (pin >= 8) return Error::Invalid;
        Mutex::Locker lock(_lock, timeoutMs);
        if (!lock.isLocked()) return Error::Timeout;
        if (_device == nullptr) return Error::InvalidState;
        // The level first, then driven, then an output: no glitch to the other level.
        Error err = write(RegOutput, withBit(_output, pin, high), _output, timeoutMs);
        if (err.isOk()) err = write(RegHighZ, withBit(_highZ, pin, false), _highZ, timeoutMs);
        if (err.isOk()) err = write(RegDirection, withBit(_direction, pin, true), _direction, timeoutMs);
        return err;
}

Error Pi4ioe5v6408::setInput(uint8_t pin, Pull pull, unsigned int timeoutMs) {
        if (pin >= 8) return Error::Invalid;
        Mutex::Locker lock(_lock, timeoutMs);
        if (!lock.isLocked()) return Error::Timeout;
        if (_device == nullptr) return Error::InvalidState;
        // The pull first, so the pin goes to its level as soon as it is let go.
        Error err = Error::Ok;
        if (pull != Pull::None) err = write(RegPullSelect, withBit(_pullUp, pin, pull == Pull::Up), _pullUp, timeoutMs);
        if (err.isOk())
                err = write(RegPullEnable, withBit(_pullEnable, pin, pull != Pull::None), _pullEnable, timeoutMs);
        if (err.isOk()) err = write(RegDirection, withBit(_direction, pin, false), _direction, timeoutMs);
        if (err.isOk()) err = write(RegHighZ, withBit(_highZ, pin, true), _highZ, timeoutMs);
        return err;
}

Result<bool> Pi4ioe5v6408::level(uint8_t pin, unsigned int timeoutMs) {
        if (pin >= 8) return makeError<bool>(Error::Invalid);
        Mutex::Locker lock(_lock, timeoutMs);
        if (!lock.isLocked()) return makeError<bool>(Error::Timeout);
        if (_device == nullptr) return makeError<bool>(Error::InvalidState);
        // An output's input bit reads 0 whatever it drives (seen on the Tab5, 2026-11-23): its
        // level is the output register's.
        if ((_direction & (1u << pin)) != 0) return makeResult((_output & (1u << pin)) != 0);
        auto [value, err] = _device->readRegister(RegInput, timeoutMs);
        if (err.isError()) return makeError<bool>(err);
        return makeResult((value & (1u << pin)) != 0);
}

bool Pi4ioe5v6408::isOutput(uint8_t pin) const {
        Mutex::Locker lock(_lock, WaitForever);
        return pin < 8 && (_direction & (1u << pin)) != 0;
}

BMDS_NAMESPACE_END
