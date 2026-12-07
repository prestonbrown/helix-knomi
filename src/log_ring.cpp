// SPDX-License-Identifier: GPL-3.0-or-later
#include "log_ring.h"

#include <algorithm>
#include <cstdio>

namespace knomi {

void LogRing::append(const char* data, size_t len) {
    const size_t cap = buf_.size();
    if (cap == 0) return;
    if (len > cap) {  // only the last `cap` bytes can survive
        total_ += len - cap;
        data += len - cap;
        len = cap;
    }
    size_t pos = static_cast<size_t>(total_ % cap);
    for (size_t i = 0; i < len; i++) {
        buf_[pos] = data[i];
        if (++pos == cap) pos = 0;
    }
    total_ += len;
}

uint32_t LogRing::read_since(uint32_t since, std::string* out) const {
    const size_t cap = buf_.size();
    const uint64_t oldest = total_ > cap ? total_ - cap : 0;
    uint64_t from = oldest;
    const uint32_t now = seq();
    const uint32_t behind = now - since;  // wraps correctly past 2^32
    if (behind <= total_ - oldest) from = total_ - behind;
    for (uint64_t i = from; i < total_; i++) out->push_back(buf_[static_cast<size_t>(i % cap)]);
    return now;
}

void json_escape_append(const char* text, size_t len, std::string* out) {
    for (size_t i = 0; i < len; i++) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        switch (c) {
            case '"': *out += "\\\""; break;
            case '\\': *out += "\\\\"; break;
            case '\n': *out += "\\n"; break;
            case '\r': *out += "\\r"; break;
            case '\t': *out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char u[8];
                    std::snprintf(u, sizeof u, "\\u%04x", c);
                    *out += u;
                } else {
                    out->push_back(static_cast<char>(c));
                }
        }
    }
}

}  // namespace knomi
