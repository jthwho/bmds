/**
 * @file      ioexpander.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstdint>
#include <bmds/config.h>
#include <bmds/error.h>
#include <bmds/mutex.h>
#include <bmds/result.h>

BMDS_NAMESPACE_BEGIN

class I2cBus;
class I2cDevice;

/**
 * @brief An I2C IO expander: pins a board uses as control and sense lines
 *        (`BoardLine`, devplan/tab5.md §3.2). Driven through `BoardLines`;
 *        the chips' drivers implement this.
 *
 * Each pin is an output driven high or low, or an input, with an optional
 * pull. Changes are one register write: the driver keeps the chip's
 * registers, read once at `attach()` (a software restart leaves the chip as
 * it was; only the board's reset line resets it).
 *
 * @par Thread Safety
 * Thread-safe (a lock per chip). Not ISR-safe.
 */
class IoExpander {
        public:
                /** @brief What an input pin is pulled to. */
                enum class Pull : uint8_t {
                        None, ///< Floating (the board's own pull, if any).
                        Up,   ///< The chip's pull-up.
                        Down, ///< The chip's pull-down.
                };

                IoExpander() = default;
                IoExpander(const IoExpander &) = delete;
                IoExpander &operator=(const IoExpander &) = delete;

                /** @brief Returns the chip's name, e.g. `"PI4IOE5V6408"`. */
                virtual const char *name() const = 0;

                /** @brief Returns the pins it has. */
                virtual uint8_t pinCount() const = 0;

                /**
                 * @brief Finds the chip and reads its registers.
                 * @return `Ok`, `NotFound` (another chip, or none), or the bus's error.
                 * @blocking
                 */
                virtual Error attach(unsigned int timeoutMs) = 0;

                /**
                 * @brief Drives @p pin high or low (its level set before it becomes an output, so
                 *        it doesn't glitch).
                 * @return `Ok`, `Invalid` (no such pin), `InvalidState` (not attached), or the bus's error.
                 * @blocking
                 */
                virtual Error setOutput(uint8_t pin, bool high, unsigned int timeoutMs) = 0;

                /**
                 * @brief Makes @p pin an input pulled by @p pull (an open-drain line let go).
                 * @return As `setOutput()`.
                 * @blocking
                 */
                virtual Error setInput(uint8_t pin, Pull pull, unsigned int timeoutMs) = 0;

                /**
                 * @brief Reads @p pin's level (an output's too: what the pin is at).
                 * @return The level, or as `setOutput()`.
                 * @blocking
                 */
                virtual Result<bool> level(uint8_t pin, unsigned int timeoutMs) = 0;

                /** @brief Returns true if @p pin is an output (as last set). */
                virtual bool isOutput(uint8_t pin) const = 0;

        protected:
                ~IoExpander() = default;
};

/**
 * @brief The Diodes PI4IOE5V6408: 8 pins on I2C (address 0x43 or 0x44).
 *
 * Registers: 0x01 device id and control, 0x03 direction (1: output), 0x05
 * output state, 0x07 output high-impedance (1: not driven), 0x0b pull
 * enable, 0x0d pull select (1: up), 0x0f input state. Its interrupt output
 * isn't used: inputs are read when asked.
 *
 * @par Thread Safety
 * Thread-safe. Not ISR-safe.
 */
class Pi4ioe5v6408 final : public IoExpander {
        public:
                /** @brief Constructs the chip at @p address on @p bus. */
                Pi4ioe5v6408(I2cBus &bus, uint8_t address) : _bus(bus), _address(address) {}

                const char  *name() const override { return "PI4IOE5V6408"; }
                uint8_t      pinCount() const override { return 8; }
                Error        attach(unsigned int timeoutMs) override;
                Error        setOutput(uint8_t pin, bool high, unsigned int timeoutMs) override;
                Error        setInput(uint8_t pin, Pull pull, unsigned int timeoutMs) override;
                Result<bool> level(uint8_t pin, unsigned int timeoutMs) override;
                bool         isOutput(uint8_t pin) const override;

        private:
                // Writes register @p reg as @p value if it differs from the copy @p cached (kept on
                // success). Under _lock.
                Error write(uint8_t reg, uint8_t value, uint8_t &cached, unsigned int timeoutMs);

                I2cBus       &_bus;
                I2cDevice    *_device = nullptr;
                mutable Mutex _lock;
                uint8_t       _address;
                uint8_t       _direction = 0; // the chip's registers, as last read or written
                uint8_t       _output = 0;
                uint8_t       _highZ = 0xff;
                uint8_t       _pullEnable = 0;
                uint8_t       _pullUp = 0;
};

BMDS_NAMESPACE_END
