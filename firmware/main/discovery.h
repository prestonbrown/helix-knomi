// SPDX-License-Identifier: GPL-3.0-or-later
//
// Finds Moonraker instances on the local network for the setup and settings pages. A scan
// takes up to half a minute (most printers advertise nothing, so it probes every address in
// the subnet), so it runs on its own task: once when the station gets an address, and again
// when a page asks. Pages read the results as they accumulate.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace knomi::hw {

struct Printer {
    std::string name;      // Moonraker's hostname when it answered, else the address
    std::string host;      // IPv4 address
    std::string hostname;  // empty when unknown
    uint16_t port = 7125;
    std::string source;    // "moonraker" (mDNS), "http" (mDNS _http + port check) or "scan"
};

struct DiscoveryState {
    bool scanning = false;
    unsigned probed = 0;  // addresses probed in the current (or last) scan
    unsigned total = 0;   // addresses the scan covers
    std::vector<Printer> printers;  // everything found since boot, in the order found
};

// Starts the discovery task. Safe to call more than once.
void discovery_start();

// Asks for a new scan. Ignored while one runs or within a few seconds of the last one ending.
void discovery_request();

// Ends a running scan within a second or so (probes in flight finish first); what it found
// so far stays. For when the user has already picked a printer.
void discovery_cancel();

DiscoveryState discovery_state();

}  // namespace knomi::hw
