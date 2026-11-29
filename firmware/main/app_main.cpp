// SPDX-License-Identifier: GPL-3.0-or-later
//
// Probe build: proves the image boots from BTT's bootloader, drives the panel, joins WiFi
// and can replace itself over the air. It runs the simulator's tour on the real screen,
// with the address and frame rate along the bottom, and reports over serial and /status.
#include <ctime>
#include <string>

#include "cst816s.h"
#include "display.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "face.h"
#include "face_state.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lis2dw12.h"
#include "moonraker/latest_slot.h"
#include "moonraker_ws.h"
#include "net.h"
#include "nvs_flash.h"
#include "scenario.h"
#include "settings_store.h"

LV_FONT_DECLARE(font_bold_14);

using namespace knomi;

namespace {
constexpr const char* kTag = "app";

// Sensor bring-up for integration to switch on: only probes the accelerometer and the touch
// controller and logs what they report. Both fail soft, so nothing here can stop the boot.
constexpr bool kProbeSensors = false;

void probe_sensors() {
    const bool accel = hw::lis2dw12_start();
    const bool touch = hw::cst816s_init();
    ESP_LOGI(kTag, "sensors: accelerometer %s, touch %s", accel ? "ok" : "absent",
             touch ? "ok" : "absent");
}
}

extern "C" void app_main() {
    const esp_partition_t* run = esp_ota_get_running_partition();
    ESP_LOGI(kTag, "helix-knomi probe starting from %s", run ? run->label : "?");

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(kTag, "NVS unreadable (%s); erasing it", esp_err_to_name(err));
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

#ifdef KNOMI_SELF_OTA_TEST
    // Bootloader proof without a network: from app0, copy this image into the other slot
    // through the OTA API, select it and restart. Booting from app1 shows the bootloader
    // honors otadata written by this IDF.
    if (run && run->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_0) {
        const esp_partition_t* next = esp_ota_get_next_update_partition(nullptr);
        esp_ota_handle_t h;
        static uint8_t buf[4096];
        ESP_ERROR_CHECK(esp_ota_begin(next, OTA_SIZE_UNKNOWN, &h));
        for (size_t off = 0; off < run->size; off += sizeof buf) {
            ESP_ERROR_CHECK(esp_partition_read(run, off, buf, sizeof buf));
            ESP_ERROR_CHECK(esp_ota_write(h, buf, sizeof buf));
        }
        ESP_ERROR_CHECK(esp_ota_end(h));
        ESP_ERROR_CHECK(esp_ota_set_boot_partition(next));
        ESP_LOGI(kTag, "self-OTA test: copied into %s, restarting", next->label);
        vTaskDelay(pdMS_TO_TICKS(200));
        esp_restart();
    }
    ESP_LOGI(kTag, "self-OTA test: running from %s", run ? run->label : "?");
#endif

    // Network before anything that could fail on this board: the update page must come up
    // even if the panel code is wrong.
    const Settings stored = hw::settings_load();
    ESP_LOGI(kTag, "settings: %s", to_json(stored).c_str());
    hw::net_start();
    if (!hw::display_init()) {
        ESP_LOGE(kTag, "no display; staying up for the update page");
        for (;;) vTaskDelay(pdMS_TO_TICKS(1000));
    }

    if (kProbeSensors) probe_sensors();

    auto face = make_comet_face();
    face->build(lv_screen_active());

    lv_obj_t* info = lv_label_create(lv_layer_top());
    lv_obj_set_style_text_font(info, &font_bold_14, 0);
    lv_obj_set_style_text_color(info, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_color(info, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(info, 170, 0);
    lv_obj_set_style_pad_hor(info, 6, 0);
    lv_obj_align(info, LV_ALIGN_BOTTOM_MID, 0, -12);

    FaceStateConfig cfg;
    cfg.done_hold_s = 5.0f;
    FaceStateMachine machine(cfg);

#ifdef KNOMI_MOONRAKER_HOST
    // Live data instead of the tour. The callbacks run on the websocket task, so they only
    // drop the value into a slot; this loop takes it.
    static LatestSlot<PrinterSnapshot> live;
    static hw::MoonrakerWs mr(
        KNOMI_MOONRAKER_HOST, 7125, [](const PrinterSnapshot& s) { live.set(s); },
        [](const std::optional<Palette>&) {});
    mr.start();
    PrinterSnapshot latest;
#endif

    const int64_t start = esp_timer_get_time();
    int64_t last = start, last_log = start;
    for (;;) {
        const int64_t now_us = esp_timer_get_time();
        const float t = (now_us - start) / 1e6f;
        const float dt = (now_us - last) / 1e6f;
        last = now_us;

        FaceModel m;
        m.now_s = t;
#ifdef KNOMI_MOONRAKER_HOST
        live.take(latest);
        m.snap = latest;
#else
        m.snap = sim::tour(t);
#endif
        m.state = machine.update(m.snap, t);
        m.state_age_s = t - machine.state_since_s();
        face->tick(m, dt);

        char line[64];
        snprintf(line, sizeof line, "%s  %.0f fps", hw::net_status().c_str(), hw::display_fps());
        lv_label_set_text(info, line);

        const uint32_t wait = lv_timer_handler();
        if (now_us - last_log > 5000000) {
            last_log = now_us;
            ESP_LOGI(kTag, "state %s, %s", to_string(m.state), line);
        }
        vTaskDelay(pdMS_TO_TICKS(wait < 5 ? 5 : (wait > 30 ? 30 : wait)));
    }
}
