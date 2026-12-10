// SPDX-License-Identifier: GPL-3.0-or-later
#include <cmath>
#include <set>

#include "check.h"
#include "eyes.h"

using namespace knomi;
using namespace knomi::eyes;

namespace {

constexpr float kDt = 0.05f;

DirectorInput idle_in(JobState job = JobState::Standby) {
    DirectorInput in;
    in.state = FaceState::Idle;
    in.job = job;
    in.bed_c = 22.0f;
    in.clock_s = 12.0f * 3600.0f;
    return in;
}

// Feeds `in` for `seconds` and returns every mood seen.
std::set<Mood> run(Director& d, const DirectorInput& in, float seconds) {
    std::set<Mood> seen;
    for (float t = 0; t < seconds; t += kDt) {
        d.update(in, kDt);
        seen.insert(d.mood());
    }
    return seen;
}

void print_then(Director& d, FaceState last) {
    DirectorInput p = idle_in(JobState::Printing);
    p.state = FaceState::Printing;
    run(d, p, 2.0f);
    p.state = last;
    run(d, p, 2.0f);
}

}  // namespace

TEST("eyes: a finished print's Idle opens with hearts, stays pleased, then settles") {
    Director d;
    print_then(d, FaceState::Done);
    run(d, idle_in(JobState::Complete), 1.0f);
    CHECK(d.mood() == Mood::Hearts);
    run(d, idle_in(JobState::Complete), 10.0f);
    CHECK(d.mood() == Mood::Pleased);
    const auto later = run(d, idle_in(JobState::Complete), kPleasedS);
    CHECK(d.mood() != Mood::Pleased && d.mood() != Mood::Hearts);
    CHECK(later.count(Mood::Pleased));
}

TEST("eyes: Idle reached from Offline with an old finished job is no celebration") {
    Director d;
    DirectorInput off = idle_in(JobState::Complete);
    off.state = FaceState::Offline;
    run(d, off, 2.0f);
    const auto seen = run(d, idle_in(JobState::Complete), 10.0f);
    CHECK(!seen.count(Mood::Pleased) && !seen.count(Mood::Hearts));
}

TEST("eyes: a cancel or an error leaves it glum for a while") {
    {
        Director d;
        print_then(d, FaceState::Printing);
        run(d, idle_in(JobState::Cancelled), 5.0f);
        CHECK(d.mood() == Mood::Glum);
        run(d, idle_in(JobState::Cancelled), kGlumS);
        CHECK(d.mood() != Mood::Glum);
    }
    {
        Director d;
        print_then(d, FaceState::Error);
        run(d, idle_in(JobState::Standby), 5.0f);
        CHECK(d.mood() == Mood::Glum);
    }
}

TEST("eyes: a cancel followed by a new print is forgotten") {
    Director d;
    DirectorInput in = idle_in(JobState::Printing);
    in.state = FaceState::Printing;
    run(d, in, 2.0f);
    in.job = JobState::Cancelled;
    in.state = FaceState::Heating;  // the heaters still on
    run(d, in, 2.0f);
    in.job = JobState::Printing;
    in.state = FaceState::Printing;
    run(d, in, 2.0f);
    const auto seen = run(d, idle_in(JobState::Standby), 5.0f);
    CHECK(!seen.count(Mood::Glum));
}

TEST("eyes: separate bumps a second apart never add up to dizzy") {
    Director d;
    DirectorInput in = idle_in();
    std::set<Mood> seen;
    for (int i = 0; i < 15; i++) {
        in.accel_x = 0.5f;
        for (const Mood m : run(d, in, 0.3f)) seen.insert(m);
        in.accel_x = 0.0f;
        for (const Mood m : run(d, in, 0.7f)) seen.insert(m);
    }
    CHECK(seen.count(Mood::Startled));
    CHECK(!seen.count(Mood::Dizzy));
}

