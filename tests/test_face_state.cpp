// SPDX-License-Identifier: GPL-3.0-or-later
#include <cmath>
#include <string>

#include "check.h"
#include "face_state.h"

using namespace knomi;

namespace {

PrinterSnapshot ready() {
    PrinterSnapshot s;
    s.klippy = KlippyState::Ready;
    s.nozzle = s.bed = 24.0f;
    return s;
}

PrinterSnapshot printing(float progress) {
    PrinterSnapshot s = ready();
    s.job = JobState::Printing;
    s.progress = progress;
    s.nozzle = s.nozzle_target = 215.0f;
    s.bed = s.bed_target = 60.0f;
    return s;
}

PrinterSnapshot complete(float bed) {
    PrinterSnapshot s = printing(1.0f);
    s.job = JobState::Complete;
    s.nozzle_target = s.bed_target = 0.0f;
    s.bed = bed;
    return s;
}

}  // namespace

TEST("no Moonraker, or Klippy still starting, is Offline") {
    FaceStateMachine m;
    PrinterSnapshot s;
    CHECK(m.update(s, 0) == FaceState::Offline);
    s.klippy = KlippyState::Startup;
    CHECK(m.update(s, 1) == FaceState::Offline);
}

TEST("Klippy shutdown is Error even mid-print") {
    FaceStateMachine m;
    PrinterSnapshot s = printing(0.4f);
    s.klippy = KlippyState::Shutdown;
    CHECK(m.update(s, 0) == FaceState::Error);
}

TEST("the start macro's heat-up is Heating, the print itself is Printing") {
    FaceStateMachine m;
    PrinterSnapshot s = printing(0.0f);
    s.nozzle = 150.0f;
    CHECK(m.update(s, 0) == FaceState::Heating);
    s.nozzle = 213.0f;  // within the 3 C margin
    CHECK(m.update(s, 1) == FaceState::Printing);
    s = printing(0.3f);
    s.nozzle = 190.0f;  // a mid-print temperature change is not a heat-up
    CHECK(m.update(s, 2) == FaceState::Printing);
}

TEST("paused is Attention") {
    FaceStateMachine m;
    PrinterSnapshot s = printing(0.5f);
    s.job = JobState::Paused;
    CHECK(m.update(s, 0) == FaceState::Attention);
}

TEST("Done holds until both the hold time has passed and the bed is cool") {
    FaceStateConfig cfg;
    cfg.done_hold_s = 600.0f;
    cfg.done_bed_cool_c = 40.0f;
    FaceStateMachine m(cfg);
    m.update(printing(0.99f), 0);
    CHECK(m.update(complete(60.0f), 10) == FaceState::Done);
    CHECK(m.update(complete(35.0f), 609) == FaceState::Done);   // cool, but too soon
    CHECK(m.update(complete(45.0f), 700) == FaceState::Done);   // late, but bed warm
    CHECK(m.update(complete(39.0f), 701) == FaceState::Idle);
    CHECK(m.update(complete(39.0f), 702) == FaceState::Idle);   // stays expired
}

TEST("Done survives Klipper going back to standby, and a new job ends it") {
    FaceStateMachine m;
    m.update(printing(0.99f), 0);
    CHECK(m.update(complete(60.0f), 1) == FaceState::Done);
    PrinterSnapshot standby = complete(55.0f);
    standby.job = JobState::Standby;
    CHECK(m.update(standby, 5) == FaceState::Done);
    CHECK(m.update(printing(0.0f), 6) == FaceState::Printing);
}

TEST("a reconnect to a print finished long ago does not replay Done") {
    FaceStateConfig cfg;
    cfg.done_hold_s = 600.0f;
    FaceStateMachine m(cfg);
    m.update(printing(0.99f), 0);
    m.update(complete(30.0f), 1);
    CHECK(m.update(complete(30.0f), 700) == FaceState::Idle);
    PrinterSnapshot lost = complete(30.0f);
    lost.klippy = KlippyState::Disconnected;
    lost.job = JobState::Standby;  // what the protocol reports while disconnected
    CHECK(m.update(lost, 800) == FaceState::Offline);
    CHECK(m.update(complete(30.0f), 801) == FaceState::Idle);
}

TEST("the first Complete seen after boot is not a new finish") {
    FaceStateMachine m;
    CHECK(m.update(complete(30.0f), 0) == FaceState::Idle);
}

TEST("a print that finished during an outage still celebrates") {
    FaceStateMachine m;
    m.update(printing(0.9f), 0);
    PrinterSnapshot lost = printing(0.9f);
    lost.klippy = KlippyState::Disconnected;
    lost.job = JobState::Standby;
    m.update(lost, 10);
    CHECK(m.update(complete(55.0f), 20) == FaceState::Done);
}

TEST("idle preheat shows Heating, otherwise Idle") {
    FaceStateMachine m;
    PrinterSnapshot s = ready();
    CHECK(m.update(s, 0) == FaceState::Idle);
    s.bed_target = 100.0f;
    CHECK(m.update(s, 1) == FaceState::Heating);
}

TEST("state_since_s moves only when the state changes") {
    FaceStateMachine m;
    m.update(printing(0.1f), 5);
    m.update(printing(0.2f), 9);
    CHECK(m.state_since_s() == 5.0f);
}

