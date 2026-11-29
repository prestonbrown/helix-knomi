// SPDX-License-Identifier: GPL-3.0-or-later
//
// Over-the-air updates from the release server. A worker task fetches the channel's
// manifest over HTTPS after boot and every six hours, and installs only when a request
// arrives (the web page's Install button): the unit never installs by itself. An install
// streams the asset into the other OTA slot, checks its size and SHA-256 against the
// manifest, arms the boot guard, selects the slot and restarts. It is refused while the
// printer is printing or paused.
#pragma once

#include <string>

namespace knomi::hw {

struct UpdateStatus {
    std::string current;       // the running version
    std::string latest;        // newest version the last check found; empty before one succeeds
    std::string notes;         // release notes of `latest`
    std::string channel;       // the channel the last check used
    std::string state;         // idle | checking | downloading | verifying | installing | error
    std::string error;         // set while state is "error"
    int progress = 0;          // 0..100 while downloading
    bool available = false;    // latest is newer than current
    bool printer_busy = false; // an install would be refused
};

// Starts the worker task. Call once, after net_start().
void updater_start();

UpdateStatus updater_status();

// Queues a check; false when a check or install is already running.
bool updater_request_check();

// Queues an install of the version the last check found. Returns "" when queued, else why
// not (nothing newer, already busy, printer printing).
std::string updater_request_install();

// The main loop sets this each frame from the printer snapshot: true while printing or paused.
void updater_set_printer_busy(bool busy);

// True when a check found a newer version than the one running; a face can show a dot.
bool updater_update_available();

// What the main loop last set: true while printing or paused.
bool updater_printer_busy();

// One firmware write at a time, whether a release download or an upload from the update
// page. Use OtaLock rather than these two directly.
bool updater_ota_try_lock();
void updater_ota_unlock();

// Holds the firmware-write lock for a scope. keep() leaves it held for good, once an image
// is selected and a restart is coming.
class OtaLock {
public:
    OtaLock() : held_(updater_ota_try_lock()) {}
    ~OtaLock() {
        if (held_) updater_ota_unlock();
    }
    OtaLock(const OtaLock&) = delete;
    OtaLock& operator=(const OtaLock&) = delete;
    explicit operator bool() const { return held_; }
    void keep() { held_ = false; }

private:
    bool held_;
};

}  // namespace knomi::hw
