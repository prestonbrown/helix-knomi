// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the no-printer screen offers to scan: a WiFi QR code while the setup access point is
// up (a phone that scans it joins and gets the setup page), else a link to the settings page.
#pragma once

#include <cstdint>
#include <string>

namespace knomi {

// The setup access point's own address. Not a private range on purpose: current Android
// (NetworkStack's NetworkMonitor) skips its captive-portal check when the probe hostname
// resolves to a private address and reports "no internet" instead of a sign-in page. WLED
// uses the same address. The captive DNS answers every name with it.
constexpr const char* kSetupIp = "4.3.2.1";
constexpr uint32_t kSetupIpHostOrder = 0x04030201;

struct SetupGuide {
    std::string qr;     // QR code payload; empty shows no code
    std::string title;  // line above the code
    std::string hint;   // line below it
};

// A "WIFI:" payload as phone cameras read it. Empty `password` means an open network.
std::string wifi_qr_payload(const std::string& ssid, const std::string& password = "");

// ap_name: the setup network when the access point is up, else empty. sta_ip: the address
// on the home network, empty when not connected. phone_joined: a device is on the setup
// network, so the next step is the setup page rather than joining. Returns an empty guide
// when there is neither a setup network nor a home address.
SetupGuide setup_guide(const std::string& ap_name, const std::string& sta_ip, bool phone_joined = false);

}  // namespace knomi
