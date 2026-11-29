// SPDX-License-Identifier: GPL-3.0-or-later
#include "boot_guard.h"

#include <cstdio>
#include <cstring>

#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"

namespace knomi::hw {

namespace {

constexpr const char* kTag = "boot_guard";
constexpr const char* kNvsNs = "knomi";
constexpr int kMaxCrashBoots = 3;

char g_state[40] = "confirmed";

bool crash_reset(esp_reset_reason_t r) {
    return r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT ||
           r == ESP_RST_BROWNOUT;
}

}  // namespace

void boot_guard_early() {
    nvs_handle_t h;
    if (nvs_open(kNvsNs, NVS_READWRITE, &h) != ESP_OK) return;
    uint8_t pending = 0, fails = 0;
    nvs_get_u8(h, "bg_pending", &pending);
    nvs_get_u8(h, "bg_fails", &fails);
    if (!pending) {
        nvs_close(h);
        return;
    }
    const esp_reset_reason_t reason = esp_reset_reason();
    if (crash_reset(reason)) fails++;
    nvs_set_u8(h, "bg_fails", fails);
    snprintf(g_state, sizeof g_state, "pending (%u crash boots)", fails);
    ESP_LOGW(kTag, "new image pending; reset reason %d, %u crash boots", reason, fails);

    if (fails >= kMaxCrashBoots) {
        char prev[17] = {};
        size_t n = sizeof prev;
        const esp_partition_t* back = nullptr;
        if (nvs_get_str(h, "bg_prev", prev, &n) == ESP_OK)
            back = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_ANY, prev);
        nvs_set_u8(h, "bg_pending", 0);
        nvs_set_u8(h, "bg_fails", 0);
        nvs_commit(h);
        nvs_close(h);
        if (back && esp_ota_set_boot_partition(back) == ESP_OK) {
            ESP_LOGE(kTag, "image crashed %u times; rolling back to %s", fails, prev);
            vTaskDelay(pdMS_TO_TICKS(100));
            esp_restart();
        }
        ESP_LOGE(kTag, "image crashed %u times but no previous slot to return to", fails);
        return;
    }
    nvs_commit(h);
    nvs_close(h);
}

void boot_guard_arm() {
    const esp_partition_t* run = esp_ota_get_running_partition();
    nvs_handle_t h;
    if (!run || nvs_open(kNvsNs, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_str(h, "bg_prev", run->label);
    nvs_set_u8(h, "bg_pending", 1);
    nvs_set_u8(h, "bg_fails", 0);
    nvs_commit(h);
    nvs_close(h);
}

void boot_guard_confirm() {
    nvs_handle_t h;
    if (nvs_open(kNvsNs, NVS_READWRITE, &h) != ESP_OK) return;
    uint8_t pending = 0;
    nvs_get_u8(h, "bg_pending", &pending);
    if (pending) {
        nvs_set_u8(h, "bg_pending", 0);
        nvs_set_u8(h, "bg_fails", 0);
        nvs_commit(h);
        ESP_LOGI(kTag, "image confirmed");
    }
    nvs_close(h);
    snprintf(g_state, sizeof g_state, "confirmed");
}

const char* boot_guard_state() { return g_state; }

}  // namespace knomi::hw
