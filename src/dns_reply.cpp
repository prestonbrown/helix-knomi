// SPDX-License-Identifier: GPL-3.0-or-later
#include "dns_reply.h"

#include <cstring>

namespace knomi {

namespace {
constexpr size_t kHeader = 12;
constexpr uint16_t kTypeA = 1;
constexpr uint16_t kClassIn = 1;
constexpr size_t kAnswerLen = 16;  // name pointer, type, class, ttl, rdlength, rdata
}  // namespace

size_t build_dns_reply(const uint8_t* q, size_t n, uint32_t ip, uint8_t* out, size_t cap) {
    if (n < kHeader + 5) return 0;
    const bool is_response = (q[2] & 0x80) != 0;
    const unsigned opcode = (q[2] >> 3) & 0x0F;
    const unsigned qdcount = (q[4] << 8) | q[5];
    if (is_response || opcode != 0 || qdcount != 1) return 0;

    // Walk the question name: labels up to the zero byte, no compression in a question.
    size_t p = kHeader;
    while (p < n && q[p] != 0) {
        if (q[p] & 0xC0) return 0;
        p += 1u + q[p];
    }
    if (p + 5 > n) return 0;  // zero byte, type, class
    const size_t qend = p + 5;
    const uint16_t qtype = static_cast<uint16_t>((q[p + 1] << 8) | q[p + 2]);
    const uint16_t qclass = static_cast<uint16_t>((q[p + 3] << 8) | q[p + 4]);

    const bool answer = qtype == kTypeA && qclass == kClassIn;
    const size_t total = qend + (answer ? kAnswerLen : 0);
    if (total > cap) return 0;

    std::memcpy(out, q, qend);  // header and question echoed back
    out[2] = static_cast<uint8_t>(0x80 | (q[2] & 0x01));  // QR, opcode 0, RD copied
    out[3] = 0x80;                                          // RA, rcode NOERROR
    out[6] = 0;
    out[7] = answer ? 1 : 0;  // ANCOUNT
    out[8] = out[9] = out[10] = out[11] = 0;
    if (answer) {
        uint8_t* a = out + qend;
        a[0] = 0xC0;  // pointer to the name at offset 12
        a[1] = 0x0C;
        a[2] = 0;
        a[3] = kTypeA;
        a[4] = 0;
        a[5] = kClassIn;
        a[6] = a[7] = 0;  // TTL 30 s
        a[8] = 0;
        a[9] = 30;
        a[10] = 0;
        a[11] = 4;
        a[12] = static_cast<uint8_t>(ip >> 24);
        a[13] = static_cast<uint8_t>(ip >> 16);
        a[14] = static_cast<uint8_t>(ip >> 8);
        a[15] = static_cast<uint8_t>(ip);
    }
    return total;
}

}  // namespace knomi
