// SPDX-License-Identifier: GPL-3.0-or-later
#include "check.h"
#include "setup_qr.h"

using namespace knomi;

TEST("an open setup network is a nopass WIFI payload") {
    CHECK(wifi_qr_payload("helix-knomi-d0dc") == "WIFI:T:nopass;S:helix-knomi-d0dc;;");
}

TEST("a secured network carries WPA and its password") {
    CHECK(wifi_qr_payload("home", "pw") == "WIFI:T:WPA;S:home;P:pw;;");
}

TEST("the WIFI format's special characters are escaped with a backslash") {
    CHECK(wifi_qr_payload("a;b,c:d\\e\"f") == "WIFI:T:nopass;S:a\\;b\\,c\\:d\\\\e\\\"f;;");
}

TEST("setup mode offers the access point, home WiFi offers the settings page") {
    const SetupGuide ap = setup_guide("helix-knomi-d0dc", "");
    CHECK(ap.qr == "WIFI:T:nopass;S:helix-knomi-d0dc;;");
    CHECK(ap.hint == "helix-knomi-d0dc");
    const SetupGuide sta = setup_guide("", "192.168.1.50");
    CHECK(sta.qr == "http://192.168.1.50/settings");
    CHECK(sta.hint == "192.168.1.50/settings");
    CHECK(setup_guide("", "").qr.empty());
}

TEST("while the access point is up it wins over a home address") {
    CHECK(setup_guide("helix-knomi-d0dc", "192.168.1.50").qr.rfind("WIFI:", 0) == 0);
}

TEST("once a phone has joined the setup network the code opens the setup page") {
    const SetupGuide g = setup_guide("helix-knomi-d0dc", "", true);
    CHECK(g.qr == "http://4.3.2.1/setup");
    CHECK(g.title == "Phone connected");
    CHECK(g.hint == "or open 4.3.2.1");
    CHECK(setup_guide("helix-knomi-d0dc", "", false).qr.rfind("WIFI:", 0) == 0);
}
