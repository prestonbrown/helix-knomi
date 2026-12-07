// SPDX-License-Identifier: GPL-3.0-or-later
//
// Diagnostics for a unit nobody can plug a cable into:
//   GET    /log                the log page (polls /api/log every 2 s)
//   GET    /api/log?since=N    {"seq":N,"text":"..."}: log text written after sequence N
//   GET    /api/coredump       the saved crash dump (ELF) as a download; 404 when there is none
//   DELETE /api/coredump       erases it (POST /api/coredump/erase does the same)
// All of them are registered in safe mode too.
#pragma once

#include "esp_http_server.h"

namespace knomi::hw {

// Copies everything the ESP log prints into a RAM ring (and still prints it on the UART).
// Call once, before the first log line worth keeping.
void log_capture_start();

void diagnostics_register(httpd_handle_t s);

}  // namespace knomi::hw
