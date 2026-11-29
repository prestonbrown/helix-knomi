// SPDX-License-Identifier: GPL-3.0-or-later
#include "draw_profile.h"

#include <algorithm>
#include <cstdio>

#include "esp_timer.h"
#include "src/core/lv_obj_class_private.h"

namespace knomi::hw {

namespace {

constexpr int kBuckets = 8;  // one per FaceState
constexpr int kSlots = 48;  // child index; the root itself is the last slot

struct Slot {
    uint64_t us = 0;
    const char* cls = "";
};
Slot g_cost[kBuckets][kSlots];
int g_bucket = 0;
int64_t g_begin = 0;

void on_draw(lv_event_t* e) {
    const int64_t now = esp_timer_get_time();
    if (lv_event_get_code(e) == LV_EVENT_DRAW_MAIN_BEGIN) {
        g_begin = now;
        return;
    }
    const int slot = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    Slot& s = g_cost[g_bucket][slot];
    s.us += now - g_begin;
    const lv_obj_class_t* c = lv_obj_get_class(lv_event_get_current_target_obj(e));
    s.cls = c && c->name ? c->name : "?";
}

void hook(lv_obj_t* o, int slot) {
    lv_obj_add_event_cb(o, on_draw, LV_EVENT_DRAW_MAIN_BEGIN, reinterpret_cast<void*>(static_cast<intptr_t>(slot)));
    lv_obj_add_event_cb(o, on_draw, LV_EVENT_DRAW_MAIN_END, reinterpret_cast<void*>(static_cast<intptr_t>(slot)));
}

}  // namespace

void draw_profile_attach(lv_obj_t* root) {
    hook(root, kSlots - 1);
    const int n = static_cast<int>(lv_obj_get_child_count(root));
    for (int i = 0; i < n && i < kSlots - 1; i++) hook(lv_obj_get_child(root, i), i);
}

void draw_profile_bucket(int bucket) { g_bucket = bucket < kBuckets ? bucket : kBuckets - 1; }

std::string draw_profile_top(int bucket, uint64_t frames, int count) {
    int idx[kSlots];
    for (int i = 0; i < kSlots; i++) idx[i] = i;
    const Slot* row = g_cost[bucket];
    std::sort(idx, idx + kSlots, [&](int a, int b) { return row[a].us > row[b].us; });
    std::string out;
    const double n = frames ? static_cast<double>(frames) : 1.0;
    for (int k = 0; k < count && row[idx[k]].us > 0; k++) {
        char buf[48];
        snprintf(buf, sizeof buf, " %d:%s %.1f", idx[k], row[idx[k]].cls, row[idx[k]].us / n / 1000.0);
        out += buf;
    }
    return out;
}

}  // namespace knomi::hw