TEST("eyes: a failure seen before a long time offline is forgotten; a quick restart is not") {
    {
        Director d;
        print_then(d, FaceState::Error);
        DirectorInput off = idle_in();
        off.state = FaceState::Offline;
        run(d, off, 3600.0f);
        const auto seen = run(d, idle_in(), 5.0f);
        CHECK(!seen.count(Mood::Glum));
    }
    {
        Director d;
        print_then(d, FaceState::Error);
        DirectorInput off = idle_in();
        off.state = FaceState::Offline;
        run(d, off, 10.0f);  // FIRMWARE_RESTART
        run(d, idle_in(), 2.0f);
        CHECK(d.mood() == Mood::Glum);
    }
}

TEST("eyes: a new print ends the pleased spell of the last one") {
    Director d;
    print_then(d, FaceState::Done);
    run(d, idle_in(JobState::Complete), 30.0f);
    CHECK(d.mood() == Mood::Pleased);
    DirectorInput p = idle_in(JobState::Printing);
    p.state = FaceState::Printing;
    run(d, p, 5.0f);
    DirectorInput off = idle_in(JobState::Standby);
    off.state = FaceState::Offline;
    run(d, off, 5.0f);
    const auto seen = run(d, idle_in(JobState::Standby), 10.0f);
    CHECK(!seen.count(Mood::Pleased) && !seen.count(Mood::Hearts));
}

TEST("eyes: a bed just let off the Done screen is still cooling once pleased is over") {
    Director d;
    print_then(d, FaceState::Done);
    DirectorInput in = idle_in(JobState::Complete);
    in.bed_c = 39.0f;  // Done hands over below 40
    run(d, in, kPleasedS + 1.0f);
    CHECK(d.mood() == Mood::Cooling);
}

TEST("eyes: cooling does not flicker with a bed hovering at the threshold") {
    Director d;
    DirectorInput in = idle_in();
    in.bed_c = kWarmBedC + 0.5f;
    run(d, in, 1.0f);
    CHECK(d.mood() == Mood::Cooling);
    int changes = 0;
    Mood last = d.mood();
    for (int i = 0; i < 200; i++) {
        in.bed_c = kWarmBedC + ((i % 2) ? 0.4f : -0.4f);
        d.update(in, kDt);
        if (d.mood() != last && d.mood() != Mood::SideEye && d.mood() != Mood::Peek) changes++;
        last = d.mood();
    }
    CHECK(changes == 0);
    in.bed_c = kWarmBedC - kWarmBedHysteresisC - 0.5f;
    run(d, in, 1.0f);
    CHECK(d.mood() != Mood::Cooling);
}

TEST("eyes: a warm bed with its heater off is cooling") {
    Director d;
    DirectorInput in = idle_in();
    in.bed_c = 60.0f;
    run(d, in, 2.0f);
    CHECK(d.mood() == Mood::Cooling);
    in.bed_c = kWarmBedC - kWarmBedHysteresisC - 5.0f;
    run(d, in, 2.0f);
    CHECK(d.mood() == Mood::Neutral);
}

TEST("eyes: it sleeps at night by the clock, never with the clock unknown") {
    const float hours[] = {23.5f, 2.0f, 5.9f};
    for (float h : hours) {
        Director d;
        DirectorInput in = idle_in();
        in.clock_s = h * 3600.0f;
        run(d, in, 2.0f);
        CHECK(d.mood() == Mood::Asleep);
    }
    const float awake[] = {6.1f, 12.0f, 22.9f, -1.0f};
    for (float h : awake) {
        Director d;
        DirectorInput in = idle_in();
        in.clock_s = h < 0 ? -1.0f : h * 3600.0f;
        run(d, in, 2.0f);
        CHECK(d.mood() != Mood::Asleep);
    }
}

TEST("eyes: an event mood outranks a warm bed and the night") {
    Director d;
    print_then(d, FaceState::Done);
    DirectorInput in = idle_in(JobState::Complete);
    in.bed_c = 60.0f;
    in.clock_s = 23.5f * 3600.0f;
    run(d, in, 10.0f);
    CHECK(d.mood() == Mood::Pleased);
}

