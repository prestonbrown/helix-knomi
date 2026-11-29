// SPDX-License-Identifier: GPL-3.0-or-later
#include "display.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <initializer_list>

#include "board.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_lcd_gc9a01.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

namespace knomi::hw {

namespace {

constexpr const char* kTag = "display";

// Display setup failures must not reboot the unit: the update page is already up and has to
// stay reachable, so a failed step logs and abandons the display instead.
#define DISPLAY_TRY(expr)                                                        \
    do {                                                                         \
        const esp_err_t err_ = (expr);                                           \
        if (err_ != ESP_OK) {                                                    \
            ESP_LOGE(kTag, "%s failed: %s", #expr, esp_err_to_name(err_));       \
            return nullptr;                                                      \
        }                                                                        \
    } while (0)
constexpr int kSize = BOARD_LCD_SIZE;
constexpr int kBufLines = 40;

esp_lcd_panel_handle_t g_panel = nullptr;
volatile uint32_t g_frames = 0;
float g_fps = 0.0f;
FrameTotals g_totals;
int64_t g_refr_start = 0, g_wait_start = 0;
uint64_t g_refr_px = 0;
int64_t g_fps_window_start = 0;
uint32_t g_fps_window_frames = 0;
// A copy of every flushed pixel in LVGL's coordinates and byte order, for /screenshot: the
// panel itself cannot be read back.
uint8_t* g_shadow = nullptr;
// A whole-frame copy of the shadow, taken between frames on request so a capture never mixes
// two frames.
uint8_t* g_capture = nullptr;
std::atomic<bool> g_capture_wanted{false};
SemaphoreHandle_t g_capture_done = nullptr;

bool on_color_done(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t*, void* user) {
    lv_display_flush_ready(static_cast<lv_display_t*>(user));
    return false;
}

void on_refr_event(lv_event_t* e) {
    const int64_t now = esp_timer_get_time();
    switch (lv_event_get_code(e)) {
        case LV_EVENT_REFR_START:
            g_refr_start = now;
            g_refr_px = 0;
            break;
        case LV_EVENT_REFR_READY:
            if (g_refr_px > 0) {
                g_totals.frames++;
                g_totals.refr_us += now - g_refr_start;
                g_totals.px += g_refr_px;
            }
            break;
        case LV_EVENT_FLUSH_WAIT_START: g_wait_start = now; break;
        case LV_EVENT_FLUSH_WAIT_FINISH: g_totals.wait_us += now - g_wait_start; break;
        default: break;
    }
}

void flush(lv_display_t* disp, const lv_area_t* area, uint8_t* px) {
    const int64_t t0 = esp_timer_get_time();
    esp_lcd_panel_draw_bitmap(g_panel, area->x1, area->y1, area->x2 + 1, area->y2 + 1, px);
    if (g_shadow) {
        const int w = (area->x2 - area->x1 + 1) * 2;
        for (int y = area->y1; y <= area->y2; y++)
            std::memcpy(g_shadow + (y * kSize + area->x1) * 2, px + (y - area->y1) * w, w);
    }
    g_refr_px += lv_area_get_size(area);
    g_totals.flush_us += esp_timer_get_time() - t0;
    if (lv_display_flush_is_last(disp)) {
        if (g_capture_wanted.exchange(false)) {
            std::memcpy(g_capture, g_shadow, kSize * kSize * 2);
            xSemaphoreGive(g_capture_done);
        }
        g_frames = g_frames + 1;
        const int64_t now = esp_timer_get_time();
        if (g_fps_window_start == 0) g_fps_window_start = now;
        g_fps_window_frames++;
        if (now - g_fps_window_start >= 1000000) {
            g_fps = g_fps_window_frames * 1e6f / static_cast<float>(now - g_fps_window_start);
            g_fps_window_frames = 0;
            g_fps_window_start = now;
        }
    }
}

uint32_t tick_ms() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

esp_err_t backlight_init() {
    ledc_timer_config_t t = {};
    t.speed_mode = LEDC_LOW_SPEED_MODE;
    t.duty_resolution = LEDC_TIMER_10_BIT;
    t.timer_num = LEDC_TIMER_0;
    t.freq_hz = 5000;
    t.clk_cfg = LEDC_AUTO_CLK;
    esp_err_t err = ledc_timer_config(&t);
    if (err != ESP_OK) return err;
    ledc_channel_config_t c = {};
    c.gpio_num = BOARD_LCD_BL;
    c.speed_mode = LEDC_LOW_SPEED_MODE;
    c.channel = LEDC_CHANNEL_0;
    c.timer_sel = LEDC_TIMER_0;
    c.duty = 0;  // dark until the boot logo fades in
    return ledc_channel_config(&c);
}

// The HelixScreen logo centered on black, drawn straight to the panel before LVGL starts.
// Embedded from assets/boot/boot_logo_150.rgb565 (scripts/make-boot-logo.py), already in
// the panel's byte order.
extern const uint8_t kLogoStart[] asm("_binary_boot_logo_150_rgb565_start");
extern const uint8_t kLogoEnd[] asm("_binary_boot_logo_150_rgb565_end");
constexpr int kLogoSize = 150;

void boot_logo() {
    constexpr int kRows = 10;
    // Queued transfers read their buffer later, so nothing here is reused while one may be
    // pending: the black rows share a buffer that is never written, and the logo goes out in
    // slices of one copy of the whole image (each slice within the bus's transfer limit).
    uint8_t* black = static_cast<uint8_t*>(heap_caps_calloc(kSize * kRows, 2, MALLOC_CAP_DMA));
    const size_t logo_bytes = static_cast<size_t>(kLogoSize) * kLogoSize * 2;
    uint8_t* logo = static_cast<uint8_t*>(heap_caps_malloc(logo_bytes, MALLOC_CAP_DMA));
    if (black) {
        for (int y = 0; y < kSize; y += kRows) esp_lcd_panel_draw_bitmap(g_panel, 0, y, kSize, y + kRows, black);
    }
    if (logo && static_cast<size_t>(kLogoEnd - kLogoStart) == logo_bytes) {
        std::memcpy(logo, kLogoStart, logo_bytes);
        const int x0 = (kSize - kLogoSize) / 2;
        for (int y = 0; y < kLogoSize; y += kRows) {
            const int rows = std::min(kRows, kLogoSize - y);
            esp_lcd_panel_draw_bitmap(g_panel, x0, x0 + y, x0 + kLogoSize, x0 + y + rows, logo + y * kLogoSize * 2);
        }
    }
    vTaskDelay(pdMS_TO_TICKS(60));  // every queued transfer has finished before the buffers go
    heap_caps_free(black);
    heap_caps_free(logo);
}

}  // namespace

float display_fps() { return g_fps; }

bool display_capture() {
    if (!g_shadow || !g_capture) return false;
    xSemaphoreTake(g_capture_done, 0);
    g_capture_wanted = true;
    // A screen with nothing animating flushes nothing; it is not changing, so copy it as is.
    if (xSemaphoreTake(g_capture_done, pdMS_TO_TICKS(250)) != pdTRUE && g_capture_wanted.exchange(false))
        std::memcpy(g_capture, g_shadow, kSize * kSize * 2);
    return true;
}

bool display_capture_row(int y, uint8_t* rgb) {
    if (!g_capture || y < 0 || y >= kSize) return false;
    const uint8_t* src = g_capture + y * kSize * 2;
    for (int x = 0; x < kSize; x++) {
        const uint16_t c = static_cast<uint16_t>((src[2 * x] << 8) | src[2 * x + 1]);
        rgb[3 * x + 0] = static_cast<uint8_t>(((c >> 11) & 0x1F) * 255 / 31);
        rgb[3 * x + 1] = static_cast<uint8_t>(((c >> 5) & 0x3F) * 255 / 63);
        rgb[3 * x + 2] = static_cast<uint8_t>((c & 0x1F) * 255 / 31);
    }
    return true;
}

int display_size() { return kSize; }

FrameTotals display_totals() { return g_totals; }

void display_fade(int from_percent, int to_percent, int ms) {
    constexpr int kStepMs = 10;
    const int steps = std::max(1, ms / kStepMs);
    for (int i = 1; i <= steps; i++) {
        // Eased in time, between the same duties display_set_brightness uses at either end.
        const float t = static_cast<float>(i) / steps;
        const float e = t * t * (3.0f - 2.0f * t);
        const float pct = from_percent + (to_percent - from_percent) * e;
        const float duty = pct * 1023.0f / 100.0f;
        ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, static_cast<uint32_t>(duty));
        ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
        vTaskDelay(pdMS_TO_TICKS(kStepMs));
    }
    display_set_brightness(to_percent);
}

void display_set_brightness(int percent) {
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, static_cast<uint32_t>(percent * 1023 / 100));
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

lv_display_t* display_init() {
    DISPLAY_TRY(backlight_init());

    spi_bus_config_t bus = {};
    bus.mosi_io_num = BOARD_LCD_MOSI;
    bus.miso_io_num = -1;
    bus.sclk_io_num = BOARD_LCD_SCLK;
    bus.quadwp_io_num = -1;
    bus.quadhd_io_num = -1;
    bus.max_transfer_sz = kSize * kBufLines * 2;
    DISPLAY_TRY(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));

