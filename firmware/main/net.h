// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

#include "boot_guard.h"
#include "esp_http_server.h"

namespace knomi::hw {

// Joins WiFi with the credentials esp_wifi already has in NVS, or ours; without either,
// opens an access point with a setup page. Starts the HTTP server (status, WiFi setup,
// firmware update) either way, so a unit can always be updated over the air. In `safe_mode`
// the server keeps only the update page, status, WiFi credentials and restart, and the
// access point runs without its captive DNS.
void net_start(bool safe_mode);

// True while the setup access point is up.
bool net_ap_mode();

// Devices currently joined to the setup access point.
int net_ap_clients();
std::string net_ap_name();

// Stores WiFi credentials. In station mode this restarts to apply them and returns true.
// With the access point up it tries them in place, keeping the AP, and returns false;
// poll net_join_state() ("joining", "ok", "failed") and net_sta_ip().
bool net_join(const std::string& ssid, const std::string& pass);
std::string net_join_state();
std::string net_sta_ip();

// Restarts after a short delay, from its own task so a reply can reach the browser first.
void net_restart_soon(Restart kind);

// httpd_req_recv that rides out up to three receive timeouts in a row, then gives up so a
// stalled client cannot hold the one server task. Returns what httpd_req_recv returned.
int net_recv(httpd_req_t* r, char* buf, size_t len);

// "192.168.1.246", "AP helix-knomi-90a1 (4.3.2.1)", or "connecting".
std::string net_status();

// Extra lines appended to GET /status (the display profile).
void net_set_report(const std::string& text);

}  // namespace knomi::hw
