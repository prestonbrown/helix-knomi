// SPDX-License-Identifier: GPL-3.0-or-later
#include "boot_guard.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "boot_policy.h"
#include "esp_app_desc.h"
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
constexpr const char* kKeyAutoBoots = "bg_auto";
constexpr const char* kKeyPrev = "bg_prev";
constexpr const char* kKeyStreak = "bg_streak";
constexpr const char* kKeyPlanned = "bg_planned";
// app_main's copy of the last HelixScreen palette: a cache HelixScreen sends again, so it is
// what goes when NVS has no room for the guard's state.
constexpr const char* kKeyPaletteCache = "pal";
constexpr uint8_t kMarkPlanned = 1;
constexpr uint8_t kMarkAutomatic = 2;
constexpr size_t kLabelLen = 17;  // partition labels are at most 16 characters

// Guards every read-modify-write of the guard state, in RAM and in NVS together.
std::mutex g_mu;
GuardState g_guard;
char g_prev[kLabelLen] = {};
bool g_safe_mode = false;
float g_retry_at_s = 0.0f;  // a tick whose write failed waits until then
std::atomic<bool> g_served{false};

ResetKind classify(esp_reset_reason_t r, uint8_t mark) {
    switch (r) {
        case ESP_RST_SW:
            if (mark == kMarkPlanned) return ResetKind::Planned;
            if (mark == kMarkAutomatic) return ResetKind::Automatic;
            return ResetKind::Other;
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

const char* kind_name(ResetKind k) {
    switch (k) {
        case ResetKind::Planned: return "planned";
        case ResetKind::Automatic: return "automatic";
        case ResetKind::Crash: return "crash";
        case ResetKind::Other: return "other";
    }
    return "?";
}

// Returns true when NVS held the guard's state at all.
bool read_state(nvs_handle_t h, GuardState* s, char* prev) {
    uint8_t pending = 0;
    const bool have = nvs_get_u8(h, kKeyPending, &pending) == ESP_OK;
    s->pending = pending != 0;
    nvs_get_u8(h, kKeyFails, &s->fails);
    nvs_get_u8(h, kKeyAutoBoots, &s->auto_boots);
    nvs_get_u8(h, kKeyStreak, &s->streak);
    size_t n = kLabelLen;
    if (nvs_get_str(h, kKeyPrev, prev, &n) != ESP_OK) prev[0] = 0;
    return have;
}

bool write_state_once(const GuardState& s, const char* prev) {
    nvs_handle_t h;
    if (nvs_open(kNvsNs, NVS_READWRITE, &h) != ESP_OK) return false;
    bool ok = nvs_set_u8(h, kKeyPending, s.pending ? 1 : 0) == ESP_OK && nvs_set_u8(h, kKeyFails, s.fails) == ESP_OK &&
              nvs_set_u8(h, kKeyAutoBoots, s.auto_boots) == ESP_OK && nvs_set_u8(h, kKeyStreak, s.streak) == ESP_OK;
    if (ok && prev) ok = nvs_set_str(h, kKeyPrev, prev) == ESP_OK;
    ok = ok && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return ok;
}

// Stores the state, dropping the palette cache to make room when NVS is full.
bool write_state(const GuardState& s, const char* prev) {
    if (write_state_once(s, prev)) return true;
    nvs_handle_t h;
    if (nvs_open(kNvsNs, NVS_READWRITE, &h) == ESP_OK) {
        const bool dropped = nvs_erase_key(h, kKeyPaletteCache) == ESP_OK && nvs_commit(h) == ESP_OK;
        nvs_close(h);
        if (dropped && write_state_once(s, prev)) {
            ESP_LOGW(kTag, "NVS was full; dropped the cached palette to store the boot guard state");
            return true;
        }
    }
    ESP_LOGE(kTag, "could not store the boot guard state");
    return false;
}

bool same(const GuardState& a, const GuardState& b) {
    return a.pending == b.pending && a.fails == b.fails && a.auto_boots == b.auto_boots && a.streak == b.streak;
}

// The other OTA slot, when it holds an app image.
const esp_partition_t* other_image(const esp_partition_t* run) {
    const esp_partition_t* other = esp_ota_get_next_update_partition(nullptr);
    esp_app_desc_t desc;
    if (!other || other == run || esp_ota_get_partition_description(other, &desc) != ESP_OK) return nullptr;
    return other;
}

// BTT's stock firmware and bootloader are built with the IDF's own app rollback: its
// installer marks the new image NEW, the bootloader turns that into PENDING_VERIFY on the
// first boot and, on the next boot, ABORTED, which sends every later boot back to the other
// slot. Marking the image valid hands rollback to this guard, which adopts the image with the
// other slot as its way back.
void cancel_bootloader_rollback(const esp_partition_t* run) {
    esp_ota_img_states_t st;
    if (!run || esp_ota_get_state_partition(run, &st) != ESP_OK) return;
    if (st != ESP_OTA_IMG_NEW && st != ESP_OTA_IMG_PENDING_VERIFY) return;
    const esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
    if (err == ESP_OK) ESP_LOGW(kTag, "%s was waiting for the bootloader's verification; marked valid", run->label);
    else ESP_LOGE(kTag, "could not mark %s valid for the bootloader: %s", run->label, esp_err_to_name(err));
}

}  // namespace

void boot_guard_early() {
    cancel_bootloader_rollback(esp_ota_get_running_partition());
    nvs_handle_t h;
    if (nvs_open(kNvsNs, NVS_READWRITE, &h) != ESP_OK) {
        ESP_LOGE(kTag, "NVS unavailable; the boot guard is off for this boot");
        return;
    }
    GuardState s;
    char prev[kLabelLen] = {};
    const bool have = read_state(h, &s, prev);
    uint8_t mark = 0;
    nvs_get_u8(h, kKeyPlanned, &mark);
    if (mark) {
        nvs_erase_key(h, kKeyPlanned);
        nvs_commit(h);
    }
    nvs_close(h);

    const esp_reset_reason_t reason = esp_reset_reason();
    const esp_partition_t* run = esp_ota_get_running_partition();
    const esp_partition_t* back =
        prev[0] ? esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_ANY, prev) : nullptr;
    const esp_partition_t* other = other_image(run);

    BootInputs in;
    in.state = s;
    in.have_state = have;
    in.prev_is_running = !back || back == run;
    in.can_roll_back = back && back != run;
    in.other_valid = other != nullptr;
    in.kind = classify(reason, mark);
    BootDecision d = decide_boot(in);
    if (d.prev_is_other) {
        ESP_LOGW(kTag, "installed by another firmware; %s is the way back", other->label);
        if (!write_state(d.next, other->label)) {
            d = decide_unstored(d, in.can_roll_back);
        } else {
            std::snprintf(prev, sizeof prev, "%s", other->label);
            back = other;
        }
    } else if (!same(d.next, s) && !write_state(d.next, nullptr)) {
        d = decide_unstored(d, in.can_roll_back);
    }
    ESP_LOGW(kTag,
             "reset reason %d (%s), pending %d, %u unplanned and %u automatic boots, %u crash boots in a row",
             reason, kind_name(in.kind), d.next.pending, d.next.fails, d.next.auto_boots, d.next.streak);

    bool safe = d.safe_mode;
    if (d.roll_back) {
        if (esp_ota_set_boot_partition(back) == ESP_OK) {
            ESP_LOGE(kTag, "giving up on this image; rolling back to %s", back->label);
            boot_guard_restart(100, Restart::Planned);
        }
        ESP_LOGE(kTag, "rollback to %s failed; starting in safe mode", back->label);
        d.next = GuardState();
        d.next.streak = kSafeModeCrashes;
        write_state(d.next, nullptr);
        safe = true;
    }

    std::lock_guard<std::mutex> l(g_mu);
    g_guard = d.next;
    std::memcpy(g_prev, prev, sizeof g_prev);
    g_safe_mode = safe;
    if (safe) ESP_LOGE(kTag, "safe mode: network and update page only");
}

