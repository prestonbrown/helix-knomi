// SPDX-License-Identifier: GPL-3.0-or-later
//
// Desktop simulator. Interactive (SDL window, 2x zoom) or headless (renders frames to PPM
// files at a fixed frame rate, for videos and stills).
//
//   knomi-sim                                   # SDL window, looping tour
//   knomi-sim --headless --out DIR --seconds 40 # tour frames at 30 fps
//   knomi-sim --headless --out DIR --still printing --progress 0.47
//   (stills: printing heating attention done error idle offline preheat hot meshing soaking busy;
//    done shows the machine a print first, so it reaches Done)
//   --face comet|slosh picks the face (comet by default)
//   --saver NAME picks the Idle screensaver: rotate (default), fireflies, starfield, analog, orbits, eyes
//   --eyes-look L     the Eyes saver's look: nozzle (default), layers, classic, pixel, any
//   --eyes-mood M     hold one Eyes mood: neutral sideeye pleased hearts glum asleep dizzy startled cooling peek
//   --rotate-every S  seconds per screensaver in rotate mode (600 by default)
//   --frames          with --still, write every frame instead of the last one
//   --setup MODE      the setup QR code on the Offline screen: ap (join the setup network),
//                     phone (a phone has joined: open the setup page) or sta (settings page)
//   --menu PAGE       open the on-screen menu: main, printer, face, saver, eyes or brightness
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <thread>

#include "face.h"
#include "menu.h"
#include "setup_qr.h"
#include "face_state.h"
#include "lvgl.h"
#include "scenario.h"
#include "eyes.h"
#include "screensaver.h"

using namespace knomi;

namespace {

constexpr int kSize = 240;
uint16_t g_fb[kSize * kSize];
uint8_t g_mask_buf[kSize * kSize * 4];

void headless_flush(lv_display_t* d, const lv_area_t*, uint8_t*) { lv_display_flush_ready(d); }

// Black outside the 240px circle, with a one-pixel soft edge, on the top layer.
void add_round_mask() {
    lv_obj_t* c = lv_canvas_create(lv_layer_top());
    lv_canvas_set_buffer(c, g_mask_buf, kSize, kSize, LV_COLOR_FORMAT_ARGB8888);
    for (int y = 0; y < kSize; y++) {
        for (int x = 0; x < kSize; x++) {
            const float dx = x + 0.5f - kSize / 2.0f, dy = y + 0.5f - kSize / 2.0f;
            const float d = std::sqrt(dx * dx + dy * dy) - kSize / 2.0f;
            const float a = d <= -1.0f ? 0.0f : (d >= 0.0f ? 1.0f : d + 1.0f);
            uint8_t* p = &g_mask_buf[(y * kSize + x) * 4];
            p[0] = p[1] = p[2] = 0;
            p[3] = static_cast<uint8_t>(a * 255.0f);
        }
    }
    lv_obj_invalidate(c);
}

void write_ppm(const char* path) {
    FILE* f = std::fopen(path, "wb");
    if (!f) { std::perror(path); std::exit(1); }
    std::fprintf(f, "P6\n%d %d\n255\n", kSize, kSize);
    for (int i = 0; i < kSize * kSize; i++) {
        const uint16_t c = g_fb[i];
        const uint8_t rgb[3] = {static_cast<uint8_t>(((c >> 11) & 0x1F) * 255 / 31),
                                static_cast<uint8_t>(((c >> 5) & 0x3F) * 255 / 63),
                                static_cast<uint8_t>((c & 0x1F) * 255 / 31)};
        std::fwrite(rgb, 1, 3, f);
    }
    std::fclose(f);
}

// Local seconds since midnight now, so a headless run starts at the wall clock and then
// follows simulated time.
float clock_seconds() {
    const std::time_t now = std::time(nullptr);
    const std::tm* t = std::localtime(&now);
    return static_cast<float>(t->tm_hour * 3600 + t->tm_min * 60 + t->tm_sec);
}

std::string clock_text() {
    const std::time_t now = std::time(nullptr);
    char b[8];
    std::strftime(b, sizeof b, "%H:%M", std::localtime(&now));
    return b;
}

const char* arg(int argc, char** argv, const char* name, const char* def) {
    for (int i = 1; i + 1 < argc; i++) if (!std::strcmp(argv[i], name)) return argv[i + 1];
    return def;
}
bool flag(int argc, char** argv, const char* name) {
    for (int i = 1; i < argc; i++) if (!std::strcmp(argv[i], name)) return true;
    return false;
}

}  // namespace

// Stands in for the firmware's settings and discovery so the menu can be rendered.
class SimMenuHost final : public MenuHost {
public:
    std::string printer_host() override { return "192.168.1.112"; }
    std::string face() override { return "comet"; }
    std::string saver() override { return "rotate"; }
    std::string eyes_look() override { return "nozzle"; }
    int brightness() override { return 100; }
    std::vector<MenuPrinter> printers(bool* scanning) override {
        *scanning = false;
        return {{"bigtreetech-cb1", "192.168.1.112", 7125}, {"ad5m", "192.168.1.67", 7125},
                {"mainsailos", "192.168.1.163", 7125}, {"helixpi", "192.168.1.113", 7125}};
    }
    void rescan() override {}
    bool set_printer(const MenuPrinter&) override { return true; }
    bool set_face(const std::string&) override { return true; }
    void set_saver(const std::string&) override {}
    void set_eyes_look(const std::string&) override {}
    void set_brightness(int) override {}
};

