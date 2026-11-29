// SPDX-License-Identifier: GPL-3.0-or-later
#include "i2c_bus.h"

#include "board.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

namespace knomi::hw {

namespace {

constexpr const char* kTag = "i2c";
constexpr uint32_t kBusHz = 400000;
constexpr int kTransferTimeoutMs = 50;

i2c_master_bus_handle_t g_bus = nullptr;
bool g_tried = false;
SemaphoreHandle_t g_lock = nullptr;

// Guards creation only; transfers on one bus are serialized by the driver.
SemaphoreHandle_t lock() {
    static StaticSemaphore_t storage;
    if (!g_lock) g_lock = xSemaphoreCreateMutexStatic(&storage);
    return g_lock;
}

}  // namespace

i2c_master_bus_handle_t i2c_bus() {
    // Boot-time callers run from one task; the lock covers the rare two-task race.
    xSemaphoreTake(lock(), portMAX_DELAY);
    if (!g_bus && !g_tried) {
        g_tried = true;
        i2c_master_bus_config_t cfg = {};
        cfg.i2c_port = -1;  // any free controller
        cfg.sda_io_num = static_cast<gpio_num_t>(BOARD_I2C_SDA);
        cfg.scl_io_num = static_cast<gpio_num_t>(BOARD_I2C_SCL);
        cfg.clk_source = I2C_CLK_SRC_DEFAULT;
        cfg.glitch_ignore_cnt = 7;
        cfg.flags.enable_internal_pullup = true;  // weak; the board's own pull-ups dominate
        const esp_err_t err = i2c_new_master_bus(&cfg, &g_bus);
        if (err != ESP_OK) {
            ESP_LOGE(kTag, "bus create failed: %s", esp_err_to_name(err));
            g_bus = nullptr;
        } else {
            ESP_LOGI(kTag, "bus up: SDA %d SCL %d, %u Hz", BOARD_I2C_SDA, BOARD_I2C_SCL,
                     static_cast<unsigned>(kBusHz));
        }
    }
    i2c_master_bus_handle_t bus = g_bus;
    xSemaphoreGive(lock());
    return bus;
}

i2c_master_dev_handle_t i2c_bus_add_device(uint8_t addr) {
    i2c_master_bus_handle_t bus = i2c_bus();
    if (!bus) return nullptr;
    i2c_device_config_t dev_cfg = {};
    dev_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dev_cfg.device_address = addr;
    dev_cfg.scl_speed_hz = kBusHz;
    i2c_master_dev_handle_t dev = nullptr;
    const esp_err_t err = i2c_master_bus_add_device(bus, &dev_cfg, &dev);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "add device 0x%02x failed: %s", addr, esp_err_to_name(err));
        return nullptr;
    }
    return dev;
}

bool i2c_bus_probe(uint8_t addr) {
    i2c_master_bus_handle_t bus = i2c_bus();
    return bus && i2c_master_probe(bus, addr, kTransferTimeoutMs) == ESP_OK;
}

esp_err_t i2c_read_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t* out, size_t len) {
    return i2c_master_transmit_receive(dev, &reg, 1, out, len, kTransferTimeoutMs);
}

esp_err_t i2c_write_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t value) {
    const uint8_t buf[2] = {reg, value};
    return i2c_master_transmit(dev, buf, sizeof buf, kTransferTimeoutMs);
}

}  // namespace knomi::hw