void boot_guard_nvs_failed() {
    const esp_partition_t* run = esp_ota_get_running_partition();
    cancel_bootloader_rollback(run);
    const esp_partition_t* other = other_image(run);
    if (other && esp_ota_set_boot_partition(other) == ESP_OK) {
        ESP_LOGE(kTag, "NVS will not start; booting %s", other->label);
        vTaskDelay(pdMS_TO_TICKS(100));
        esp_restart();
    }
    ESP_LOGE(kTag, "NVS will not start and no other image can be booted");
}

bool boot_guard_safe_mode() {
    std::lock_guard<std::mutex> l(g_mu);
    return g_safe_mode;
}

const char* boot_guard_select(const esp_partition_t* target) {
    const esp_partition_t* run = esp_ota_get_running_partition();
    if (!run || !target) return "no firmware slot to select";
    std::lock_guard<std::mutex> l(g_mu);
    GuardState armed;
    armed.pending = true;
    if (!write_state(armed, run->label)) return "the settings store (NVS) is full, so the update cannot be guarded";
    if (esp_ota_set_boot_partition(target) != ESP_OK) {
        ESP_LOGE(kTag, "could not select %s; disarming", target->label);
        write_state(g_guard, g_prev);
        return "could not select the new image";
    }
    g_guard = armed;
    std::snprintf(g_prev, sizeof g_prev, "%s", run->label);
    return nullptr;
}

void boot_guard_restart(uint32_t delay_ms, Restart kind) {
    nvs_handle_t h;
    if (nvs_open(kNvsNs, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, kKeyPlanned, kind == Restart::Planned ? kMarkPlanned : kMarkAutomatic);
        nvs_commit(h);
        nvs_close(h);
    }
    vTaskDelay(pdMS_TO_TICKS(delay_ms));
    esp_restart();
}

void boot_guard_note_page_served() { g_served = true; }

void boot_guard_tick() {
    {
        std::lock_guard<std::mutex> l(g_mu);
        if (!g_guard.pending && g_guard.streak == 0) return;
    }
    const float uptime_s = esp_timer_get_time() / 1e6f;
    const bool station = !net_sta_ip().empty();
    std::lock_guard<std::mutex> l(g_mu);
    if (uptime_s < g_retry_at_s) return;
    GuardState next = g_guard;
    if (!advance_on_tick(&next, uptime_s, station, g_served)) return;
    if (!write_state(next, nullptr)) {
        g_retry_at_s = uptime_s + kStoreRetryS;
        return;
    }
    ESP_LOGI(kTag, "%s after %.0f s", g_guard.pending ? "image confirmed" : "clean run; crash streak cleared",
             uptime_s);
    g_guard = next;
}

std::string boot_guard_state() {
    std::lock_guard<std::mutex> l(g_mu);
    char b[64];
    if (g_safe_mode) std::snprintf(b, sizeof b, "safe mode (%u crash boots)", g_guard.streak);
    else if (g_guard.pending)
        std::snprintf(b, sizeof b, "pending (%u unplanned, %u automatic boots)", g_guard.fails, g_guard.auto_boots);
    else if (g_guard.streak) std::snprintf(b, sizeof b, "confirmed (%u crash boots in a row)", g_guard.streak);
    else std::snprintf(b, sizeof b, "confirmed");
    return b;
}

}  // namespace knomi::hw
