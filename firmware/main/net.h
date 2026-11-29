// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

namespace knomi::hw {

// Joins WiFi with the credentials esp_wifi already has in NVS, or ours; without either,
// opens an access point with a setup page. Starts the HTTP server (status, WiFi setup,
// firmware update) either way, so a unit can always be updated over the air.
void net_start();

// "192.168.1.246", "AP helix-knomi-90a1 (192.168.4.1)", or "connecting".
std::string net_status();

// Extra lines appended to GET /status (the display profile).
void net_set_report(const std::string& text);

}  // namespace knomi::hw
