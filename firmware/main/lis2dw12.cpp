// SPDX-License-Identifier: GPL-3.0-or-later
//
// Register facts, from the LIS2DW12 datasheet (ST DS12294): WHO_AM_I (0x0F) = 0x44; CTRL1
// (0x20) ODR[7:4] and MODE[3:2], ODR 0101 = 100 Hz, MODE 01 = high performance; CTRL2
// (0x21) BDU bit 3, IF_ADD_INC bit 2, SOFT_RESET bit 6; CTRL6 (0x25) FS[5:4]; STATUS (0x27)
// DRDY bit 0; OUT_X_L (0x28) onward is six data bytes, X, Y, Z, low byte first. The I2C
// address is 0x19 with SA0 high, 0x18 with SA0 low.
#include "lis2dw12.h"

#include <mutex>

#include <atomic>
#include <cstring>

#include "board.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "i2c_bus.h"

namespace knomi::hw {

namespace {

constexpr const char* kTag = "lis2dw12";

constexpr uint8_t kRegWhoAmI = 0x0F;
constexpr uint8_t kRegCtrl1 = 0x20;
constexpr uint8_t kRegCtrl2 = 0x21;
constexpr uint8_t kRegCtrl6 = 0x25;
constexpr uint8_t kRegStatus = 0x27;
constexpr uint8_t kWhoAmIValue = 0x44;
constexpr uint8_t kCtrl1Odr100HzHighPerf = 0x54;
constexpr uint8_t kCtrl2SoftReset = 0x40;
constexpr uint8_t kCtrl2BduAddInc = 0x0C;
constexpr uint8_t kStatusDrdy = 0x01;

constexpr int kSamplePeriodMs = 10;
constexpr int kMaxConsecutiveErrors = 50;

i2c_master_dev_handle_t g_dev = nullptr;
AccelRange g_range = AccelRange::G2;
bool g_running = false;

// Mapping words and the latest sample are shared with other tasks. A seqlock keeps the
// reading consistent without blocking the sampler.
std::atomic<int> g_axis_x{0}, g_axis_y{1};
std::atomic<float> g_sign_x{1.0f}, g_sign_y{1.0f};
std::atomic<uint32_t> g_seq_lock{0};  // odd while a write is in progress
AccelReading g_latest;

void publish(const AccelReading& r) {
    g_seq_lock.fetch_add(1, std::memory_order_acq_rel);
    g_latest = r;
    g_seq_lock.fetch_add(1, std::memory_order_acq_rel);
}

AxisMap current_map() {
    AxisMap m;
    m.axis_x = g_axis_x.load();
    m.axis_y = g_axis_y.load();
    m.sign_x = g_sign_x.load();
    m.sign_y = g_sign_y.load();
    return m;
}

std::mutex g_peak_mu;
AccelPeaks g_peaks;

void widen(float v, float* lo, float* hi) {
    if (v < *lo) *lo = v;
    if (v > *hi) *hi = v;
}

void record_peaks(const AccelReading& r) {
    std::lock_guard<std::mutex> l(g_peak_mu);
    for (int i = 0; i < 3; i++) widen(r.raw_g[i], &g_peaks.raw_min[i], &g_peaks.raw_max[i]);
    widen(r.horizontal_g, &g_peaks.h_min, &g_peaks.h_max);
    widen(r.vertical_g, &g_peaks.v_min, &g_peaks.v_max);
    g_peaks.samples++;
}

void sampling_task(void*) {
    AccelFilter filter;
    int64_t last_us = esp_timer_get_time();
    uint32_t seq = 0;
    int errors = 0;
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(kSamplePeriodMs));
        uint8_t buf[7];  // STATUS then OUT_X_L..OUT_Z_H, one transaction
        const esp_err_t err = i2c_read_reg(g_dev, kRegStatus, buf, sizeof buf);
        if (err != ESP_OK) {
            if (++errors == 1 || errors % kMaxConsecutiveErrors == 0)
                ESP_LOGW(kTag, "read failed (%d in a row): %s", errors, esp_err_to_name(err));
            continue;
        }
        if (errors) ESP_LOGI(kTag, "reads recovered after %d failures", errors);
        errors = 0;
        if (!(buf[0] & kStatusDrdy)) continue;

