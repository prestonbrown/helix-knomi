// SPDX-License-Identifier: GPL-3.0-or-later
#include "boot_policy.h"

namespace knomi {

namespace {

uint8_t bump(uint8_t v) { return v < 255 ? static_cast<uint8_t>(v + 1) : v; }

}  // namespace

BootDecision decide_boot(const GuardState& s, ResetKind kind, bool can_roll_back) {
    BootDecision d;
    d.next = s;
    if (s.pending) {
        d.next.streak = 0;
        if (kind == ResetKind::Automatic) d.next.auto_boots = bump(s.auto_boots);
        else if (kind != ResetKind::Planned) d.next.fails = bump(s.fails);
        if (d.next.fails < kMaxPendingBoots && d.next.auto_boots < kMaxPendingAutoBoots) return d;
        d.next = GuardState();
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
            d.next.streak = bump(s.streak);
            break;
        case ResetKind::Planned:
            // An install or a restart asked for from the update page is a fresh try.
            d.next.streak = 0;
            break;
        case ResetKind::Automatic:
        case ResetKind::Other:
            break;
    }
    if (d.next.streak >= kRollBackCrashes && can_roll_back) {
        // Safe mode crashes too: the previous image is the better bet.
        d.next.streak = 0;
        d.roll_back = true;
        return d;
    }
    d.safe_mode = d.next.streak >= kSafeModeCrashes;
    return d;
}

BootDecision decide_boot(const BootInputs& in) {
    const bool foreign = !in.have_state || (in.state.pending && in.prev_is_running);
    if (foreign && in.other_valid) {
        GuardState armed;
        armed.pending = true;
        BootDecision d = decide_boot(armed, ResetKind::Planned, true);
        d.prev_is_other = true;
        return d;
    }
    return decide_boot(in.state, in.kind, in.can_roll_back);
}

BootDecision decide_unstored(const BootDecision& d, bool can_roll_back) {
    BootDecision out;
    // An adoption that did not store runs unguarded, as it would have without one.
    if (d.prev_is_other) return out;
    if (!d.next.pending) return d;
    if (can_roll_back) {
        out.roll_back = true;
    } else {
        out.next.streak = kSafeModeCrashes;
        out.safe_mode = true;
    }
    return out;
}

bool should_confirm(float uptime_s, bool has_station_ip, bool served_page) {
    return (served_page && uptime_s >= kConfirmAfterS) || (has_station_ip && uptime_s >= kConfirmQuietAfterS);
}

bool advance_on_tick(GuardState* s, float uptime_s, bool has_station_ip, bool served_page) {
    if (s->pending) {
        if (!should_confirm(uptime_s, has_station_ip, served_page)) return false;
        *s = GuardState();
        return true;
    }
    if (s->streak == 0 || uptime_s < kCleanRunS) return false;
    s->streak = 0;
    return true;
}

}  // namespace knomi
