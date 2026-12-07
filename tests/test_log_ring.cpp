// SPDX-License-Identifier: GPL-3.0-or-later
#include <string>

#include "check.h"
#include "log_ring.h"

using namespace knomi;

namespace {
std::string read(const LogRing& r, uint32_t since, uint32_t* seq = nullptr) {
    std::string s;
    const uint32_t n = r.read_since(since, &s);
    if (seq) *seq = n;
    return s;
}
void put(LogRing& r, const std::string& s) { r.append(s.data(), s.size()); }
}  // namespace

TEST("a reader gets only what was written after its sequence") {
    LogRing r(16);
    put(r, "abc");
    uint32_t seq = 0;
    CHECK(read(r, 0, &seq) == "abc");
    CHECK(seq == 3);
    put(r, "de");
    CHECK(read(r, seq) == "de");
    CHECK(read(r, r.seq()).empty());
}

TEST("the ring keeps the newest bytes and a stale reader starts at the oldest kept") {
    LogRing r(8);
    put(r, "0123456789AB");
    CHECK(r.seq() == 12);
    CHECK(read(r, 0) == "456789AB");
    CHECK(read(r, 6) == "6789AB");
    put(r, "CD");
    CHECK(read(r, 6) == "6789ABCD");
    CHECK(read(r, 4) == "6789ABCD");
}

TEST("a write larger than the ring keeps its tail") {
    LogRing r(4);
    put(r, "abcdefghij");
    CHECK(r.seq() == 10);
    CHECK(read(r, 0) == "ghij");
    put(r, "k");
    CHECK(read(r, 10) == "k");
}

TEST("a sequence from the future (a reader from before a restart) restarts at the oldest byte") {
    LogRing r(8);
    put(r, "hello");
    CHECK(read(r, 5000) == "hello");
}

TEST("JSON escaping covers quotes, backslashes and control bytes") {
    std::string out;
    const std::string in = "a\"b\\c\n\x1b[0m\t";
    json_escape_append(in.data(), in.size(), &out);
    CHECK(out == "a\\\"b\\\\c\\n\\u001b[0m\\t");
}
