// SPDX-License-Identifier: GPL-3.0-or-later
#include "boot_guard.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "boot_policy.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "net.h"
#include "nvs.h"

namespace knomi::hw {

namespace {

constexpr const char* kTag = "boot_guard";
constexpr const char* kNvsNs = "knomi";
constexpr const char* kKeyPending = "bg_pending";
constexpr const char* kKeyFails = "bg_fails";
constexpr const char* kKeyPrev = "bg_prev";
constexpr const char* kKeyStreak = "bg_streak";
constexpr const char* kKeyPlanned = "bg_planned";
constexpr size_t kLabelLen = 17;  // partition labels are at most 16 characters

std::mutex g_mu;  // guards g_state, g_guard and g_prev
GuardState g_guard;
char g_prev[kLabelLen] = {};
bool g_safe_mode = false;
std::atomic<bool> g_traffic{false};
bool g_moonraker_seen = false;  // main loop only

ResetKind classify(esp_reset_reason_t r, bool planned_flag) {
    switch (r) {
        case ESP_RST_SW:
            return planned_flag ? ResetKind::Planned : ResetKind::Other;
        case ESP_RST_PANIC:
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT:
        case ESP_RST_BROWNOUT:
        case ESP_RST_CPU_LOCKUP:
            return ResetKind::Crash;
        default:
            return ResetKind::Other;
    }
}

void read_state(nvs_handle_t h, GuardState* s, char* prev) {
    uint8_t pending = 0;
    nvs_get_u8(h, kKeyPending, &pending);
    s->pending = pending != 0;
    nvs_get_u8(h, kKeyFails, &s->fails);
    nvs_get_u8(h, kKeyStreak, &s->streak);
    size_t n = kLabelLen;
    if (nvs_get_str(h, kKeyPrev, prev, &n) != ESP_OK) prev[0] = 0;
}

bool write_state(const GuardState& s, const char* prev) {
    nvs_handle_t h;
    if (nvs_open(kNvsNs, NVS_READWRITE, &h) != ESP_OK) return false;
    bool ok = nvs_set_u8(h, kKeyPending, s.pending ? 1 : 0) == ESP_OK &&
              nvs_set_u8(h, kKeyFails, s.fails) == ESP_OK && nvs_set_u8(h, kKeyStreak, s.streak) == ESP_OK;
    if (ok && prev) ok = nvs_set_str(h, kKeyPrev, prev) == ESP_OK;
    ok = ok && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    if (!ok) ESP_LOGE(kTag, "could not store the boot guard state");
    return ok;
}

}  // namespace

void boot_guard_early() {
    nvs_handle_t h;
    if (nvs_open(kNvsNs, NVS_READWRITE, &h) != ESP_OK) {
        ESP_LOGE(kTag, "NVS unavailable; the boot guard is off for this boot");
        return;
    }
    GuardState s;
    char prev[kLabelLen] = {};
    read_state(h, &s, prev);
    uint8_t planned = 0;
    nvs_get_u8(h, kKeyPlanned, &planned);
    if (planned) {
        nvs_erase_key(h, kKeyPlanned);
        nvs_commit(h);
    }
    nvs_close(h);

    const esp_reset_reason_t reason = esp_reset_reason();
    const ResetKind kind = classify(reason, planned != 0);
    const esp_partition_t* run = esp_ota_get_running_partition();
    const esp_partition_t* back =
        prev[0] ? esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_ANY, prev) : nullptr;
    const BootDecision d = decide_boot(s, kind, back && back != run);
    ESP_LOGW(kTag, "reset reason %d (%s), pending %d, %u unplanned boots, %u crash boots in a row", reason,
             kind == ResetKind::Planned ? "planned" : (kind == ResetKind::Crash ? "crash" : "other"), d.next.pending,
             d.next.fails, d.next.streak);

    GuardState next = d.next;
    bool safe = d.safe_mode;
    if (d.roll_back) {
        write_state(next, nullptr);
        if (esp_ota_set_boot_partition(back) == ESP_OK) {
            ESP_LOGE(kTag, "image failed %u boots; rolling back to %s", kMaxPendingBoots, prev);
            boot_guard_restart(100);
        }
        ESP_LOGE(kTag, "rollback to %s failed; starting in safe mode", prev);
        next.streak = kSafeModeCrashes;
        safe = true;
    }
    if (next.pending != s.pending || next.fails != s.fails || next.streak != s.streak) write_state(next, nullptr);

    std::lock_guard<std::mutex> l(g_mu);
    g_guard = next;
    std::memcpy(g_prev, prev, sizeof g_prev);
    g_safe_mode = safe;
    if (safe) ESP_LOGE(kTag, "safe mode: network and update page only");
}

bool boot_guard_safe_mode() {
    std::lock_guard<std::mutex> l(g_mu);
    return g_safe_mode;
}

bool boot_guard_select(const esp_partition_t* target) {
    const esp_partition_t* run = esp_ota_get_running_partition();
    if (!run || !target) return false;
    GuardState before;
    char before_prev[kLabelLen];
    {
        std::lock_guard<std::mutex> l(g_mu);
        before = g_guard;
        std::memcpy(before_prev, g_prev, sizeof before_prev);
    }
    GuardState armed;
    armed.pending = true;
    if (!write_state(armed, run->label)) return false;
    if (esp_ota_set_boot_partition(target) != ESP_OK) {
        ESP_LOGE(kTag, "could not select %s; disarming", target->label);
        write_state(before, before_prev);
        return false;
    }
    std::lock_guard<std::mutex> l(g_mu);
    g_guard = armed;
    std::snprintf(g_prev, sizeof g_prev, "%s", run->label);
    return true;
}

void boot_guard_restart(uint32_t delay_ms) {
    nvs_handle_t h;
    if (nvs_open(kNvsNs, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, kKeyPlanned, 1);
        nvs_commit(h);
        nvs_close(h);
    }
    vTaskDelay(pdMS_TO_TICKS(delay_ms));
    esp_restart();
}

void boot_guard_note_traffic() { g_traffic = true; }

void boot_guard_tick(bool moonraker_connected) {
    g_moonraker_seen = g_moonraker_seen || moonraker_connected;
    GuardState s;
    {
        std::lock_guard<std::mutex> l(g_mu);
        s = g_guard;
    }
    if (!s.pending && s.streak == 0) return;
    const float uptime_s = esp_timer_get_time() / 1e6f;
    GuardState next = s;
    if (s.pending) {
        if (!should_confirm(uptime_s, !net_sta_ip().empty(), g_traffic || g_moonraker_seen)) return;
        next.pending = false;
        next.fails = 0;
        ESP_LOGI(kTag, "image confirmed after %.0f s", uptime_s);
    } else {
        if (uptime_s < kCleanRunS) return;
        next.streak = 0;
        ESP_LOGI(kTag, "clean run; crash streak cleared");
    }
    // Written once: a failed write is not retried every frame.
    write_state(next, nullptr);
    std::lock_guard<std::mutex> l(g_mu);
    g_guard = next;
}

std::string boot_guard_state() {
    std::lock_guard<std::mutex> l(g_mu);
    char b[48];
    if (g_safe_mode) std::snprintf(b, sizeof b, "safe mode (%u crash boots)", g_guard.streak);
    else if (g_guard.pending) std::snprintf(b, sizeof b, "pending (%u unplanned boots)", g_guard.fails);
    else if (g_guard.streak) std::snprintf(b, sizeof b, "confirmed (%u crash boots in a row)", g_guard.streak);
    else std::snprintf(b, sizeof b, "confirmed");
    return b;
}

}  // namespace knomi::hw
