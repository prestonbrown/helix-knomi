// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdio>
#include <string>

#include "check.h"
#include "update_manifest.h"

using namespace knomi;

namespace {

const std::string kDigest(64, 'a');

std::string manifest(const std::string& version = "\"0.2.0\"", const std::string& asset = "") {
    const std::string a = asset.empty() ? "{\"url\":\"https://releases.helixscreen.org/knomi/releases/v0.2.0/"
                                          "helix-knomi-knomi2.bin\",\"sha256\":\"" + kDigest + "\",\"size\":1234567}"
                                        : asset;
    return "{\"version\":" + version + ",\"tag\":\"v0.2.0\",\"notes\":\"Fixes\",\"published_at\":"
           "\"2026-12-01T00:00:00Z\",\"assets\":{\"knomi2\":" + a + "}}";
}

bool parses(const std::string& json, Manifest* m = nullptr, std::string* err = nullptr) {
    Manifest local;
    return parse_manifest(json.c_str(), kAssetKnomi2, m ? m : &local, err);
}

}  // namespace

TEST("a complete manifest parses") {
    Manifest m;
    std::string err;
    CHECK(parses(manifest(), &m, &err));
    CHECK(m.version == "0.2.0" && m.tag == "v0.2.0" && m.notes == "Fixes");
    CHECK(m.published_at == "2026-12-01T00:00:00Z");
    CHECK(m.asset.url.rfind("https://", 0) == 0);
    CHECK(m.asset.sha256 == kDigest);
    CHECK(m.asset.size == 1234567);
}

TEST("tag, notes and published_at are optional") {
    Manifest m;
    const std::string json = "{\"version\":\"1.0.0\",\"assets\":{\"knomi2\":{\"url\":\"https://x/y.bin\","
                             "\"sha256\":\"" + kDigest + "\",\"size\":10}}}";
    CHECK(parses(json, &m));
    CHECK(m.tag.empty() && m.notes.empty() && m.published_at.empty());
}

TEST("sha256 is normalized to lowercase") {
    Manifest m;
    CHECK(parses(manifest("\"0.2.0\"", "{\"url\":\"https://x/y.bin\",\"sha256\":\"" + std::string(64, 'A') +
                                           "\",\"size\":10}"), &m));
    CHECK(m.asset.sha256 == kDigest);
}

TEST("missing or garbled fields are refused with a message") {
    std::string err;
    CHECK(!parses("", nullptr, &err) && !err.empty());
    CHECK(!parses("[1,2]", nullptr, &err));
    CHECK(!parses("{\"version\":\"1.0.0\"}", nullptr, &err));
    CHECK(err.find("assets.knomi2") != std::string::npos);
    CHECK(!parses(manifest("\"banana\""), nullptr, &err));
    CHECK(!parses(manifest("7"), nullptr, &err));
    CHECK(!parses("{\"assets\":{}}", nullptr, &err));
    CHECK(!parses("{\"version\":\"1.0.0\",\"assets\":{\"other\":{}}}", nullptr, &err));
    CHECK(!parses("{\"version\":\"1.0.0\",\"assets\":[]}", nullptr, &err));
}

TEST("asset url, digest and size are validated") {
    auto asset = [](const std::string& url, const std::string& sha, const std::string& size) {
        return "{\"url\":" + url + ",\"sha256\":" + sha + ",\"size\":" + size + "}";
    };
    const std::string url = "\"https://x/y.bin\"", sha = "\"" + kDigest + "\"";
    CHECK(parses(manifest("\"1.0.0\"", asset(url, sha, "10"))));
    CHECK(!parses(manifest("\"1.0.0\"", asset("\"http://x/y.bin\"", sha, "10"))));
    CHECK(!parses(manifest("\"1.0.0\"", asset("12", sha, "10"))));
    CHECK(!parses(manifest("\"1.0.0\"", asset(url, "\"abc\"", "10"))));
    CHECK(!parses(manifest("\"1.0.0\"", asset(url, "\"" + std::string(63, 'a') + "g\"", "10"))));
    CHECK(!parses(manifest("\"1.0.0\"", asset(url, "null", "10"))));
    CHECK(!parses(manifest("\"1.0.0\"", asset(url, sha, "0"))));
    CHECK(!parses(manifest("\"1.0.0\"", asset(url, sha, "-5"))));
    CHECK(!parses(manifest("\"1.0.0\"", asset(url, sha, "10.5"))));
    CHECK(!parses(manifest("\"1.0.0\"", asset(url, sha, "\"10\""))));
    CHECK(!parses(manifest("\"1.0.0\"", "{\"url\":\"https://x\",\"sha256\":\"" + kDigest + "\"}")));
}

TEST("a wrong-typed optional field is an error and a failed parse leaves the output alone") {
    Manifest m;
    m.version = "keep";
    CHECK(!parses("{\"version\":\"1.0.0\",\"notes\":5,\"assets\":{}}", &m));
    CHECK(m.version == "keep");
    std::string json = manifest();
    json.replace(json.find("\"Fixes\""), 7, "false");
    CHECK(!parses(json, &m));
    CHECK(m.version == "keep");
}

TEST("the manifest URL has one slash between base and path") {
    CHECK(manifest_url("https://releases.helixscreen.org", "beta") ==
          "https://releases.helixscreen.org/knomi/beta/manifest.json");
    CHECK(manifest_url("https://r.example/", "stable") == "https://r.example/knomi/stable/manifest.json");
}

TEST("the manifest scripts/make-manifest.py writes parses") {
    std::string path = std::string(KNOMI_FIXTURE_DIR) + "/update_manifest.json";
    FILE* f = std::fopen(path.c_str(), "rb");
    CHECK(f != nullptr);
    if (!f) return;
    std::string text;
    char buf[512];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
    std::fclose(f);
    Manifest m;
    std::string err;
    CHECK(parse_manifest(text.c_str(), kAssetKnomi2, &m, &err));
    CHECK(m.version == "0.1.0");
    CHECK(m.asset.url == "https://releases.helixscreen.org/knomi/releases/v0.1.0/helix-knomi-knomi2.bin");
    CHECK(m.asset.size == 1657520);
}

TEST("each board takes its own image from a manifest that carries several") {
    const std::string base = "https://releases.helixscreen.org/knomi/releases/v0.2.0/helix-knomi-";
    auto entry = [&](const char* key, int size) {
        return "\"" + std::string(key) + "\":{\"url\":\"" + base + key + ".bin\",\"sha256\":\"" + kDigest +
               "\",\"size\":" + std::to_string(size) + "}";
    };
    const std::string json = "{\"version\":\"0.2.0\",\"assets\":{" + entry("knomi2", 111) + "," +
                             entry("fly-halo", 222) + "}}";
    Manifest k, h, none;
    std::string err;
    CHECK(parse_manifest(json.c_str(), "knomi2", &k, &err));
    CHECK(parse_manifest(json.c_str(), "fly-halo", &h, &err));
    CHECK(k.asset.size == 111 && k.asset.url == base + "knomi2.bin");
    CHECK(h.asset.size == 222 && h.asset.url == base + "fly-halo.bin");
    CHECK(!parse_manifest(json.c_str(), "knomi1", &none, &err));
    CHECK(err.find("knomi1") != std::string::npos);
}
