// SPDX-License-Identifier: GPL-3.0-or-later
//
// The on-screen settings menu for boards with touch: printer, face, screensaver (and the
// Eyes saver's look) and brightness, as pages of large rows to tap. WiFi and everything with typing stay on the
// phone. The menu reads and changes settings only through MenuHost, so the simulator can
// drive it with a fake.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "lvgl.h"
#include "palette.h"

namespace knomi {

struct MenuPrinter {
    std::string name;
    std::string host;
    uint16_t port = 7125;
};

class MenuHost {
public:
    virtual ~MenuHost() = default;
    virtual std::string printer_host() = 0;  // the configured printer, empty for none
    virtual std::string face() = 0;
    virtual std::string saver() = 0;
    virtual std::string eyes_look() = 0;  // the Eyes saver's look, or "any"
    virtual int brightness() = 0;
    // What discovery has found so far; *scanning says whether it is still looking.
    virtual std::vector<MenuPrinter> printers(bool* scanning) = 0;
    virtual void rescan() = 0;
    // The printer and face are read at boot, so these two save and restart the unit. False
    // when the setting could not be stored (nothing restarts then).
    virtual bool set_printer(const MenuPrinter& p) = 0;
    virtual bool set_face(const std::string& face) = 0;
    virtual void set_saver(const std::string& saver) = 0;
    virtual void set_eyes_look(const std::string& look) = 0;
    virtual void set_brightness(int percent) = 0;
};

class Menu {
public:
    enum class Page { Main, Printer, Face, Saver, EyesLook, Brightness, Restarting, SaveFailed };

    // Builds hidden on `parent` (normally lv_layer_top()).
    void build(lv_obj_t* parent);
    void open(MenuHost* host, Page page = Page::Main);
    void close();
    bool is_open() const { return host_ != nullptr; }
    // Colors for the next page drawn: the same palette the faces use.
    void set_palette(const Palette& p) { palette_ = p; }
    // Call every frame. `touching` is whether a finger is on the screen; the menu closes
    // after kIdleCloseS without one.
    void tick(float dt, bool touching);

    static constexpr float kIdleCloseS = 20.0f;

private:
    struct Row {
        std::string label;
        bool current;
        std::function<void()> action;
    };

    void show(Page page);
    void set_rows(const char* title, std::vector<Row> rows);
    static void on_click(lv_event_t* e);

    MenuHost* host_ = nullptr;
    Palette palette_;
    Page page_ = Page::Main;
    lv_obj_t* root_ = nullptr;
    lv_obj_t* title_ = nullptr;
    lv_obj_t* list_ = nullptr;
    std::vector<Row> rows_;
    int pending_ = -1;  // a tapped row, run on the next tick, outside LVGL's event handling
    float idle_s_ = 0.0f;
    float refresh_s_ = 0.0f;
    size_t shown_printers_ = 0;
    bool shown_scanning_ = false;
};

}  // namespace knomi