    lv_init();
    lv_tick_set_cb(tick_ms);
    lv_display_t* disp = lv_display_create(kSize, kSize);

    esp_lcd_panel_io_handle_t io = nullptr;
    esp_lcd_panel_io_spi_config_t io_cfg = {};
    io_cfg.dc_gpio_num = BOARD_LCD_DC;
    io_cfg.cs_gpio_num = BOARD_LCD_CS;
    io_cfg.pclk_hz = BOARD_LCD_SPI_HZ;
    io_cfg.lcd_cmd_bits = 8;
    io_cfg.lcd_param_bits = 8;
    io_cfg.spi_mode = 0;
    io_cfg.trans_queue_depth = 10;
    io_cfg.on_color_trans_done = on_color_done;
    io_cfg.user_ctx = disp;
    DISPLAY_TRY(esp_lcd_new_panel_io_spi(static_cast<esp_lcd_spi_bus_handle_t>(SPI2_HOST), &io_cfg, &io));

    esp_lcd_panel_dev_config_t panel_cfg = {};
    panel_cfg.reset_gpio_num = BOARD_LCD_RST;
    panel_cfg.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_BGR;
    panel_cfg.bits_per_pixel = 16;
    DISPLAY_TRY(esp_lcd_new_panel_gc9a01(io, &panel_cfg, &g_panel));
    DISPLAY_TRY(esp_lcd_panel_reset(g_panel));
    DISPLAY_TRY(esp_lcd_panel_init(g_panel));
    DISPLAY_TRY(esp_lcd_panel_invert_color(g_panel, true));
    DISPLAY_TRY(esp_lcd_panel_mirror(g_panel, true, false));
    DISPLAY_TRY(esp_lcd_panel_disp_on_off(g_panel, true));

