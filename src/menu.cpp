// SPDX-License-Identifier: GPL-3.0-or-later
#include "menu.h"

#include <cstdint>

#include "eyes.h"
#include "screensaver.h"

LV_FONT_DECLARE(font_bold_18);
LV_FONT_DECLARE(font_bold_14);

namespace knomi {

namespace {

constexpr int kRowW = 180;
constexpr int kRowH = 38;

std::string capitalized(const char* name) {
    std::string s = name;
    if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') s[0] = static_cast<char>(s[0] - 'a' + 'A');
    return s;
}

}  // namespace

void Menu::build(lv_obj_t* parent) {
    root_ = lv_obj_create(parent);
    lv_obj_remove_style_all(root_);
    lv_obj_set_size(root_, 240, 240);
    lv_obj_set_style_bg_color(root_, lv_color_hex(palette_.screen_bg), 0);
    lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);
    lv_obj_remove_flag(root_, LV_OBJ_FLAG_SCROLLABLE);

    title_ = lv_label_create(root_);
    lv_obj_set_style_text_font(title_, &font_bold_14, 0);
    lv_obj_set_style_text_color(title_, lv_color_hex(mix_rgb(palette_.text, palette_.screen_bg, 0.4f)), 0);
    lv_obj_align(title_, LV_ALIGN_TOP_MID, 0, 22);

