// SPDX-License-Identifier: GPL-3.0-or-later
//
// Probe build: proves the image boots from BTT's bootloader, drives the panel, joins WiFi
// and can replace itself over the air. It runs the simulator's tour on the real screen,
// switching between the Comet and Slosh faces each lap, with the address and frame rate
// along the bottom, and reports over serial and /status (with a per-face, per-state frame
// profile).
#include <ctime>
#include <string>

#include "display.h"
#include "draw_profile.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "face.h"
#include "face_state.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "net.h"
#include "nvs_flash.h"
#include "scenario.h"

LV_FONT_DECLARE(font_bold_14);

using namespace knomi;

namespace {

constexpr const char* kTag = "app";
constexpr int kFaces = 2;
constexpr int64_t kFramePeriodUs = 16000;
constexpr int kStates = static_cast<int>(FaceState::Idle) + 1;
constexpr const char* kFaceNames[kFaces] = {"comet", "slosh"};

// Time spent in one face and state, split by where it went.
struct Bucket {
    int64_t wall_us = 0, tick_us = 0, handler_us = 0, sleep_us = 0;
    uint64_t loops = 0;
    hw::FrameTotals frames;
};
Bucket g_buckets[kFaces][kStates];

void add_frames(hw::FrameTotals& into, const hw::FrameTotals& now, const hw::FrameTotals& before) {
    into.frames += now.frames - before.frames;
    into.refr_us += now.refr_us - before.refr_us;
    into.wait_us += now.wait_us - before.wait_us;
    into.flush_us += now.flush_us - before.flush_us;
    into.px += now.px - before.px;
}

std::string profile_report() {
    std::string out = "\nface  state       fps  frame_ms render  wait flush  kpx/f tick_ms sleep_ms\n";
    for (int f = 0; f < kFaces; f++) {
        for (int st = 0; st < kStates; st++) {
            const Bucket& b = g_buckets[f][st];
            if (b.wall_us < 500000) continue;
            const double n = b.frames.frames ? static_cast<double>(b.frames.frames) : 1.0;
            const double loops = b.loops ? static_cast<double>(b.loops) : 1.0;
            const double refr = b.frames.refr_us / n / 1000.0, wait = b.frames.wait_us / n / 1000.0;
            const double flush = b.frames.flush_us / n / 1000.0;
            char line[160];
            snprintf(line, sizeof line, "%-5s %-10s %5.1f %8.1f %6.1f %5.1f %5.1f %6.1f %7.1f %8.1f\n",
                     kFaceNames[f], to_string(static_cast<FaceState>(st)),
                     b.frames.frames * 1e6 / static_cast<double>(b.wall_us), refr, refr - wait - flush, wait, flush,
                     b.frames.px / n / 1000.0, b.tick_us / loops / 1000.0, b.sleep_us / loops / 1000.0);
            out += line;
            out += "   " + hw::draw_profile_top(f * kStates + st, b.frames.frames, 7) + "\n";
        }
    }
    return out;
}

std::unique_ptr<Face> make_face(int which) { return which == 0 ? make_comet_face() : make_slosh_face(); }

constexpr uint32_t kUiStack = 16384;
constexpr UBaseType_t kUiPriority = 5;
void ui_task(void*);

}  // namespace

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
    hw::net_start();
    // LVGL lives on core 1, away from WiFi and the HTTP server on core 0.
    xTaskCreatePinnedToCore(ui_task, "ui", kUiStack, nullptr, kUiPriority, nullptr, 1);
}

namespace {

void ui_task(void*) {
    if (!hw::display_init()) {
        ESP_LOGE(kTag, "no display; staying up for the update page");
        vTaskDelete(nullptr);
    }

    int face_index = 0;
    auto face = make_face(face_index);
    face->build(lv_screen_active());
    hw::draw_profile_attach(lv_screen_active());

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

    const int64_t start = esp_timer_get_time();
    int64_t last = start, last_log = start, last_report = start;
    int lap = 0;
    for (;;) {
        const int64_t now_us = esp_timer_get_time();
        const float t = (now_us - start) / 1e6f;
        const float dt = (now_us - last) / 1e6f;
        last = now_us;

        const int this_lap = static_cast<int>(t / sim::kTourLength);
        if (this_lap != lap) {
            lap = this_lap;
            face_index = lap % kFaces;
            lv_obj_clean(lv_screen_active());
            face = make_face(face_index);
            face->build(lv_screen_active());
            hw::draw_profile_attach(lv_screen_active());
        }

        const hw::FrameTotals before = hw::display_totals();
        FaceModel m;
        m.now_s = t;
        m.snap = sim::tour(t);
        m.state = machine.update(m.snap, t);
        m.state_age_s = t - machine.state_since_s();
        hw::draw_profile_bucket(face_index * kStates + static_cast<int>(m.state));
        face->accel(sim::toolhead_ax(t), 0.0f);
        face->tick(m, dt);

        char line[64];
        snprintf(line, sizeof line, "%s  %.0f fps", hw::net_status().c_str(), hw::display_fps());
        lv_label_set_text(info, line);
        const int64_t ticked = esp_timer_get_time();

        lv_timer_handler();
        const int64_t handled = esp_timer_get_time();
        if (now_us - last_log > 5000000) {
            last_log = now_us;
            ESP_LOGI(kTag, "state %s, %s", to_string(m.state), line);
        }
        if (now_us - last_report > 1000000) {
            last_report = now_us;
            hw::net_set_report(profile_report());
        }
        // The faces animate every frame, so pace the loop to the frame period rather than to
        // LVGL's next timer. One tick at least, so lower-priority tasks on this core still run.
        const int64_t left_us = kFramePeriodUs - (esp_timer_get_time() - now_us);
        vTaskDelay(left_us > 1000 ? pdMS_TO_TICKS(left_us / 1000) : 1);
        const int64_t slept = esp_timer_get_time();

        Bucket& b = g_buckets[face_index][static_cast<int>(m.state)];
        b.loops++;
        b.wall_us += slept - now_us;
        b.tick_us += ticked - now_us;
        b.handler_us += handled - ticked;
        b.sleep_us += slept - handled;
        add_frames(b.frames, hw::display_totals(), before);
    }
}

}  // namespace
