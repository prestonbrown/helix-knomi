// SPDX-License-Identifier: GPL-3.0-or-later
#include "boot_policy.h"
#include "check.h"

using namespace knomi;

namespace {

GuardState pending(uint8_t fails = 0) {
    GuardState s;
    s.pending = true;
    s.fails = fails;
    return s;
}

GuardState confirmed(uint8_t streak = 0) {
    GuardState s;
    s.streak = streak;
    return s;
}

}  // namespace

TEST("the planned restart into a new image does not count against it") {
    const BootDecision d = decide_boot(pending(), ResetKind::Planned, true);
    CHECK(d.next.pending);
    CHECK(d.next.fails == 0);
    CHECK(!d.roll_back && !d.safe_mode);
}

TEST("a power cycle of a pending image counts like a crash") {
    const BootDecision d = decide_boot(pending(1), ResetKind::Other, true);
    CHECK(d.next.pending);
    CHECK(d.next.fails == 2);
    CHECK(!d.roll_back);
}

TEST("the third unplanned boot of a pending image rolls back and clears the guard") {
    const BootDecision d = decide_boot(pending(2), ResetKind::Crash, true);
    CHECK(d.roll_back);
    CHECK(!d.safe_mode);
    CHECK(!d.next.pending);
    CHECK(d.next.fails == 0);
}

TEST("a pending image with no slot to go back to boots in safe mode") {
    const BootDecision d = decide_boot(pending(2), ResetKind::Other, false);
    CHECK(!d.roll_back);
    CHECK(d.safe_mode);
    CHECK(!d.next.pending);
    CHECK(d.next.streak >= kSafeModeCrashes);
}

TEST("a confirmed image enters safe mode on its third crash boot in a row") {
    BootDecision d = decide_boot(confirmed(1), ResetKind::Crash, true);
    CHECK(d.next.streak == 2);
    CHECK(!d.safe_mode);
    d = decide_boot(d.next, ResetKind::Crash, true);
    CHECK(d.next.streak == 3);
    CHECK(d.safe_mode);
    CHECK(!d.roll_back);
}

TEST("a power cycle neither breaks nor extends a confirmed image's crash streak") {
    BootDecision d = decide_boot(confirmed(3), ResetKind::Other, true);
    CHECK(d.next.streak == 3);
    CHECK(d.safe_mode);
    d = decide_boot(confirmed(1), ResetKind::Other, true);
    CHECK(d.next.streak == 1);
    CHECK(!d.safe_mode);
}

TEST("a planned restart leaves safe mode") {
    const BootDecision d = decide_boot(confirmed(3), ResetKind::Planned, true);
    CHECK(d.next.streak == 0);
    CHECK(!d.safe_mode);
}

TEST("a served page confirms after the runtime, on WiFi or on the setup access point") {
    CHECK(should_confirm(kConfirmAfterS, true, true));
    CHECK(should_confirm(kConfirmAfterS, false, true));
    CHECK(!should_confirm(kConfirmAfterS - 1.0f, true, true));
}

TEST("without a served page only a long run on WiFi confirms") {
    CHECK(!should_confirm(kConfirmQuietAfterS - 1.0f, true, false));
    CHECK(should_confirm(kConfirmQuietAfterS, true, false));
    CHECK(!should_confirm(kConfirmQuietAfterS * 10.0f, false, false));
}

TEST("automatic restarts of a pending image count against a looser limit") {
    GuardState s = pending();
    for (int i = 1; i < kMaxPendingAutoBoots; i++) {
        const BootDecision d = decide_boot(s, ResetKind::Automatic, true);
        CHECK(d.next.pending);
        CHECK(d.next.fails == 0);
        CHECK(d.next.auto_boots == i);
        CHECK(!d.roll_back);
        s = d.next;
    }
    const BootDecision d = decide_boot(s, ResetKind::Automatic, true);
    CHECK(d.roll_back);
    CHECK(!d.next.pending);
    CHECK(d.next.auto_boots == 0);
}

TEST("planned restarts of a pending image never count") {
    GuardState s = pending(1);
    for (int i = 0; i < 20; i++) s = decide_boot(s, ResetKind::Planned, true).next;
    CHECK(s.pending);
    CHECK(s.fails == 1);
    CHECK(s.auto_boots == 0);
}

TEST("an automatic restart neither breaks nor extends a confirmed image's crash streak") {
    const BootDecision d = decide_boot(confirmed(2), ResetKind::Automatic, true);
    CHECK(d.next.streak == 2);
    CHECK(!d.safe_mode);
}

