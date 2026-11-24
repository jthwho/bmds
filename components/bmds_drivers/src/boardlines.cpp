/**
 * @file      boardlines.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#include <atomic>
#include <driver/gpio.h>
#include <bmds/boardlines.h>
#include <bmds/i2cbus.h>
#include <bmds/ioexpander.h>
#include <bmds/log.h>
#include <bmds/staticobject.h>
#include <bmds/task.h>

BMDS_NAMESPACE_BEGIN

namespace {

        constexpr unsigned int AttachTimeoutMs = 100;
        constexpr unsigned int StepTimeoutMs = 100;

        // The board's expanders, by `Board::expanders`' index: made at init(), kept. As many as
        // the board lists (one slot when it lists none: no zero-length arrays).
        constexpr size_t ExpanderSlots = board().expanders.size() > 0 ? board().expanders.size() : 1;

        constinit StaticObject<Pi4ioe5v6408> pi4ioe5v6408s[ExpanderSlots];
        constinit IoExpander                *expanders[ExpanderSlots] = {};

        // The GPIOs set up by a set() (gpio_config once; the direction after).
        constinit std::atomic<uint64_t> configured{0};

        Error setGpio(const BoardLine &line, bool asserted) {
                const auto     pin = static_cast<gpio_num_t>(line.gpio);
                const bool     release = line.openDrain && !asserted;
                const uint64_t bit = 1ull << line.gpio;
                if (!release) (void)gpio_set_level(pin, asserted != line.activeLow ? 1 : 0);
                const gpio_mode_t mode = release ? GPIO_MODE_INPUT : GPIO_MODE_INPUT_OUTPUT;
                if ((configured.load(std::memory_order_acquire) & bit) == 0) {
                        gpio_config_t io = {};
                        io.pin_bit_mask = bit;
                        io.mode = mode;
                        const esp_err_t err = gpio_config(&io);
                        if (err != ESP_OK) return Error::fromEspErr(err);
                        configured.fetch_or(bit, std::memory_order_acq_rel);
                        if (!release) (void)gpio_set_level(pin, asserted != line.activeLow ? 1 : 0); // as set before
                        return Error::Ok;
                }
                return Error::fromEspErr(gpio_set_direction(pin, mode));
        }

} // namespace

Error BoardLines::init() {
        const Board &b = board();
        Error        first = Error::Ok;
        for (size_t i = 0; i < b.expanders.size(); ++i) {
                const BoardExpander &e = b.expanders[i];
                I2cBus              *bus = I2cBus::bus(e.i2c);
                if (bus == nullptr) {
                        bmdsErr("ioexp%u: its bus i2c%u isn't there", unsigned(i), unsigned(e.i2c));
                        if (first.isOk()) first = Error::NotExist;
                        continue;
                }
                IoExpander *chip = nullptr;
                switch (e.chip) {
                        case BoardExpanderChip::Pi4ioe5v6408:
                                pi4ioe5v6408s[i].create(*bus, e.address);
                                chip = &*pi4ioe5v6408s[i];
                                break;
                }
                const Error err = chip->attach(AttachTimeoutMs);
                if (err.isError()) {
                        bmdsErr("ioexp%u: %s at i2c%u 0x%02x: %s", unsigned(i), chip->name(), unsigned(e.i2c),
                                unsigned(e.address), err.desc());
                        if (first.isOk()) first = err;
                        continue;
                }
                expanders[i] = chip;
        }
        for (const BoardLineStep &step : b.powerOn) {
                const Error err = set(step.line, step.asserted, StepTimeoutMs);
                if (err.isError()) {
                        bmdsErr("Board power-on: a line (gpio %d, ioexp %u pin %u): %s", int(step.line.gpio),
                                unsigned(step.line.expander), unsigned(step.line.pin), err.desc());
                        if (first.isOk()) first = err;
                }
                if (step.waitMs > 0) Task::sleep(step.waitMs);
        }
        return first;
}

IoExpander *BoardLines::expander(size_t index) {
        return index < ExpanderSlots ? expanders[index] : nullptr;
}

Error BoardLines::set(const BoardLine &line, bool asserted, unsigned int timeoutMs) {
        if (line.isGpio()) return setGpio(line, asserted);
        if (!line.isExpanderPin()) return Error::Invalid;
        IoExpander *chip = expander(line.expander);
        if (chip == nullptr) return Error::NotExist;
        if (line.openDrain && !asserted) {
                // Let go: pulled to the level that isn't asserted.
                const auto pull = line.activeLow ? IoExpander::Pull::Up : IoExpander::Pull::Down;
                return chip->setInput(line.pin, pull, timeoutMs);
        }
        return chip->setOutput(line.pin, asserted != line.activeLow, timeoutMs);
}

Result<bool> BoardLines::isAsserted(const BoardLine &line, unsigned int timeoutMs) {
        if (line.isGpio())
                return makeResult((gpio_get_level(static_cast<gpio_num_t>(line.gpio)) != 0) != line.activeLow);
        if (!line.isExpanderPin()) return makeError<bool>(Error::Invalid);
        IoExpander *chip = expander(line.expander);
        if (chip == nullptr) return makeError<bool>(Error::NotExist);
        auto [high, err] = chip->level(line.pin, timeoutMs);
        if (err.isError()) return makeError<bool>(err);
        return makeResult(high != line.activeLow);
}

BMDS_NAMESPACE_END
