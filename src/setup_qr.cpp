// SPDX-License-Identifier: GPL-3.0-or-later
#include "setup_qr.h"

namespace knomi {

namespace {

std::string escape(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '\\' || c == ';' || c == ',' || c == ':' || c == '"') out += '\\';
        out += c;
    }
    return out;
}

}  // namespace

std::string wifi_qr_payload(const std::string& ssid, const std::string& password) {
    if (password.empty()) return "WIFI:T:nopass;S:" + escape(ssid) + ";;";
    return "WIFI:T:WPA;S:" + escape(ssid) + ";P:" + escape(password) + ";;";
}

SetupGuide setup_guide(const std::string& ap_name, const std::string& sta_ip, bool phone_joined) {
    SetupGuide g;
    if (!ap_name.empty() && phone_joined) {
        g.qr = std::string("http://") + kSetupIp + "/setup";
        g.title = "Phone connected";
        g.hint = std::string("or open ") + kSetupIp;
    } else if (!ap_name.empty()) {
        g.qr = wifi_qr_payload(ap_name);
        g.title = "Scan to set up";
        g.hint = ap_name;
    } else if (!sta_ip.empty()) {
        g.qr = "http://" + sta_ip + "/settings";
        g.title = "Scan to pick a printer";
        g.hint = sta_ip + "/settings";
    }
    return g;
}

}  // namespace knomi
