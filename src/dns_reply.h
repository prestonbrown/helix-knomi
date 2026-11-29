// SPDX-License-Identifier: GPL-3.0-or-later
//
// The captive portal's DNS answer: every A question gets one address, so a phone that joins
// the setup access point reaches the setup page whatever name it asks for. Portable so the
// packet logic is tested on the desktop; the firmware owns the socket.
#pragma once

#include <cstddef>
#include <cstdint>

namespace knomi {

// Builds the response to the DNS query in q[0..n) into out[0..cap). `ip` is the answer in
// host byte order (192.168.4.1 = 0xC0A80401). A questions get the address; other types get
// an empty NOERROR answer. Returns the response length, or 0 when the packet is not a
// plain single-question query (the caller sends nothing).
size_t build_dns_reply(const uint8_t* q, size_t n, uint32_t ip, uint8_t* out, size_t cap);

}  // namespace knomi
