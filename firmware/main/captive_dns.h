// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace knomi::hw {

// Starts a UDP DNS server on port 53 that answers every A question with 192.168.4.1 (the
// setup access point), so a phone's captive-portal check lands on the setup page. Runs
// until the next restart; calling it twice starts one server.
void captive_dns_start();

}  // namespace knomi::hw