int main(int argc, char** argv) {
    const bool headless = flag(argc, argv, "--headless");
    const char* out_dir = arg(argc, argv, "--out", ".");
    const float seconds = std::strtof(arg(argc, argv, "--seconds", "40"), nullptr);
    const char* still_name = arg(argc, argv, "--still", nullptr);
    const float progress = std::strtof(arg(argc, argv, "--progress", "0.47"), nullptr);
    const float fps = 30.0f;
    const bool all_frames = flag(argc, argv, "--frames");
    const char* setup_mode = arg(argc, argv, "--setup", nullptr);  // ap, phone or sta: the no-printer QR code
    const char* menu_page = arg(argc, argv, "--menu", nullptr);
    const float clock_start_s = clock_seconds();

    lv_init();
    lv_display_t* disp = nullptr;
    if (headless) {
        disp = lv_display_create(kSize, kSize);
        lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
        lv_display_set_buffers(disp, g_fb, nullptr, sizeof g_fb, LV_DISPLAY_RENDER_MODE_DIRECT);
        lv_display_set_flush_cb(disp, headless_flush);
    } else {
#ifdef KNOMI_SIM_SDL
        disp = lv_sdl_window_create(kSize, kSize);
        lv_sdl_window_set_zoom(disp, 2);
        lv_sdl_window_set_title(disp, "helix-knomi");
#else
        std::fprintf(stderr, "built without SDL; use --headless\n");
        return 2;
#endif
    }

    const char* face_name = arg(argc, argv, "--face", "comet");
    auto face = std::strcmp(face_name, "slosh") ? make_comet_face() : make_slosh_face();
    const char* saver_name = arg(argc, argv, "--saver", "rotate");
    if (!is_screensaver_name(saver_name)) {
        std::fprintf(stderr, "unknown screensaver '%s'\n", saver_name);
        return 2;
    }
    SaverConfig saver_cfg;
    saver_cfg.name = saver_name;
    saver_cfg.rotate_interval_s = std::strtof(arg(argc, argv, "--rotate-every", "600"), nullptr);
    saver_cfg.eyes_look = arg(argc, argv, "--eyes-look", "nozzle");
    saver_cfg.eyes_mood = arg(argc, argv, "--eyes-mood", "");
    if (!eyes::is_look_setting(saver_cfg.eyes_look)) {
        std::fprintf(stderr, "unknown eyes look '%s'\n", saver_cfg.eyes_look.c_str());
        return 2;
    }
    eyes::Mood mood;
    if (!saver_cfg.eyes_mood.empty() && !eyes::parse_mood(saver_cfg.eyes_mood, &mood)) {
        std::fprintf(stderr, "unknown eyes mood '%s'\n", saver_cfg.eyes_mood.c_str());
        return 2;
    }
    face->set_screensaver(saver_cfg);
    face->build(lv_screen_active());
    Menu menu;
    SimMenuHost menu_host;
    menu.build(lv_layer_top());
    if (menu_page) {
        const std::string p = menu_page;
        menu.open(&menu_host, p == "printer" ? Menu::Page::Printer : p == "face" ? Menu::Page::Face
                              : p == "saver" ? Menu::Page::Saver : p == "eyes" ? Menu::Page::EyesLook : p == "brightness" ? Menu::Page::Brightness
                                             : Menu::Page::Main);
    }
    add_round_mask();

    FaceStateConfig cfg;
    cfg.done_hold_s = 5.0f;  // the tour can't wait ten minutes
    FaceStateMachine machine(cfg);

    PrinterSnapshot frozen;
    float frozen_done_age = 0.0f;
    if (still_name && !sim::still(still_name, progress, &frozen, &frozen_done_age)) {
        std::fprintf(stderr, "unknown state '%s'\n", still_name);
        return 2;
    }

    if (still_name && frozen.job == JobState::Complete) {
        // Done follows a print: show the machine the print first.
        PrinterSnapshot printing = frozen;
        printing.job = JobState::Printing;
        machine.update(printing, 0.0f);
    }

    const float dt = 1.0f / fps;
    const int frames = still_name && !all_frames ? static_cast<int>(fps * 4.0f) : static_cast<int>(seconds * fps);
    auto wall_start = std::chrono::steady_clock::now();
    for (int i = 0; headless ? i < frames : true; i++) {
        const float t = i * dt;
        FaceModel m;
        m.now_s = t;
        m.snap = still_name ? frozen : sim::tour(t);
        m.state = machine.update(m.snap, t);
        m.state_age_s = still_name ? frozen_done_age + t : t - machine.state_since_s();
        m.clock_text = clock_text();
        m.clock_s = std::fmod(clock_start_s + t, 86400.0f);
        if (setup_mode && !std::strcmp(setup_mode, "ap")) m.setup = setup_guide("helix-knomi-d0dc", "");
        if (setup_mode && !std::strcmp(setup_mode, "sta")) m.setup = setup_guide("", "192.168.1.50");
        if (setup_mode && !std::strcmp(setup_mode, "phone")) m.setup = setup_guide("helix-knomi-d0dc", "", true);
        m.accel_x = sim::toolhead_ax(t);
        face->tick(m, dt);
        menu.tick(dt, true);

        lv_tick_inc(static_cast<uint32_t>(dt * 1000.0f));
        lv_timer_handler();
        if (headless) {
            lv_refr_now(disp);
            if (!still_name || all_frames || i == frames - 1) {
                char path[512];
                if (still_name && !all_frames) std::snprintf(path, sizeof path, "%s/%s.ppm", out_dir, still_name);
                else std::snprintf(path, sizeof path, "%s/f%05d.ppm", out_dir, i);
                write_ppm(path);
            }
        } else {
            std::this_thread::sleep_until(wall_start + std::chrono::microseconds(static_cast<long>((i + 1) * dt * 1e6)));
        }
    }
    return 0;
}
