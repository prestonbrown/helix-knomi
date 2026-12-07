// SPDX-License-Identifier: GPL-3.0-or-later
//
// A fixed-size byte ring that keeps the newest log text. Every byte written gets a
// position in an ever-growing sequence, so a reader that remembers the last sequence it saw
// asks only for what is new. Not thread safe; the caller serializes access.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace knomi {

class LogRing {
public:
    explicit LogRing(size_t capacity) : buf_(capacity) {}

    void append(const char* data, size_t len);

    // Sequence just past the newest byte: the total number of bytes ever written (mod 2^32).
    uint32_t seq() const { return static_cast<uint32_t>(total_); }

    // Appends the text written at or after `since` to `out` and returns seq(). A `since`
    // older than the ring still holds, or ahead of seq() (a reader from before a restart),
    // starts at the oldest byte kept.
    uint32_t read_since(uint32_t since, std::string* out) const;

private:
    std::vector<char> buf_;
    uint64_t total_ = 0;
};

// Appends `text` to `out` escaped for the inside of a JSON string.
void json_escape_append(const char* text, size_t len, std::string* out);

}  // namespace knomi
