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

TEST("confirmation needs the runtime, a station address and traffic") {
    CHECK(should_confirm(kConfirmAfterS, true, true));
    CHECK(!should_confirm(kConfirmAfterS - 1.0f, true, true));
    CHECK(!should_confirm(kConfirmAfterS + 600.0f, false, true));
    CHECK(!should_confirm(kConfirmQuietAfterS - 1.0f, true, false));
    CHECK(should_confirm(kConfirmQuietAfterS, true, false));
    CHECK(!should_confirm(kConfirmQuietAfterS, false, false));
}
