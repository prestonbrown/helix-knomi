// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstring>

#include "json_guard.h"
#include "update_manifest.h"

#include <memory>

#include "cJSON.h"
#include "version_compare.h"

namespace knomi {

namespace {

struct JsonDeleter {
    void operator()(cJSON* j) const { cJSON_Delete(j); }
};

constexpr size_t kMaxNotesLen = 4000;
constexpr size_t kMaxUrlLen = 512;

// Reads an optional string member; false when present with another type.
bool optional_str(const cJSON* obj, const char* key, std::string* out, std::string* err) {
    const cJSON* v = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!v || cJSON_IsNull(v)) return true;
    if (!cJSON_IsString(v) || !v->valuestring) {
        *err = std::string(key) + " must be a string";
        return false;
    }
    *out = v->valuestring;
    return true;
}

bool hex_digest_ok(std::string* s) {
    if (s->size() != 64) return false;
    for (char& c : *s) {
        if (c >= 'A' && c <= 'F') c = static_cast<char>(c - 'A' + 'a');
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

}  // namespace

bool parse_manifest(const char* json, const char* asset_key, Manifest* out, std::string* err) {
    std::string local;
    if (!err) err = &local;
    std::unique_ptr<cJSON, JsonDeleter> root(
        json && json_depth_ok(json, std::strlen(json)) ? cJSON_Parse(json) : nullptr);
    if (!root || !cJSON_IsObject(root.get())) {
        *err = "manifest is not a JSON object";
        return false;
    }
    Manifest m;
    const cJSON* ver = cJSON_GetObjectItemCaseSensitive(root.get(), "version");
    if (!cJSON_IsString(ver) || !ver->valuestring || !parse_version(ver->valuestring, nullptr)) {
        *err = "version is missing or not a semantic version";
        return false;
    }
    m.version = ver->valuestring;
    if (!optional_str(root.get(), "tag", &m.tag, err) || !optional_str(root.get(), "notes", &m.notes, err) ||
        !optional_str(root.get(), "published_at", &m.published_at, err))
        return false;
    if (m.notes.size() > kMaxNotesLen) m.notes.resize(kMaxNotesLen);

    const cJSON* assets = cJSON_GetObjectItemCaseSensitive(root.get(), "assets");
    const cJSON* asset = cJSON_IsObject(assets) ? cJSON_GetObjectItemCaseSensitive(assets, asset_key) : nullptr;
    if (!cJSON_IsObject(asset)) {
        *err = std::string("assets.") + asset_key + " is missing";
        return false;
    }
    const cJSON* url = cJSON_GetObjectItemCaseSensitive(asset, "url");
    if (!cJSON_IsString(url) || !url->valuestring || std::string(url->valuestring).rfind("https://", 0) != 0 ||
        std::string(url->valuestring).size() > kMaxUrlLen) {
        *err = "asset url must be an https URL";
        return false;
    }
    m.asset.url = url->valuestring;
    const cJSON* sha = cJSON_GetObjectItemCaseSensitive(asset, "sha256");
    if (!cJSON_IsString(sha) || !sha->valuestring) {
        *err = "asset sha256 is missing";
        return false;
    }
    m.asset.sha256 = sha->valuestring;
    if (!hex_digest_ok(&m.asset.sha256)) {
        *err = "asset sha256 must be 64 hex digits";
        return false;
    }
    const cJSON* size = cJSON_GetObjectItemCaseSensitive(asset, "size");
    if (!cJSON_IsNumber(size) || size->valuedouble < 1 || size->valuedouble > 16 * 1024 * 1024 ||
        size->valuedouble != static_cast<double>(static_cast<long long>(size->valuedouble))) {
        *err = "asset size must be a whole number of bytes";
        return false;
    }
    m.asset.size = static_cast<uint32_t>(size->valuedouble);
    *out = m;
    return true;
}

std::string manifest_url(const std::string& base, const std::string& channel) {
    std::string b = base;
    while (!b.empty() && b.back() == '/') b.pop_back();
    return b + "/knomi/" + channel + "/manifest.json";
}

}  // namespace knomi
