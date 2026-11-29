// SPDX-License-Identifier: GPL-3.0-or-later
//
// The board's one I2C master bus (SDA/SCL from board.h, 400 kHz). The accelerometer and the
// touch controller share it; each adds itself as a device.
#pragma once

#include "driver/i2c_master.h"

namespace knomi::hw {

// Creates the bus on first use. Returns nullptr (and logs) if it cannot be created; every
// caller must treat that as "sensor absent".
i2c_master_bus_handle_t i2c_bus();

// Adds a 7-bit-address device at the bus speed. Null on failure.
i2c_master_dev_handle_t i2c_bus_add_device(uint8_t addr);

// True when something ACKs at addr. Used before committing to a driver.
bool i2c_bus_probe(uint8_t addr);

// Register helpers. The transfer timeout is short so a wedged sensor cannot hold a task.
esp_err_t i2c_read_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t* out, size_t len);
esp_err_t i2c_write_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t value);

}  // namespace knomi::hw
