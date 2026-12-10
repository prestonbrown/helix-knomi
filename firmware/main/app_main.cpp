// SPDX-License-Identifier: GPL-3.0-or-later
//
// helix-knomi: boots the network and the update page first, then the panel, then shows the
// printer that settings name. With no printer configured it says so and points at the
// settings page; the host "demo" plays the simulator's tour instead of live data.
#include <cstring>
#include <ctime>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "board.h"
#include "boot_guard.h"
#include "diagnostics.h"
#include "display.h"
#include "draw_profile.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "face.h"
#include "face_state.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "cst816s.h"
#include "discovery.h"
#include "lis2dw12.h"
#include "palette_store.h"
#include "menu.h"
#include "moonraker/latest_slot.h"
#include "moonraker_ws.h"
#include "net.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "scenario.h"
#include "screensaver.h"
#include "sensor_codec.h"
#include "settings_store.h"
#include "setup_qr.h"
#include "toast.h"
#include "updater.h"

using namespace knomi;

namespace {

constexpr const char* kTag = "app";
constexpr const char* kNvsNs = "knomi";
constexpr const char* kDemoHost = "demo";

// The last palette HelixScreen published, kept so a reboot while HelixScreen is off still
// shows its colors.

bool same_palette(const std::optional<Palette>& a, const std::optional<Palette>& b) {
    if (a.has_value() != b.has_value()) return false;
    return !a || std::memcmp(&*a, &*b, sizeof(Palette)) == 0;
}

// Host, port, face, screensaver and the done hold are fixed at boot; changing any of them
// restarts the unit. Brightness, colors and the time zone apply live.
bool needs_restart(const Settings& a, const Settings& b) {
    return a.mr_host != b.mr_host || a.mr_port != b.mr_port || a.face != b.face || a.done_hold_min != b.done_hold_min;
}

// The second line of the "No printer" screen when none is configured: the network to join
// while the setup access point is up, else the address of the settings page.
std::string setup_hint() {
    if (hw::net_ap_mode()) return "Join WiFi " + hw::net_ap_name();
    const std::string ip = hw::net_sta_ip();
    return ip.empty() ? "Connecting to WiFi" : "Open " + ip + "/settings";
}

// The last touch sample, for LVGL's pointer device (the main loop does the reading).
TouchFrame g_touch;
bool g_touch_held_over = false;

// Raw controller coordinates into the panel's frame, per board.h. The same frame feeds the
// gesture tracker and LVGL, so swipes and taps agree.
void to_screen(TouchFrame* f) {
#if BOARD_TOUCH_SWAP_XY
    std::swap(f->x, f->y);
#endif
#if BOARD_TOUCH_INVERT_X
    f->x = BOARD_LCD_SIZE - 1 - f->x;
#endif
#if BOARD_TOUCH_INVERT_Y
    f->y = BOARD_LCD_SIZE - 1 - f->y;
#endif
    (void)f;
}

// With a pointer device, LVGL would let a swipe drag anything scrollable, the screen included.
void pin_in_place(lv_obj_t* o) {
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) pin_in_place(lv_obj_get_child(o, i));
}

