// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the no-printer screen offers to scan: a WiFi QR code while the setup access point is
// up (a phone that scans it joins and gets the setup page), else a link to the settings page.
#pragma once

#include <string>

namespace knomi {

struct SetupGuide {
    std::string qr;     // QR code payload; empty shows no code
    std::string title;  // line above the code
    std::string hint;   // line below it
};

// A "WIFI:" payload as phone cameras read it. Empty `password` means an open network.
std::string wifi_qr_payload(const std::string& ssid, const std::string& password = "");

// ap_name: the setup network when the access point is up, else empty. sta_ip: the address
// on the home network, empty when not connected. Returns an empty guide when neither.
SetupGuide setup_guide(const std::string& ap_name, const std::string& sta_ip);

}  // namespace knomi