    // The logo's transfer-done callbacks mark an LVGL flush ready that never started, which
    // is harmless before any buffers exist.
    boot_logo();
    ESP_LOGI(kTag, "panel up, logo shown");
    display_fade(0, 100, 700);
    vTaskDelay(pdMS_TO_TICKS(900));
    display_fade(100, 0, 350);

    const size_t buf_bytes = kSize * kBufLines * 2;
    void* b1 = heap_caps_malloc(buf_bytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    void* b2 = heap_caps_malloc(buf_bytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!b1 || !b2) {
        ESP_LOGE(kTag, "no DMA memory for draw buffers");
        return nullptr;
    }
    // The panel takes big-endian RGB565 over SPI; rendering in that order needs no swap pass.
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565_SWAPPED);
    lv_display_set_buffers(disp, b1, b2, buf_bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(disp, flush);
    g_shadow = static_cast<uint8_t*>(heap_caps_calloc(kSize * kSize, 2, MALLOC_CAP_SPIRAM));
    g_capture = static_cast<uint8_t*>(heap_caps_calloc(kSize * kSize, 2, MALLOC_CAP_SPIRAM));
    g_capture_done = xSemaphoreCreateBinary();
    for (lv_event_code_t c : {LV_EVENT_REFR_START, LV_EVENT_REFR_READY, LV_EVENT_FLUSH_WAIT_START,
                              LV_EVENT_FLUSH_WAIT_FINISH})
        lv_display_add_event_cb(disp, on_refr_event, c, nullptr);
    return disp;
}

}  // namespace knomi::hw