TEST("eyes: a jolt startles it, then it goes back to what it was") {
    Director d;
    DirectorInput in = idle_in();
    in.clock_s = 1.0f * 3600.0f;
    run(d, in, 2.0f);
    CHECK(d.mood() == Mood::Asleep);
    in.accel_x = 0.5f;
    run(d, in, 0.1f);
    CHECK(d.mood() == Mood::Startled);
    in.accel_x = 0.0f;
    run(d, in, kStartledS + 0.5f);
    CHECK(d.mood() == Mood::Asleep);
}

TEST("eyes: a sustained shake makes it dizzy; one jolt does not") {
    {
        Director d;
        DirectorInput in = idle_in();
        std::set<Mood> seen;
        for (int i = 0; i < 40; i++) {
            in.accel_x = (i % 2) ? 0.4f : -0.4f;
            for (const Mood m : run(d, in, 0.1f)) seen.insert(m);
        }
        CHECK(seen.count(Mood::Dizzy));
    }
    {
        Director d;
        DirectorInput in = idle_in();
        in.accel_y = 0.5f;
        auto seen = run(d, in, 0.2f);
        in.accel_y = 0.0f;
        for (const Mood m : run(d, in, 5.0f)) seen.insert(m);
        CHECK(seen.count(Mood::Startled));
        CHECK(!seen.count(Mood::Dizzy));
    }
}

TEST("eyes: small toolhead accelerations do not startle it") {
    Director d;
    DirectorInput in = idle_in();
    in.accel_x = kJoltG * 0.5f;
    const auto seen = run(d, in, 5.0f);
    CHECK(!seen.count(Mood::Startled));
}

TEST("eyes: idle beats come on the neutral background, never while asleep") {
    {
        Director d(3);
        const auto seen = run(d, idle_in(), 2.0f * kBeatMaxS + 2.0f * kPeekS);
        CHECK(seen.count(Mood::SideEye) || seen.count(Mood::Peek));
        CHECK(seen.count(Mood::Neutral));
    }
    {
        Director d(3);
        DirectorInput in = idle_in();
        in.clock_s = 2.0f * 3600.0f;
        const auto seen = run(d, in, 3.0f * kBeatMaxS);
        CHECK(seen.size() == 1 && seen.count(Mood::Asleep));
    }
}

TEST("eyes: idle beats come while the bed cools too") {
    Director d(5);
    DirectorInput in = idle_in();
    in.bed_c = 60.0f;
    const auto seen = run(d, in, 2.0f * kBeatMaxS + 2.0f * kPeekS);
    CHECK(seen.count(Mood::SideEye) || seen.count(Mood::Peek));
}

TEST("eyes: a forced mood holds through jolts and events") {
    Director d;
    d.force(Mood::Glum);
    DirectorInput in = idle_in();
    in.accel_x = 0.8f;
    const auto seen = run(d, in, 3.0f);
    CHECK(seen.size() == 1 && seen.count(Mood::Glum));
}

TEST("eyes: mood names round-trip") {
    for (int i = 0; i < kMoodCount; i++) {
        Mood m;
        CHECK(parse_mood(to_string(static_cast<Mood>(i)), &m));
        CHECK(m == static_cast<Mood>(i));
    }
    Mood m;
    CHECK(!parse_mood("cyclops", &m));
}

TEST("eyes: any picks a different look from the one showing") {
    for (int cur = 0; cur < kLookCount; cur++)
        for (int i = 0; i < 20; i++) CHECK(look_for_setting("any", i / 20.0f, static_cast<Look>(cur)) != static_cast<Look>(cur));
}

