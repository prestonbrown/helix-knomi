// SPDX-License-Identifier: GPL-3.0-or-later
#include "boot_policy.h"

namespace knomi {

BootDecision decide_boot(const GuardState& s, ResetKind kind, bool can_roll_back) {
    BootDecision d;
    d.next = s;
    if (s.pending) {
        d.next.streak = 0;
        if (kind != ResetKind::Planned) d.next.fails = static_cast<uint8_t>(s.fails + 1);
        if (d.next.fails < kMaxPendingBoots) return d;
        d.next.pending = false;
        d.next.fails = 0;
        if (can_roll_back) {
            d.roll_back = true;
        } else {
            // Nowhere to go back to: keep the update page up without the code that failed.
            d.next.streak = kSafeModeCrashes;
            d.safe_mode = true;
        }
        return d;
    }
    switch (kind) {
        case ResetKind::Crash:
            if (d.next.streak < 255) d.next.streak++;
            break;
        case ResetKind::Planned:
            // An install or a restart asked for from the update page is a fresh try.
            d.next.streak = 0;
            break;
        case ResetKind::Other:
            break;
    }
    d.safe_mode = d.next.streak >= kSafeModeCrashes;
    return d;
}

bool should_confirm(float uptime_s, bool has_station_ip, bool saw_traffic) {
    if (!has_station_ip) return false;
    return (uptime_s >= kConfirmAfterS && saw_traffic) || uptime_s >= kConfirmQuietAfterS;
}

}  // namespace knomi