        AccelReading r;
        decode_lis2dw12(buf + 1, g_range, r.raw_g);
        const int64_t now = esp_timer_get_time();
        const float dt = static_cast<float>(now - last_us) / 1e6f;
        last_us = now;
        const Accel2 a = filter.update(r.raw_g, current_map(), dt);
        r.horizontal_g = a.x;
        r.vertical_g = a.y;
        r.t_us = now;
        r.seq = ++seq;
        publish(r);
        record_peaks(r);
    }
}

}  // namespace

bool lis2dw12_start(AccelRange range) {
    if (g_running) return true;
    constexpr uint8_t kAddrs[] = {BOARD_LIS2DW_ADDR, 0x18};
    for (uint8_t addr : kAddrs) {
        if (!i2c_bus_probe(addr)) {
            ESP_LOGW(kTag, "no ACK at 0x%02x", addr);
            continue;
        }
        i2c_master_dev_handle_t dev = i2c_bus_add_device(addr);
        if (!dev) continue;
        uint8_t who = 0;
        const esp_err_t err = i2c_read_reg(dev, kRegWhoAmI, &who, 1);
        ESP_LOGI(kTag, "0x%02x WHO_AM_I = 0x%02x (%s), expected 0x%02x", addr, who,
                 esp_err_to_name(err), kWhoAmIValue);
        if (err == ESP_OK && who == kWhoAmIValue) {
            g_dev = dev;
            break;
        }
        i2c_master_bus_rm_device(dev);
    }
    if (!g_dev) {
        ESP_LOGE(kTag, "accelerometer not found; faces will see no motion");
        return false;
    }

    g_range = range;
    bool ok = i2c_write_reg(g_dev, kRegCtrl2, kCtrl2SoftReset) == ESP_OK;
    vTaskDelay(pdMS_TO_TICKS(5));
    ok = ok && i2c_write_reg(g_dev, kRegCtrl2, kCtrl2BduAddInc) == ESP_OK;
    ok = ok && i2c_write_reg(g_dev, kRegCtrl6, static_cast<uint8_t>(static_cast<int>(range) << 4)) == ESP_OK;
    ok = ok && i2c_write_reg(g_dev, kRegCtrl1, kCtrl1Odr100HzHighPerf) == ESP_OK;
    if (!ok) {
        ESP_LOGE(kTag, "configuration writes failed");
        i2c_master_bus_rm_device(g_dev);
        g_dev = nullptr;
        return false;
    }
    uint8_t c1 = 0, c6 = 0;
    i2c_read_reg(g_dev, kRegCtrl1, &c1, 1);
    i2c_read_reg(g_dev, kRegCtrl6, &c6, 1);
    ESP_LOGI(kTag, "configured: CTRL1 0x%02x CTRL6 0x%02x, +-%.0f g, 100 Hz", c1, c6,
             full_scale_g(range));

    if (xTaskCreate(sampling_task, "accel", 3072, nullptr, 5, nullptr) != pdPASS) {
        ESP_LOGE(kTag, "sampling task create failed");
        return false;
    }
    g_running = true;
    return true;
}

bool lis2dw12_running() { return g_running; }

AccelPeaks lis2dw12_take_peaks() {
    std::lock_guard<std::mutex> l(g_peak_mu);
    const AccelPeaks out = g_peaks;
    g_peaks = AccelPeaks{};
    return out;
}

bool lis2dw12_latest(AccelReading* out) {
    for (int tries = 0; tries < 4; ++tries) {
        const uint32_t before = g_seq_lock.load(std::memory_order_acquire);
        if (before & 1) continue;
        AccelReading copy = g_latest;
        if (g_seq_lock.load(std::memory_order_acquire) == before) {
            if (copy.seq == 0) return false;
            *out = copy;
            return true;
        }
    }
    return false;
}

void lis2dw12_set_mapping(const AxisMap& map) {
    g_axis_x = map.axis_x;
    g_axis_y = map.axis_y;
    g_sign_x = map.sign_x;
    g_sign_y = map.sign_y;
}

}  // namespace knomi::hw