void read_touch(lv_indev_t*, lv_indev_data_t* data) {
    // With no finger down the controller reports 4095,4095; LVGL keeps the last real point.
    static lv_point_t last = {0, 0};
    if (g_touch.down && g_touch.x < BOARD_LCD_SIZE && g_touch.y < BOARD_LCD_SIZE) last = {g_touch.x, g_touch.y};
    data->point = last;
    if (g_touch_held_over && !g_touch.down) g_touch_held_over = false;
    data->state = g_touch.down && !g_touch_held_over ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

bool save_setting(const std::function<void(Settings&)>& change) {
    const bool ok = hw::settings_update([&](Settings& s) {
        change(s);
        return true;
    });
    if (!ok) ESP_LOGE(kTag, "could not store a setting");
    return ok;
}

// The on-screen menu's view of settings and discovery. A change is saved first and mirrored
// into `applied` only once stored, so the settings poll never sees a mismatch that would
// trigger an automatic restart; printer and face changes schedule a planned restart instead.
class DeviceMenuHost final : public MenuHost {
public:
    DeviceMenuHost(Settings* applied, Face* face, int64_t* restart_at_us)
        : applied_(applied), face_(face), restart_at_us_(restart_at_us) {}

    std::string printer_host() override { return applied_->mr_host; }
    std::string face() override { return applied_->face; }
    std::string saver() override { return applied_->saver; }
    std::string eyes_look() override { return applied_->eyes_look; }
    int brightness() override { return applied_->brightness; }

    std::vector<MenuPrinter> printers(bool* scanning) override {
        const hw::DiscoveryState st = hw::discovery_state();
        *scanning = st.scanning;
        std::vector<MenuPrinter> out;
        for (const hw::Printer& p : st.printers) out.push_back({p.name, p.host, p.port});
        return out;
    }
    void rescan() override { hw::discovery_request(); }

    bool set_printer(const MenuPrinter& p) override {
        if (!save_setting([&](Settings& s) {
                s.mr_host = p.host;
                s.mr_port = p.port;
            }))
            return false;
        applied_->mr_host = p.host;
        applied_->mr_port = p.port;
        restart_soon();
        return true;
    }
    bool set_face(const std::string& f) override {
        if (!save_setting([&](Settings& s) { s.face = f; })) return false;
        applied_->face = f;
        restart_soon();
        return true;
    }
    void set_saver(const std::string& n) override {
        if (Screensaver* saver = face_->screensaver()) saver->select(n);
        remember_saver(n);
    }
    void set_eyes_look(const std::string& look) override {
        if (Screensaver* saver = face_->screensaver()) saver->set_eyes_look(look);
        if (save_setting([&](Settings& s) { s.eyes_look = look; })) applied_->eyes_look = look;
    }
    void set_brightness(int pct) override {
        hw::display_set_brightness(pct);
        if (save_setting([&](Settings& s) { s.brightness = pct; })) applied_->brightness = pct;
    }

    void remember_saver(const std::string& n) {
        if (save_setting([&](Settings& s) { s.saver = n; })) applied_->saver = n;
    }

private:
    // Long enough for the "Restarting" page to draw.
    void restart_soon() { *restart_at_us_ = esp_timer_get_time() + 1200 * 1000; }

    Settings* applied_;
    Face* face_;
    int64_t* restart_at_us_;
};

void apply_tz(const std::string& tz) {
    setenv("TZ", tz.c_str(), 1);
    tzset();
}

// Local wall clock once SNTP has set the time.
void fill_clock(FaceModel& m) {
    timeval tv;
    gettimeofday(&tv, nullptr);
    if (tv.tv_sec < 1700000000) return;  // not synced yet
    tm local;
    localtime_r(&tv.tv_sec, &local);
    char b[8];
    strftime(b, sizeof b, "%H:%M", &local);
    m.clock_text = b;
    m.clock_s = local.tm_hour * 3600.0f + local.tm_min * 60.0f + local.tm_sec + tv.tv_usec / 1e6f;
}

void init_nvs() {
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        // An NVS that fails to initialize cannot be read, so nothing in it can be kept: the
        // boot guard's state, the WiFi credentials and the settings all go.
        ESP_LOGE(kTag, "NVS unreadable (%s); ERASING IT. Boot guard state, WiFi credentials and settings "
                       "are lost; the unit will open its setup access point.",
                 esp_err_to_name(err));
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    if (err != ESP_OK) hw::boot_guard_nvs_failed();
    ESP_ERROR_CHECK(err);
}

constexpr int64_t kFramePeriodUs = 16000;  // the loop's pace: up to ~60 frames a second
constexpr uint32_t kUiStack = 16384;
constexpr UBaseType_t kUiPriority = 5;

// Frame profile, one bucket per state, shown at the end of /status.
constexpr int kStates = static_cast<int>(FaceState::Idle) + 1;

struct Bucket {
    int64_t wall_us = 0, tick_us = 0, sleep_us = 0;
    uint64_t loops = 0;
    hw::FrameTotals frames;
};
Bucket g_buckets[kStates];

void add_frames(hw::FrameTotals& into, const hw::FrameTotals& now, const hw::FrameTotals& before) {
    into.frames += now.frames - before.frames;
    into.refr_us += now.refr_us - before.refr_us;
    into.wait_us += now.wait_us - before.wait_us;
    into.flush_us += now.flush_us - before.flush_us;
    into.px += now.px - before.px;
}

std::string profile_report(const char* face) {
    std::string out = "\nface  state       fps  frame_ms render  wait flush  kpx/f tick_ms sleep_ms\n";
    for (int st = 0; st < kStates; st++) {
        const Bucket& b = g_buckets[st];
        if (b.wall_us < 500000) continue;
        const double n = b.frames.frames ? static_cast<double>(b.frames.frames) : 1.0;
        const double loops = b.loops ? static_cast<double>(b.loops) : 1.0;
        const double refr = b.frames.refr_us / n / 1000.0, wait = b.frames.wait_us / n / 1000.0;
        const double flush = b.frames.flush_us / n / 1000.0;
        char line[160];
        snprintf(line, sizeof line, "%-5s %-10s %5.1f %8.1f %6.1f %5.1f %5.1f %6.1f %7.1f %8.1f\n", face,
                 to_string(static_cast<FaceState>(st)), b.frames.frames * 1e6 / static_cast<double>(b.wall_us), refr,
                 refr - wait - flush, wait, flush, b.frames.px / n / 1000.0, b.tick_us / loops / 1000.0,
                 b.sleep_us / loops / 1000.0);
        out += line;
        out += "   " + hw::draw_profile_top(st, b.frames.frames, 7) + "\n";
    }
    return out;
}

void ui_main(void* arg);

// Several crash boots in a row: WiFi and the update page only, with no display, Moonraker,
// settings, updater checks, discovery, SNTP or captive DNS. The tick clears the crash streak
// after a clean run, so the next power cycle tries a normal boot again.
[[noreturn]] void run_safe_mode() {
    ESP_LOGE(kTag, "safe mode; install an update or restart from the web page to leave it");
    for (;;) {
        hw::boot_guard_tick();
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

}  // namespace

extern "C" void app_main() {
    hw::log_capture_start();
    const esp_partition_t* run = esp_ota_get_running_partition();
    ESP_LOGI(kTag, "helix-knomi starting from %s", run ? run->label : "?");
    init_nvs();
    hw::boot_guard_early();

    // Network before anything that could fail on this board: the update page must come up
    // even if the panel code is wrong.
    const bool safe = hw::boot_guard_safe_mode();
    hw::net_start(safe);
    if (safe) run_safe_mode();

    Settings applied = hw::settings_load();
    ESP_LOGI(kTag, "settings: %s", to_json(applied).c_str());
    apply_tz(applied.tz);
    hw::updater_start();
    hw::discovery_start();
    esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    esp_netif_sntp_init(&sntp);

    // LVGL and the faces run on core 1, away from WiFi and the HTTP server on core 0. That
    // task is the one the task watchdog watches; this one returns.
    static Settings boot_settings;
    boot_settings = applied;
    xTaskCreatePinnedToCore(ui_main, "ui", kUiStack, &boot_settings, kUiPriority, nullptr, 1);
}

namespace {

void ui_main(void* arg) {
    Settings& applied = *static_cast<Settings*>(arg);
    // The task watchdog (CONFIG_ESP_TASK_WDT_TIMEOUT_S) resets a startup or main loop that
    // stops making progress, which the boot guard then counts.
    esp_task_wdt_add(nullptr);
    if (!hw::display_init()) {
        ESP_LOGE(kTag, "no display; staying up for the update page");
        esp_task_wdt_delete(nullptr);
        vTaskDelete(nullptr);
    }

    const bool accel = hw::lis2dw12_start();
    ESP_LOGI(kTag, "accelerometer %s", accel ? "running" : "absent");

    auto face = applied.face == "slosh" ? make_slosh_face() : make_comet_face();
    SaverConfig saver_cfg;
    saver_cfg.name = applied.saver;
    saver_cfg.eyes_look = applied.eyes_look;
    face->set_screensaver(saver_cfg);
    face->build(lv_screen_active());
    hw::draw_profile_attach(lv_screen_active());

    // Touch is for a printer at rest only: on the idle clock a swipe picks the screensaver,
    // and a long press there or on the no-printer screen opens the settings menu. Nothing
    // responds to touch while the printer is busy.
    const bool touch = hw::cst816s_init();
    ESP_LOGI(kTag, "touch %s", touch ? "running" : "absent");
    Toast toast;
    toast.build(lv_layer_top());
    GestureTracker gestures;
    int64_t restart_at_us = 0;
    DeviceMenuHost menu_host(&applied, face.get(), &restart_at_us);
    Menu menu;
    menu.build(lv_layer_top());
    if (touch) {
        pin_in_place(lv_screen_active());
        lv_indev_t* indev = lv_indev_create();
        lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
        lv_indev_set_read_cb(indev, read_touch);
    }
    const char* face_name = applied.face == "slosh" ? "slosh" : "comet";

    FaceStateConfig cfg;
    cfg.done_hold_s = applied.done_hold_min * 60.0f;
    FaceStateMachine machine(cfg);

    const bool demo = applied.mr_host == kDemoHost;
    const bool live = !demo && !applied.mr_host.empty();

    // Callbacks run on the websocket task; they only drop values into slots this loop takes.
    static LatestSlot<PrinterSnapshot> snap_slot;
    static LatestSlot<std::optional<Palette>> palette_slot;
    static LatestSlot<std::string> host_tz_slot;
    static hw::MoonrakerWs* mr = nullptr;
    if (live) {
        mr = new hw::MoonrakerWs(
            applied.mr_host, applied.mr_port, [](const PrinterSnapshot& s) { snap_slot.set(s); },
            [](const std::optional<Palette>& p, const std::string& tz) {
                palette_slot.set(p);
                host_tz_slot.set(tz);
            });
        mr->start();
    }

    std::optional<Palette> helix_palette = hw::load_palette();
    std::string host_tz, live_tz = applied.tz;
    PrinterSnapshot latest;
    latest.host = applied.mr_host.empty() ? setup_hint() : applied.mr_host;

    bool faded_in = false;
    SetupGuide guide;
    const int64_t start = esp_timer_get_time();
    int64_t last = start, last_log = start, last_settings = start, last_report = start;
    for (;;) {
        const int64_t now_us = esp_timer_get_time();
        const float t = (now_us - start) / 1e6f;
        const float dt = (now_us - last) / 1e6f;
        last = now_us;

        esp_task_wdt_reset();
        hw::boot_guard_tick();

        if (now_us - last_settings > 1000000) {
            last_settings = now_us;
            const Settings cur = hw::settings_current();
            if (needs_restart(cur, applied)) {
                ESP_LOGI(kTag, "a boot-time setting changed; restarting");
                hw::boot_guard_restart(300, hw::Restart::Automatic);
            }
            if (cur.brightness != applied.brightness) hw::display_set_brightness(cur.brightness);

            applied.brightness = cur.brightness;
            applied.tz = cur.tz;
            // The screensaver changes live, from the web page as well as from a swipe.
            if (cur.saver != applied.saver) {
                if (Screensaver* saver = face->screensaver()) saver->select(cur.saver);
                applied.saver = cur.saver;
            }
            if (cur.eyes_look != applied.eyes_look) {
                if (Screensaver* saver = face->screensaver()) saver->set_eyes_look(cur.eyes_look);
                applied.eyes_look = cur.eyes_look;
            }
            applied.colors = cur.colors;
            if (applied.mr_host.empty()) latest.host = setup_hint();
            // A code to scan whenever setup is the next step: the setup network while it is up,
            // else the settings page when no printer is set.
            const std::string ap = hw::net_ap_mode() ? hw::net_ap_name() : "";
            guide = setup_guide(ap, ap.empty() && applied.mr_host.empty() ? hw::net_sta_ip() : "",
                                hw::net_ap_clients() > 0);
        }

        FaceModel m;
        m.now_s = t;
        if (demo) {
            m.snap = sim::tour(t);
        } else {
            if (live) {
                snap_slot.take(latest);
                if (latest.host.empty()) latest.host = applied.mr_host;
            }
            m.snap = latest;
        }

        hw::updater_set_printer_busy(m.snap.job == JobState::Printing || m.snap.job == JobState::Paused);

        std::optional<Palette> incoming;
        if (palette_slot.take(incoming) && !same_palette(incoming, helix_palette)) {
            helix_palette = incoming;
            hw::save_palette(helix_palette);
            ESP_LOGI(kTag, "HelixScreen palette %s", helix_palette ? "received" : "cleared");
        }
        if (applied.colors == "helixscreen" && helix_palette) m.palette = *helix_palette;

        // A time zone from HelixScreen fills in only while none has been set here (the
        // default is UTC0); the phone's or the settings page's always wins.
        if (host_tz_slot.take(host_tz)) ESP_LOGI(kTag, "HelixScreen host time zone '%s'", host_tz.c_str());
        const std::string& want_tz = applied.tz == "UTC0" && !host_tz.empty() ? host_tz : applied.tz;
        if (want_tz != live_tz) {
            live_tz = want_tz;
            apply_tz(live_tz);
        }

        fill_clock(m);
        m.setup = guide;
        m.state = machine.update(m.snap, t);
        m.state_age_s = t - machine.state_since_s();
        hw::draw_profile_bucket(static_cast<int>(m.state));
        const hw::FrameTotals frames_before = hw::display_totals();

        hw::AccelReading a;
        if (accel && hw::lis2dw12_latest(&a)) {
            m.accel_x = a.horizontal_g;
            m.accel_y = a.vertical_g;
        }
        face->tick(m, dt);

        TouchFrame tf;
        if (touch && hw::cst816s_read(&tf)) {
            to_screen(&tf);
            g_touch = tf;
            const Gesture g = gestures.update(tf, static_cast<uint32_t>(now_us / 1000));
            Screensaver* saver = face->screensaver();
            const bool calm = m.state == FaceState::Idle || m.state == FaceState::Offline;
            if (g == Gesture::LongPress && calm && !menu.is_open()) {
                ESP_LOGI(kTag, "long press: menu");
                g_touch_held_over = true;  // the finger that opened it must lift before a tap counts
                menu.open(&menu_host);
            } else if ((g == Gesture::SwipeLeft || g == Gesture::SwipeRight) && m.state == FaceState::Idle &&
                       saver && !menu.is_open()) {
                saver->step(g == Gesture::SwipeLeft ? 1 : -1);
                saver->set_auto_rotate(false);
                const char* name = saver->current_name();
                const std::string chosen = name ? name : "rotate";
                toast.show(saver_title(chosen));
                ESP_LOGI(kTag, "swipe %s: screensaver %s", g == Gesture::SwipeLeft ? "left" : "right", chosen.c_str());
                menu_host.remember_saver(chosen);
            }
        }
        // The menu is for a printer at rest: anything starting closes it.
        if (menu.is_open() && m.state != FaceState::Idle && m.state != FaceState::Offline) menu.close();
        menu.set_palette(m.palette);
        menu.tick(dt, g_touch.down);
        if (restart_at_us && now_us >= restart_at_us) hw::boot_guard_restart(0, hw::Restart::Planned);
        toast.tick(dt);

        const int64_t ticked = esp_timer_get_time();
        lv_timer_handler();
        if (!faded_in) {
            faded_in = true;
            hw::display_fade(0, applied.brightness, 400);  // the face's first frame is drawn
        }
        if (now_us - last_log > 10000000) {
            last_log = now_us;
            ESP_LOGI(kTag, "state %s, %s, %.0f fps", to_string(m.state), hw::net_status().c_str(),
                     hw::display_fps());
        }
        if (now_us - last_report > 1000000) {
            last_report = now_us;
            const char* source = m.snap.from_helixscreen ? "HelixScreen (companion status) and Moonraker" : "Moonraker";
            hw::net_set_report(std::string("printer    ") + source + "\n" + profile_report(face_name));
        }
        // The faces animate every frame, so pace the loop to the frame period rather than to
        // LVGL's next timer. One tick at least, so lower-priority tasks on this core still run.
        const int64_t handled = esp_timer_get_time();
        const int64_t left_us = kFramePeriodUs - (handled - now_us);
        vTaskDelay(left_us > 1000 ? pdMS_TO_TICKS(left_us / 1000) : 1);
        const int64_t slept = esp_timer_get_time();

        Bucket& b = g_buckets[static_cast<int>(m.state)];
        b.loops++;
        b.wall_us += slept - now_us;
        b.tick_us += ticked - now_us;
        b.sleep_us += slept - handled;
        add_frames(b.frames, hw::display_totals(), frames_before);
    }
}

}  // namespace