TEST("eyes: the look setting takes the four looks or any") {
    CHECK(is_look_setting("any"));
    for (const char* n : kLookNames) CHECK(is_look_setting(n));
    CHECK(!is_look_setting("cyclops"));
    CHECK(!is_look_setting(""));
    CHECK(look_for_setting("pixel", 0.9f) == Look::Pixel);
    CHECK(look_for_setting("classic", 0.0f) == Look::Classic);
    for (int cur = 0; cur < kLookCount; cur++) {
        std::set<Look> any;
        for (int i = 0; i < 100; i++) any.insert(look_for_setting("any", i / 100.0f, static_cast<Look>(cur)));
        CHECK(static_cast<int>(any.size()) == kLookCount - 1);  // every other look
    }
}

namespace {

float open_fraction(const Eye& e) {
    const float top = std::fmax(e.lid_in, e.lid_out);
    return std::fmax(0.0f, e.low - top) / e.h;
}

}  // namespace

TEST("eyes: the eyes blink now and then and are open most of the time") {
    Animator a;
    int closed = 0, open = 0;
    for (float t = 0; t < 12.0f; t += 1.0f / 30.0f) {
        const Frame f = a.step(Mood::Neutral, t, 1.0f / 30.0f, Look::Nozzle, true);
        const float o = open_fraction(f.eye[0]);
        if (o < 0.2f) closed++;
        if (o > 0.95f) open++;
    }
    CHECK(closed >= 2);
    CHECK(open > 300);
}

TEST("eyes: the pupils stay inside the eye wherever they look") {
    const Mood moods[] = {Mood::Neutral, Mood::SideEye, Mood::Glum, Mood::Startled, Mood::Cooling, Mood::Peek};
    for (const Mood m : moods) {
        for (int look = 0; look < kLookCount; look++) {
            Animator a(11);
            for (float t = 0; t < 20.0f; t += 1.0f / 30.0f) {
                const Frame f = a.step(m, t, 1.0f / 30.0f, static_cast<Look>(look), true);
                for (const Eye& e : f.eye) {
                    CHECK(std::fabs(e.px - e.cx) + e.pr <= e.w / 2 + 0.01f);
                    CHECK(std::fabs(e.py - e.cy) + e.pr <= e.h / 2 + 0.01f);
                }
            }
        }
    }
}

TEST("eyes: asleep and pleased close the eyes, as a sleeping curve and as happy arcs") {
    Animator a;
    Frame f;
    for (float t = 0; t < 1.0f; t += 0.05f) f = a.step(Mood::Asleep, t, 0.05f, Look::Nozzle, true);
    CHECK(f.eye[0].closed == Closed::Sleep && f.eye[1].closed == Closed::Sleep);
    CHECK(f.eye[0].line_yc > f.eye[0].line_y0);  // sags down
    for (float t = 0; t < 1.0f; t += 0.05f) f = a.step(Mood::Pleased, t, 0.05f, Look::Nozzle, true);
    CHECK(f.eye[0].closed == Closed::Happy);
    CHECK(f.eye[0].line_yc < f.eye[0].line_y0);  // bows up
    CHECK(f.blush);
}

TEST("eyes: side-eye lowers the lids partway and holds the pupils to one side") {
    Animator a;
    Frame f;
    for (float t = 0; t < 1.5f; t += 0.05f) f = a.step(Mood::SideEye, t, 0.05f, Look::Nozzle, true);
    for (const Eye& e : f.eye) {
        const float top = e.cy - e.h / 2;
        CHECK(e.lid_in > top + 0.3f * e.h);
        CHECK(open_fraction(e) > 0.3f);
    }
    CHECK(std::fabs(f.eye[0].px - f.eye[0].cx) > 5.0f);
    CHECK((f.eye[0].px - f.eye[0].cx) * (f.eye[1].px - f.eye[1].cx) > 0);  // both the same way
    CHECK(f.eye[1].by0 < f.eye[0].by0);  // one brow raised
}