TEST("time left: slicer estimate early, progress-based later") {
    PrinterSnapshot s = printing(0.02f);
    s.print_duration_s = 30.0f;
    s.slicer_estimate_s = 3600.0f;
    CHECK(time_left_s(s) == 3570.0f);
    s.progress = 0.5f;
    s.print_duration_s = 2000.0f;
    CHECK(std::fabs(time_left_s(s) - 2000.0f) < 0.01f);
    PrinterSnapshot none = printing(0.0f);
    CHECK(time_left_s(none) < 0.0f);
}

TEST("a preheated idle printer stays on the temperature screen until its heaters are off") {
    FaceStateMachine m;
    PrinterSnapshot s = ready();
    s.nozzle_target = 260.0f;
    s.bed_target = 100.0f;
    s.nozzle = 150.0f;
    CHECK(m.update(s, 0) == FaceState::Heating);
    s.nozzle = 260.4f;
    s.bed = 100.2f;
    CHECK(m.update(s, 1) == FaceState::Heating);  // at temperature, still worth showing
    s.nozzle_target = s.bed_target = 0.0f;
    CHECK(m.update(s, 2) == FaceState::Idle);
}

TEST("at_temperature is true once every heater with a target is within the margin") {
    PrinterSnapshot s = ready();
    CHECK(!at_temperature(s));  // no targets: nothing to be at
    s.nozzle_target = 260.0f;
    s.nozzle = 250.0f;
    CHECK(!at_temperature(s));
    s.nozzle = 258.0f;
    CHECK(at_temperature(s));
    s.bed_target = 100.0f;
    s.bed = 60.0f;
    CHECK(!at_temperature(s));
}

TEST("a HelixScreen start phase is Heating even at temperature, until the print moves") {
    FaceStateMachine m;
    PrinterSnapshot s = printing(0.0f);
    s.phase = "BED_MESH";
    CHECK(m.update(s, 0) == FaceState::Heating);
    s.phase = "COMPLETE";
    CHECK(m.update(s, 1) == FaceState::Printing);
    s.phase.clear();
    CHECK(m.update(s, 2) == FaceState::Printing);
}

TEST("a busy printer outside a print leaves Idle once the work lasts") {
    FaceStateMachine m;
    PrinterSnapshot s = ready();
    CHECK(m.update(s, 0) == FaceState::Idle);
    s.busy = true;
    CHECK(m.update(s, 1) == FaceState::Idle);  // a quick command does not flash the face
    CHECK(m.update(s, 1 + kBusyAfterS - 0.1f) == FaceState::Idle);
    CHECK(m.update(s, 1 + kBusyAfterS) == FaceState::Heating);
    s.busy = false;
    CHECK(m.update(s, 10) == FaceState::Idle);
    s.busy = true;
    CHECK(m.update(s, 11) == FaceState::Idle);  // the wait starts again
}

TEST("HelixScreen's time left wins over the progress-based figure") {
    PrinterSnapshot s = printing(0.5f);
    s.print_duration_s = 1000.0f;
    CHECK(std::fabs(time_left_s(s) - 1000.0f) < 0.01f);
    s.eta_s = 420.0f;
    CHECK(std::fabs(time_left_s(s) - 420.0f) < 0.01f);
}

TEST("start phases read as short labels") {
    CHECK(std::string(phase_label("BED_MESH")) == "BED MESH");
    CHECK(std::string(phase_label("QGL")) == "LEVELING");
    CHECK(std::string(phase_label("Z_TILT")) == "LEVELING");
    CHECK(std::string(phase_label("HEATING_BED")) == "HEATING BED");
    CHECK(std::string(phase_label("INITIALIZING")) == "STARTING");
    CHECK(std::string(phase_label("MOTOR_SYNC")) == "SYNCING MOTORS");
    CHECK(std::string(phase_label("SOMETHING_NEW")) == "PREPARING");
    CHECK(is_heating_phase("SOAKING") && is_heating_phase("HEATING_CHAMBER"));
    CHECK(!is_heating_phase("HOMING"));
}

TEST("work that is not heating reads as its own progress, a heating phase as the heater") {
    PrinterSnapshot s = printing(0.0f);
    s.phase = "BED_MESH";
    s.phase_progress = 47;
    CHECK(shows_work(s));
    CHECK(std::fabs(work_fraction(s) - 0.47f) < 0.001f);
    s.phase_progress = -1;
    CHECK(shows_work(s));
    CHECK(work_fraction(s) < 0.0f);
    s.phase = "HEATING_BED";
    s.phase_progress = 40;
    CHECK(!shows_work(s));
    CHECK(work_fraction(s) < 0.0f);
    PrinterSnapshot busy = ready();
    busy.busy = true;
    CHECK(shows_work(busy));
    busy.phase_progress = 100;
    CHECK(std::fabs(work_fraction(busy) - 1.0f) < 0.001f);
}

TEST("homing after a finished or cancelled print is busy too") {
    FaceStateMachine m;
    PrinterSnapshot s = ready();
    s.job = JobState::Cancelled;
    s.busy = true;
    CHECK(busy_outside_print(s));
    CHECK(m.update(s, 0) == FaceState::Idle);
    CHECK(m.update(s, kBusyAfterS) == FaceState::Heating);
    s.job = JobState::Printing;
    CHECK(!busy_outside_print(s));
}

TEST("a start phase left over from another print does not show outside one") {
    PrinterSnapshot s = ready();
    s.phase = "BED_MESH";
    CHECK(!in_start_phase(s));
    s.job = JobState::Printing;
    CHECK(in_start_phase(s));
}
