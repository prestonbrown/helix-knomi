// SPDX-License-Identifier: GPL-3.0-or-later
//
// Register facts for the CST816S (Hynitron datasheet, and the Waveshare/BTT sample drivers
// that target this part): touch frame at 0x01..0x06 (gesture, finger count, X/Y 12-bit with
// an event flag in the top bits of 0x03); ChipID at 0xA7 (0xB4 = CST816S, 0xB5 = CST816T);
// ProjID 0xA8; FwVersion 0xA9; DisAutoSleep at 0xFE (write 1 to keep the chip awake). The
// I2C address is 0x15. After roughly two seconds untouched the chip sleeps and stops
// answering until it is touched or reset.
#include "cst816s.h"

#include "board.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "i2c_bus.h"

namespace knomi::hw {

namespace {

constexpr const char* kTag = "cst816s";

constexpr uint8_t kAddr = 0x15;
constexpr uint8_t kRegFrame = 0x01;
constexpr uint8_t kRegChipId = 0xA7;
constexpr uint8_t kRegProjId = 0xA8;
constexpr uint8_t kRegFwVersion = 0xA9;
constexpr uint8_t kRegDisAutoSleep = 0xFE;
constexpr int kPollMs = 20;

i2c_master_dev_handle_t g_dev = nullptr;
bool g_present = false;

uint32_t now_ms() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

void pulse_reset() {
    gpio_config_t io = {};
    io.pin_bit_mask = 1ULL << BOARD_TOUCH_RST;
    io.mode = GPIO_MODE_OUTPUT;
    gpio_config(&io);
    gpio_set_level(static_cast<gpio_num_t>(BOARD_TOUCH_RST), 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(static_cast<gpio_num_t>(BOARD_TOUCH_RST), 1);
    vTaskDelay(pdMS_TO_TICKS(60));  // the chip needs time before it answers
}

// Last good frame and the display transform, for the LVGL read callback.
TouchConfig g_cfg;
TouchFrame g_last;

void lvgl_read(lv_indev_t*, lv_indev_data_t* data) {
    TouchFrame f;
    if (cst816s_read(&f) && f.down) {
        int x = f.x, y = f.y;
        if (g_cfg.swap_xy) {
            const int t = x;
            x = y;
            y = t;
        }
        if (g_cfg.invert_x) x = BOARD_LCD_SIZE - 1 - x;
        if (g_cfg.invert_y) y = BOARD_LCD_SIZE - 1 - y;
        g_last.x = x;
        g_last.y = y;
        data->state = LV_INDEV_STATE_PRESSED;
    } else {
        data->state = LV_INDEV_STATE_RELEASED;
    }
    data->point.x = g_last.x;
    data->point.y = g_last.y;
}

}  // namespace

bool cst816s_init() {
    if (g_present) return true;
    pulse_reset();
    if (!i2c_bus_probe(kAddr)) {
        ESP_LOGE(kTag, "no ACK at 0x%02x after reset; touch unavailable", kAddr);
        return false;
    }
    if (!g_dev) g_dev = i2c_bus_add_device(kAddr);
    if (!g_dev) return false;

    uint8_t id = 0, proj = 0, fw = 0;
    const esp_err_t err = i2c_read_reg(g_dev, kRegChipId, &id, 1);
    i2c_read_reg(g_dev, kRegProjId, &proj, 1);
    i2c_read_reg(g_dev, kRegFwVersion, &fw, 1);
    ESP_LOGI(kTag, "chip ID 0x%02x (%s), project 0x%02x, firmware 0x%02x; 0xB4 is CST816S, "
                   "0xB5 is CST816T",
             id, esp_err_to_name(err), proj, fw);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "chip ID read failed; touch unavailable");
        return false;
    }
    if (i2c_write_reg(g_dev, kRegDisAutoSleep, 0x01) != ESP_OK)
        ESP_LOGW(kTag, "could not disable auto-sleep; touch may stop answering when idle");
    g_present = true;
    return true;
}

bool cst816s_present() { return g_present; }

bool cst816s_read(TouchFrame* out) {
    if (!g_present) return false;
    uint8_t raw[6];
    if (i2c_read_reg(g_dev, kRegFrame, raw, sizeof raw) != ESP_OK) return false;
    *out = parse_cst816s(raw);
    return true;
}

lv_indev_t* cst816s_register_lvgl(const TouchConfig& cfg) {
    if (!g_present && !cst816s_init()) return nullptr;
    g_cfg = cfg;
    lv_indev_t* indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, lvgl_read);
    return indev;
}

bool cst816s_long_press_at_boot(uint32_t hold_ms, uint32_t window_ms) {
    if (!cst816s_init()) return false;
    LongPressTracker tracker(hold_ms);
    const uint32_t start = now_ms();
    while (now_ms() - start < window_ms) {
        TouchFrame f;
        // A failed read counts as no finger: the hold must be unbroken evidence.
        const bool down = cst816s_read(&f) && f.down;
        if (tracker.update(down, now_ms())) {
            ESP_LOGW(kTag, "screen held for %u ms at boot: recovery gesture", static_cast<unsigned>(hold_ms));
            return true;
        }
        vTaskDelay(pdMS_TO_TICKS(kPollMs));
    }
    return false;
}

}  // namespace knomi::hw