    // The list fills the widest part of the circle and scrolls; its top and bottom rows
    // pass under the round edge.
    list_ = lv_obj_create(root_);
    lv_obj_remove_style_all(list_);
    lv_obj_set_size(list_, kRowW + 8, 168);
    lv_obj_align(list_, LV_ALIGN_CENTER, 0, 14);
    lv_obj_set_flex_flow(list_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(list_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(list_, 6, 0);
    lv_obj_set_style_pad_ver(list_, 4, 0);
    lv_obj_set_scroll_dir(list_, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(list_, LV_SCROLLBAR_MODE_OFF);

    lv_obj_set_hidden(root_, true);
}

void Menu::open(MenuHost* host, Page page) {
    host_ = host;
    idle_s_ = 0.0f;
    pending_ = -1;
    lv_obj_set_hidden(root_, false);
    show(page);
}

void Menu::close() {
    host_ = nullptr;
    pending_ = -1;
    rows_.clear();
    lv_obj_clean(list_);
    lv_obj_set_hidden(root_, true);
}

void Menu::set_rows(const char* title, std::vector<Row> rows) {
    const Palette& p = palette_;
    const uint32_t row_bg = mix_rgb(p.screen_bg, p.text, 0.12f);
    lv_obj_set_style_bg_color(root_, lv_color_hex(p.screen_bg), 0);
    lv_obj_set_style_text_color(title_, lv_color_hex(mix_rgb(p.text, p.screen_bg, 0.4f)), 0);
    lv_label_set_text(title_, title);
    lv_obj_clean(list_);
    rows_ = std::move(rows);
    for (size_t i = 0; i < rows_.size(); i++) {
        lv_obj_t* r = lv_obj_create(list_);
        lv_obj_remove_style_all(r);
        lv_obj_set_size(r, kRowW, kRowH);
        lv_obj_set_style_radius(r, kRowH / 2, 0);
        lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(r, lv_color_hex(rows_[i].current ? p.primary : row_bg), 0);
        lv_obj_set_style_bg_color(r, lv_color_hex(mix_rgb(p.screen_bg, p.text, 0.25f)), LV_STATE_PRESSED);
        lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(r, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
        lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_event_cb(r, on_click, LV_EVENT_CLICKED, this);
        lv_obj_set_user_data(r, reinterpret_cast<void*>(static_cast<uintptr_t>(i)));
        lv_obj_t* l = lv_label_create(r);
        lv_obj_set_style_text_font(l, &font_bold_18, 0);
        lv_obj_set_style_text_color(l, lv_color_hex(rows_[i].current ? ink_on(p.primary) : p.text), 0);
        lv_obj_set_width(l, kRowW - 24);
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_text(l, rows_[i].label.c_str());
        lv_obj_center(l);
    }
    lv_obj_scroll_to_y(list_, 0, LV_ANIM_OFF);
}

void Menu::on_click(lv_event_t* e) {
    auto* self = static_cast<Menu*>(lv_event_get_user_data(e));
    auto* row = static_cast<lv_obj_t*>(lv_event_get_target(e));
    // Run it on the next tick: an action may rebuild the list, which would delete the row
    // LVGL is still delivering this event to.
    self->pending_ = static_cast<int>(reinterpret_cast<uintptr_t>(lv_obj_get_user_data(row)));
}

void Menu::show(Page page) {
    page_ = page;
    MenuHost* h = host_;
    auto back = [this] { show(Page::Main); };
    switch (page) {
        case Page::Main:
            set_rows("Settings", {{"Printer", false, [this] { show(Page::Printer); }},
                                  {"Face", false, [this] { show(Page::Face); }},
                                  {"Screensaver", false, [this] { show(Page::Saver); }},
                                  {"Brightness", false, [this] { show(Page::Brightness); }},
                                  {"Close", false, [this] { close(); }}});
            break;
        case Page::Printer: {
            bool scanning = false;
            const std::vector<MenuPrinter> found = h->printers(&scanning);
            shown_printers_ = found.size();
            shown_scanning_ = scanning;
            std::vector<Row> rows;
            const std::string cur = h->printer_host();
            for (const MenuPrinter& p : found)
                rows.push_back({p.name, p.host == cur, [this, h, p, cur] {
                                    if (p.host == cur) return show(Page::Main);
                                    show(h->set_printer(p) ? Page::Restarting : Page::SaveFailed);
                                }});
            rows.push_back({scanning ? "Searching..." : "Search again", false, [this, h] {
                                h->rescan();
                                show(Page::Printer);
                            }});
            rows.push_back({"Back", false, back});
            set_rows(found.empty() && !scanning ? "No printers found" : "Printer", std::move(rows));
            break;
        }
        case Page::Face: {
            const std::string cur = h->face();
            std::vector<Row> rows;
            for (const char* f : {"comet", "slosh"})
                rows.push_back({f[0] == 'c' ? "Comet" : "Slosh", cur == f, [this, h, f] {
                                    if (h->face() == f) return show(Page::Main);
                                    show(h->set_face(f) ? Page::Restarting : Page::SaveFailed);
                                }});
            rows.push_back({"Back", false, back});
            set_rows("Face", std::move(rows));
            break;
        }
        case Page::Saver: {
            const std::string cur = h->saver();
            std::vector<Row> rows;
            rows.push_back({"Rotate all", cur == "rotate", [this, h] {
                                h->set_saver("rotate");
                                show(Page::Saver);
                            }});
            for (const char* n : kSaverNames)
                rows.push_back({saver_title(n), cur == n, [this, h, n] {
                                    h->set_saver(n);
                                    show(Page::Saver);
                                }});
            if (cur == "eyes" || cur == "rotate") rows.push_back({"Eyes look", false, [this] { show(Page::EyesLook); }});
            rows.push_back({"Back", false, back});
            set_rows("Screensaver", std::move(rows));
            break;
        }
        case Page::EyesLook: {
            const std::string cur = h->eyes_look();
            std::vector<Row> rows;
            auto add = [&](const char* look, std::string label) {
                rows.push_back({std::move(label), cur == look, [this, h, look] {
                                    h->set_eyes_look(look);
                                    show(Page::EyesLook);
                                }});
            };
            for (const char* look : eyes::kLookNames) add(look, capitalized(look));
            add(eyes::kAnyLook, "Any");
            rows.push_back({"Back", false, [this] { show(Page::Saver); }});
            set_rows("Eyes look", std::move(rows));
            break;
        }
        case Page::Brightness: {
            const int cur = h->brightness();
            std::vector<Row> rows;
            for (int pct : {25, 50, 75, 100})
                rows.push_back({std::to_string(pct) + "%", cur == pct, [this, h, pct] {
                                    h->set_brightness(pct);
                                    show(Page::Brightness);
                                }});
            rows.push_back({"Back", false, back});
            set_rows("Brightness", std::move(rows));
            break;
        }
        case Page::Restarting:
            set_rows("Saved. Restarting...", {});
            break;
        case Page::SaveFailed:
            set_rows("Could not save", {{"Back", false, back}});
            break;
    }
}

void Menu::tick(float dt, bool touching) {
    if (!host_) return;
    if (pending_ >= 0) {
        const int i = pending_;
        pending_ = -1;
        idle_s_ = 0.0f;
        if (i < static_cast<int>(rows_.size())) {
            const std::function<void()> action = rows_[i].action;  // show() replaces rows_
            action();
        }
        if (!host_) return;
    }
    idle_s_ = touching ? 0.0f : idle_s_ + dt;
    if (idle_s_ >= kIdleCloseS && page_ != Page::Restarting) {
        close();
        return;
    }
    // While discovery runs, the printer page fills in as printers turn up.
    refresh_s_ += dt;
    // Not within a second of a touch: rebuilding as a finger lifts would swallow that tap.
    if (page_ == Page::Printer && refresh_s_ >= 1.0f && !touching && idle_s_ >= 1.0f) {
        refresh_s_ = 0.0f;
        bool scanning = false;
        const size_t n = host_->printers(&scanning).size();
        if (n != shown_printers_ || scanning != shown_scanning_) show(Page::Printer);
    }
}

}  // namespace knomi
