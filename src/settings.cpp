// SPDX-License-Identifier: GPL-3.0-or-later
#include "json_guard.h"
#include "settings.h"

#include <cstring>
#include <memory>

#include "cJSON.h"
#include "update_manifest.h"

namespace knomi {

const char* const kFaces[] = {"comet", "slosh"};
const size_t kFaceCount = sizeof kFaces / sizeof kFaces[0];

bool Settings::operator==(const Settings& o) const {
    return mr_host == o.mr_host && mr_port == o.mr_port && face == o.face && colors == o.colors &&
           brightness == o.brightness && saver == o.saver && eyes_look == o.eyes_look && done_hold_min == o.done_hold_min &&
           tz == o.tz && channel == o.channel;
}

namespace {

std::string trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t')) b++;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t')) e--;
    return s.substr(b, e - b);
}

bool host_char_ok(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' ||
           c == '-' || c == '_';
}

bool identifier_ok(const std::string& s) {
    if (s.empty() || s.size() > kMaxNameLen) return false;
    for (char c : s)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
    return true;
}

struct JsonDeleter {
    void operator()(cJSON* j) const { cJSON_Delete(j); }
};

// Reads a number member that must hold an integer in [lo, hi]. Returns false with *err set
// on a wrong type or range; leaves *out untouched when the key is absent.
bool read_int(const cJSON* obj, const char* key, double lo, double hi, double* out, std::string* err) {
    const cJSON* v = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!v) return true;
    if (!cJSON_IsNumber(v) || v->valuedouble != static_cast<double>(static_cast<long long>(v->valuedouble))) {
        *err = std::string(key) + " must be a whole number";
        return false;
    }
    if (v->valuedouble < lo || v->valuedouble > hi) {
        *err = std::string(key) + " is out of range";
        return false;
    }
    *out = v->valuedouble;
    return true;
}

bool read_str(const cJSON* obj, const char* key, std::string* out, std::string* err) {
    const cJSON* v = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!v) return true;
    if (!cJSON_IsString(v) || !v->valuestring) {
        *err = std::string(key) + " must be a string";
        return false;
    }
    *out = v->valuestring;
    return true;
}

}  // namespace

std::string validate(Settings& s) {
    s.mr_host = trim(s.mr_host);
    if (s.mr_host.size() > kMaxHostLen) return "mr_host is too long";
    for (char c : s.mr_host)
        if (!host_char_ok(c)) return "mr_host may hold only letters, digits, '.', '-' and '_'";
    if (s.mr_port == 0) return "mr_port must be 1 to 65535";

    bool known = false;
    for (size_t i = 0; i < kFaceCount; i++) known = known || s.face == kFaces[i];
    if (!known) return "face is not one of the built-in faces";
    if (!identifier_ok(s.colors)) return "colors must be a lowercase name (letters, digits, '-', '_')";
    if (!identifier_ok(s.saver)) return "saver must be a lowercase name (letters, digits, '-', '_')";
    // Loose like saver: a look a newer version stored must not reset every setting on a
    // rollback; the saver draws another for a name it does not know.
    if (!identifier_ok(s.eyes_look)) return "eyes_look must be a lowercase name (letters, digits, '-', '_')";
    if (s.tz.empty() || s.tz.size() > kMaxTzLen) return "tz must be a POSIX TZ string of 1 to 63 characters";
    for (char c : s.tz)
        if (c <= ' ' || c > '~') return "tz must be a POSIX TZ string without spaces";

    bool channel_known = false;
    for (const char* c : kChannels) channel_known = channel_known || s.channel == c;
    if (!channel_known) return "channel must be stable or beta";

    if (s.brightness < kMinBrightness) s.brightness = kMinBrightness;
    if (s.brightness > 100) s.brightness = 100;
    if (s.done_hold_min < kMinDoneHoldMin) s.done_hold_min = kMinDoneHoldMin;
    if (s.done_hold_min > kMaxDoneHoldMin) s.done_hold_min = kMaxDoneHoldMin;
    return "";
}

std::string to_json(const Settings& s) {
    std::unique_ptr<cJSON, JsonDeleter> o(cJSON_CreateObject());
    cJSON_AddStringToObject(o.get(), "mr_host", s.mr_host.c_str());
    cJSON_AddNumberToObject(o.get(), "mr_port", s.mr_port);
    cJSON_AddStringToObject(o.get(), "face", s.face.c_str());
    cJSON_AddStringToObject(o.get(), "colors", s.colors.c_str());
    cJSON_AddNumberToObject(o.get(), "brightness", s.brightness);
    cJSON_AddStringToObject(o.get(), "saver", s.saver.c_str());
    cJSON_AddStringToObject(o.get(), "eyes_look", s.eyes_look.c_str());
    cJSON_AddNumberToObject(o.get(), "done_hold_min", s.done_hold_min);
    cJSON_AddStringToObject(o.get(), "tz", s.tz.c_str());
    cJSON_AddStringToObject(o.get(), "channel", s.channel.c_str());
    char* text = cJSON_PrintUnformatted(o.get());
    std::string out = text ? text : "{}";
    cJSON_free(text);
    return out;
}

bool apply_json(Settings& s, const char* json, std::string* err) {
    std::string local;
    if (!err) err = &local;
    std::unique_ptr<cJSON, JsonDeleter> root(
        json && json_depth_ok(json, std::strlen(json)) ? cJSON_Parse(json) : nullptr);
    if (!root || !cJSON_IsObject(root.get())) {
        *err = "body is not a JSON object";
        return false;
    }
    Settings next = s;
    double port = next.mr_port, bright = next.brightness, hold = next.done_hold_min;
    // Brightness and the done hold are clamped by validate(), so accept any sane integer here and
    // let it pull them into range; the port has no sensible clamp and is range-checked.
    if (!read_str(root.get(), "mr_host", &next.mr_host, err) ||
        !read_int(root.get(), "mr_port", 1, 65535, &port, err) ||
        !read_str(root.get(), "face", &next.face, err) || !read_str(root.get(), "colors", &next.colors, err) ||
        !read_int(root.get(), "brightness", -1e6, 1e6, &bright, err) ||
        !read_str(root.get(), "saver", &next.saver, err) || !read_str(root.get(), "eyes_look", &next.eyes_look, err) ||
        !read_int(root.get(), "done_hold_min", -1e6, 1e6, &hold, err) ||
        !read_str(root.get(), "tz", &next.tz, err) || !read_str(root.get(), "channel", &next.channel, err))
        return false;
    next.mr_port = static_cast<uint16_t>(port);
    next.brightness = static_cast<uint8_t>(bright < 0 ? 0 : (bright > 255 ? 255 : bright));
    next.done_hold_min = static_cast<uint16_t>(hold < 0 ? 0 : (hold > 65535 ? 65535 : hold));
    *err = validate(next);
    if (!err->empty()) return false;
    s = next;
    return true;
}

}  // namespace knomi
