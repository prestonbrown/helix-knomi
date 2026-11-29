// SPDX-License-Identifier: GPL-3.0-or-later
//
// The settings and setup web pages and their JSON API:
//   GET  /settings          settings page
//   GET  /setup             first-boot flow: WiFi, then printer
//   GET  /api/settings      stored settings as JSON
//   POST /api/settings      JSON object of settings to change; replies with the stored values
//   GET  /api/discover      Moonraker instances found on the network (takes a few seconds)
//   GET  /api/wifi/scan     visible WiFi networks
//   POST /api/wifi/join     {"ssid","pass"}: try the network (setup AP stays up)
//   GET  /api/wifi/state    join progress and the access point name
//   GET  /api/update        {"current","latest","available","notes","channel","state","progress",
//                            "error","printing"}; state is idle|checking|downloading|verifying|
//                            installing|error
//   POST /api/update/check  queue a manifest check
//   POST /api/update/install  queue an install of the version the last check found
// POST /api/restart lives with the update page in net.cpp, because safe mode keeps it.
// Unknown paths redirect to /setup while the setup access point is up (captive portal).
#pragma once

#include "esp_http_server.h"

namespace knomi::hw {

void web_settings_register(httpd_handle_t server);

}  // namespace knomi::hw