TEST("eyes: a mood change eases the lids instead of jumping") {
    Animator a;
    Frame f;
    for (float t = 0; t < 1.0f; t += 0.05f) f = a.step(Mood::Neutral, t, 0.05f, Look::Nozzle, true);
    const float before = open_fraction(f.eye[0]);
    f = a.step(Mood::SideEye, 0.0f, 0.033f, Look::Nozzle, true);
    const float first = open_fraction(f.eye[0]);
    for (float t = 0; t < 1.0f; t += 0.05f) f = a.step(Mood::SideEye, t, 0.05f, Look::Nozzle, true);
    const float settled = open_fraction(f.eye[0]);
    CHECK(first < before);
    CHECK(first > settled + 0.05f);
}

TEST("eyes: the first frame shows the mood's pose at once") {
    Animator a;
    const Frame f = a.step(Mood::SideEye, 0.0f, 0.033f, Look::Nozzle, true);
    CHECK(open_fraction(f.eye[0]) < 0.6f);
}

TEST("eyes: hearts and dizzy change the pupils; glum sheds a tear; cooling sweats") {
    Animator a;
    Frame f = a.step(Mood::Hearts, 0.5f, 0.05f, Look::Classic, true);
    CHECK(f.pupil == Pupil::Heart);
    f = a.step(Mood::Dizzy, 0.5f, 0.05f, Look::Classic, true);
    CHECK(f.pupil == Pupil::Spiral);
    bool tear = false;
    for (float t = 0; t < 4.0f; t += 0.05f) tear = tear || a.step(Mood::Glum, t, 0.05f, Look::Nozzle, true).tear.r > 0;
    CHECK(tear);
    f = a.step(Mood::Cooling, 1.0f, 0.05f, Look::Nozzle, true);
    CHECK(f.sweat.r > 0);
    f = a.step(Mood::Neutral, 1.0f, 0.05f, Look::Nozzle, true);
    CHECK(f.sweat.r == 0 && f.tear.r == 0 && f.pupil == Pupil::Normal);
}

TEST("eyes: brows only when asked for") {
    Animator a;
    CHECK(a.step(Mood::Neutral, 0, 0.05f, Look::Nozzle, true).eye[0].brow);
    CHECK(!a.step(Mood::Neutral, 0, 0.05f, Look::Nozzle, false).eye[0].brow);
}

TEST("eyes: the motion clock keeps running after days of Idle") {
    Animator a;
    for (int i = 0; i < 600; i++) a.step(Mood::Asleep, i * 1000.0f, 1000.0f, Look::Nozzle, true);  // ~7 days
    const Frame f1 = a.step(Mood::Asleep, 0.0f, 1.0f / 60.0f, Look::Nozzle, true);
    const Frame f2 = a.step(Mood::Asleep, 0.0f, 1.0f / 60.0f, Look::Nozzle, true);
    CHECK(f1.z[0].y != f2.z[0].y);
}

TEST("eyes: peek slides the eyes away instead of jumping") {
    Animator a;
    Frame f;
    for (float t = 0; t < 1.0f; t += 1.0f / 30.0f) f = a.step(Mood::Neutral, t, 1.0f / 30.0f, Look::Nozzle, true);
    const float before = f.eye[0].cy;
    f = a.step(Mood::Peek, 0.0f, 1.0f / 30.0f, Look::Nozzle, true);
    CHECK(f.eye[0].cy - before < 30.0f);
}

TEST("eyes: peek raises the eyes from below the rim under a big clock") {
    Animator a;
    Frame f;
    for (float t = 0; t < 7.9f; t += 0.05f) {
        f = a.step(Mood::Peek, t, 0.05f, Look::Nozzle, true);
        CHECK(f.big_clock);
        if (std::fabs(t - 1.25f) < 0.01f) CHECK(f.eye[0].cy - f.eye[0].h / 2 > 230.0f);  // out of sight
        if (std::fabs(t - 4.0f) < 0.01f) CHECK(f.eye[0].cy < 200.0f);                 // risen
    }
}
