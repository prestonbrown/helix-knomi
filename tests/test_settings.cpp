// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstring>

#include "check.h"
#include "dns_reply.h"
#include "settings.h"

using namespace knomi;

TEST("defaults are valid and round-trip through JSON unchanged") {
    Settings s;
    CHECK(validate(s).empty());
    Settings back;
    back.mr_host = "stale";
    back.brightness = 7;
    std::string err;
    CHECK(apply_json(back, to_json(s).c_str(), &err));
    CHECK(back == s);

    s.mr_host = "voron.local";
    s.mr_port = 7126;
    s.face = "slosh";
    s.colors = "dracula";
    s.brightness = 40;
    s.saver = "starfield";
    s.eyes_look = "pixel";
    s.done_hold_min = 30;
    s.tz = "EST5EDT,M3.2.0,M11.1.0";
    Settings out;
    CHECK(apply_json(out, to_json(s).c_str(), &err));
    CHECK(out == s);
}

TEST("eyes_look takes the four looks, any, or another name a newer version may add") {
    Settings s;
    CHECK(s.eyes_look == "nozzle");
    std::string err;
    CHECK(apply_json(s, "{\"eyes_look\":\"any\"}", &err));
    CHECK(s.eyes_look == "any");
    for (const char* look : {"nozzle", "layers", "classic", "pixel"}) {
        CHECK(apply_json(s, (std::string("{\"eyes_look\":\"") + look + "\"}").c_str(), &err));
        CHECK(s.eyes_look == look);
    }
    CHECK(!apply_json(s, "{\"eyes_look\":\"No Way\"}", &err));
    CHECK(err.find("eyes_look") != std::string::npos);
    CHECK(s.eyes_look == "pixel");
    CHECK(!apply_json(s, "{\"eyes_look\":3}", &err));
}

TEST("a look this version does not know (stored by a newer one) keeps the other settings") {
    Settings s;
    s.mr_host = "voron.local";
    s.eyes_look = "sparkle";
    CHECK(validate(s).empty());
    CHECK(s.mr_host == "voron.local");
}

TEST("absent keys keep their value and unknown keys are ignored") {
    Settings s;
    s.mr_host = "10.0.0.5";
    std::string err;
    CHECK(apply_json(s, "{\"brightness\":50,\"extra\":true}", &err));
    CHECK(s.brightness == 50);
    CHECK(s.mr_host == "10.0.0.5");
}

TEST("brightness and done hold clamp, they do not fail") {
    Settings s;
    std::string err;
    CHECK(apply_json(s, "{\"brightness\":300,\"done_hold_min\":99999}", &err));
    CHECK(s.brightness == 100);
    CHECK(s.done_hold_min == kMaxDoneHoldMin);
    CHECK(apply_json(s, "{\"brightness\":0,\"done_hold_min\":-4}", &err));
    CHECK(s.brightness == kMinBrightness);
    CHECK(s.done_hold_min == kMinDoneHoldMin);
}

TEST("a bad value fails and leaves the settings untouched") {
    Settings s;
    s.mr_host = "keep";
    const Settings before = s;
    std::string err;
    CHECK(!apply_json(s, "{\"mr_host\":\"a b\"}", &err));
    CHECK(!err.empty());
    CHECK(!apply_json(s, "{\"mr_port\":0}", &err));
    CHECK(!apply_json(s, "{\"mr_port\":70000}", &err));
    CHECK(!apply_json(s, "{\"mr_port\":\"7125\"}", &err));
    CHECK(!apply_json(s, "{\"mr_port\":7125.5}", &err));
    CHECK(!apply_json(s, "{\"face\":\"nope\"}", &err));
    CHECK(!apply_json(s, "{\"colors\":\"Has Space\"}", &err));
    CHECK(!apply_json(s, "{\"saver\":\"\"}", &err));
    CHECK(!apply_json(s, "{\"mr_host\":\"ok\",\"face\":7}", &err));
    CHECK(!apply_json(s, "{\"tz\":\"\"}", &err));
    CHECK(!apply_json(s, "{\"tz\":\"EST 5\"}", &err));
    CHECK(!apply_json(s, "[1,2]", &err));
    CHECK(!apply_json(s, "not json", &err));
    CHECK(s == before);
}

TEST("the host is trimmed and may be empty") {
    Settings s;
    s.mr_host = "  printer.lan\t";
    CHECK(validate(s).empty());
    CHECK(s.mr_host == "printer.lan");
    s.mr_host = "";
    CHECK(validate(s).empty());
}

namespace {
// A query for "a.bc" type t.
size_t query(uint8_t* q, uint16_t t) {
    const uint8_t hdr[12] = {0x12, 0x34, 0x01, 0x00, 0, 1, 0, 0, 0, 0, 0, 0};
    std::memcpy(q, hdr, 12);
    const uint8_t name[] = {1, 'a', 2, 'b', 'c', 0};
    std::memcpy(q + 12, name, sizeof name);
    size_t p = 12 + sizeof name;
    q[p++] = static_cast<uint8_t>(t >> 8);
    q[p++] = static_cast<uint8_t>(t);
    q[p++] = 0;
    q[p++] = 1;
    return p;
}
}  // namespace

TEST("an A query is answered with the portal address") {
    uint8_t q[64], r[128];
    const size_t n = query(q, 1);
    const size_t m = build_dns_reply(q, n, 0xC0A80401, r, sizeof r);
    CHECK(m == n + 16);
    CHECK(r[0] == 0x12 && r[1] == 0x34);          // id echoed
    CHECK((r[2] & 0x80) != 0 && (r[3] & 0x0F) == 0);  // response, NOERROR
    CHECK(r[7] == 1);
    CHECK(r[m - 4] == 192 && r[m - 3] == 168 && r[m - 2] == 4 && r[m - 1] == 1);
}

TEST("an AAAA query gets an empty answer and garbage gets none") {
    uint8_t q[64], r[128];
    const size_t n = query(q, 28);
    CHECK(build_dns_reply(q, n, 0xC0A80401, r, sizeof r) == n);
    CHECK(r[7] == 0);
    CHECK(build_dns_reply(q, 5, 0xC0A80401, r, sizeof r) == 0);
    q[2] |= 0x80;  // already a response
    CHECK(build_dns_reply(q, n, 0xC0A80401, r, sizeof r) == 0);
    q[2] &= 0x7F;
    const size_t na = query(q, 1);
    CHECK(build_dns_reply(q, na, 0xC0A80401, r, na + 3) == 0);  // buffer too small for the answer
}

TEST("channel defaults to stable, accepts beta and rejects anything else") {
    Settings s;
    CHECK(s.channel == "stable");
    std::string err;
    CHECK(apply_json(s, "{\"channel\":\"beta\"}", &err));
    CHECK(s.channel == "beta");
    Settings back;
    CHECK(apply_json(back, to_json(s).c_str(), &err));
    CHECK(back.channel == "beta");
    CHECK(!apply_json(s, "{\"channel\":\"nightly\"}", &err));
    CHECK(s.channel == "beta");
    CHECK(!apply_json(s, "{\"channel\":3}", &err));
}