TEST("a confirmed image whose safe mode crashes too rolls back") {
    BootDecision d = decide_boot(confirmed(kRollBackCrashes - 2), ResetKind::Crash, true);
    CHECK(d.safe_mode);
    CHECK(!d.roll_back);
    d = decide_boot(d.next, ResetKind::Crash, true);
    CHECK(d.roll_back);
    CHECK(!d.safe_mode);
    CHECK(d.next.streak == 0);
}

TEST("a confirmed image with nowhere to go back to stays in safe mode") {
    const BootDecision d = decide_boot(confirmed(kRollBackCrashes + 4), ResetKind::Crash, false);
    CHECK(d.safe_mode);
    CHECK(!d.roll_back);
}

TEST("an image installed from stock is armed with the other slot as its way back") {
    BootInputs in;
    in.have_state = false;
    in.other_valid = true;
    in.kind = ResetKind::Other;
    const BootDecision d = decide_boot(in);
    CHECK(d.prev_is_other);
    CHECK(d.next.pending);
    CHECK(d.next.fails == 0);
    CHECK(!d.roll_back && !d.safe_mode);
}

TEST("an image stock installed over ours replaces the stale pending state") {
    BootInputs in;
    in.have_state = true;
    in.state = pending(2);
    in.prev_is_running = true;
    in.other_valid = true;
    in.kind = ResetKind::Crash;
    const BootDecision d = decide_boot(in);
    CHECK(d.prev_is_other);
    CHECK(d.next.pending);
    CHECK(d.next.fails == 0);
}

TEST("a foreign install with no valid other slot runs unguarded") {
    BootInputs in;
    in.have_state = false;
    in.other_valid = false;
    const BootDecision d = decide_boot(in);
    CHECK(!d.prev_is_other);
    CHECK(!d.next.pending);
}

TEST("a confirmed image whose previous slot is itself is not re-armed") {
    BootInputs in;
    in.have_state = true;
    in.state = confirmed();
    in.prev_is_running = true;
    in.other_valid = true;
    in.kind = ResetKind::Other;
    const BootDecision d = decide_boot(in);
    CHECK(!d.prev_is_other);
    CHECK(!d.next.pending);
}

TEST("our own installs keep their stored state") {
    BootInputs in;
    in.have_state = true;
    in.state = pending(1);
    in.can_roll_back = true;
    in.other_valid = true;
    in.kind = ResetKind::Crash;
    const BootDecision d = decide_boot(in);
    CHECK(!d.prev_is_other);
    CHECK(d.next.fails == 2);
}

TEST("a pending image whose count cannot be stored gives up now") {
    BootDecision d = decide_unstored(decide_boot(pending(), ResetKind::Crash, true), true);
    CHECK(d.roll_back);
    CHECK(!d.next.pending);
    d = decide_unstored(decide_boot(pending(), ResetKind::Crash, false), false);
    CHECK(!d.roll_back);
    CHECK(d.safe_mode);
    CHECK(d.next.streak >= kSafeModeCrashes);
}

TEST("a confirmed image whose streak cannot be stored carries on") {
    const BootDecision d = decide_unstored(decide_boot(confirmed(1), ResetKind::Crash, true), true);
    CHECK(!d.roll_back && !d.safe_mode);
    CHECK(d.next.streak == 2);
}

TEST("the tick confirms a healthy pending image") {
    GuardState s = pending(2);
    s.auto_boots = 3;
    CHECK(!advance_on_tick(&s, kConfirmAfterS - 1.0f, true, true));
    CHECK(s.pending);
    CHECK(advance_on_tick(&s, kConfirmAfterS, false, true));
    CHECK(!s.pending);
    CHECK(s.fails == 0 && s.auto_boots == 0);
}

TEST("the tick clears a crash streak after a clean run, safe mode included") {
    GuardState s = confirmed(kSafeModeCrashes);
    CHECK(!advance_on_tick(&s, kCleanRunS - 1.0f, false, false));
    CHECK(s.streak == kSafeModeCrashes);
    CHECK(advance_on_tick(&s, kCleanRunS, false, false));
    CHECK(s.streak == 0);
    CHECK(!advance_on_tick(&s, kCleanRunS * 2.0f, true, true));
}

TEST("an adoption that cannot be stored runs unguarded") {
    BootInputs in;
    in.have_state = false;
    in.other_valid = true;
    const BootDecision d = decide_unstored(decide_boot(in), true);
    CHECK(!d.prev_is_other);
    CHECK(!d.next.pending);
    CHECK(!d.roll_back && !d.safe_mode);
}
