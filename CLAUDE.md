# CLAUDE.md

helix-knomi is replacement firmware that turns round 240x240 ESP32-S3 printer displays (BTT
KNOMI 2, Mellow FLY-Halo) into a Klipper/Moonraker print-status display
readable from across the room. It is a companion to [HelixScreen](https://github.com/prestonbrown/helixscreen),
never a replacement, and matches its theme colors when both are installed. Read `README.md`
(user view) and `docs/DESIGN.md` (constraints and their reasons) before changing anything.

## Commands

```bash
# Desktop: portable code, tests, simulator (no ESP-IDF needed)
git submodule update --init
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DKNOMI_SIM_SDL=OFF
make -C build knomi-tests knomi-sim
./build/knomi-tests                      # all C++ tests
python3 tests/test_posix_tz.py           # the settings page's time zone code vs tzdata (needs node)
./build/knomi-sim --headless --out DIR --still printing --progress 0.47   # one PPM frame
#   --still: printing heating attention done error idle offline preheat hot meshing soaking busy
#   --face comet|slosh  --saver NAME  --setup ap|sta (QR screens)  --menu main|printer|face|saver|eyes|brightness
#   --saver eyes --eyes-look nozzle|layers|classic|pixel --eyes-mood MOOD (holds one mood; see src/eyes.h)

# Firmware (ESP-IDF 5.5.5 in the official container); both boards share firmware/sdkconfig
docker run --rm -u $(id -u):$(id -g) -e HOME=/tmp -v $PWD:/work -w /work/firmware espressif/idf:v5.5.5 \
  bash -c 'idf.py build && idf.py -B build-halo -DKNOMI_BOARD=fly-halo build'
# -> firmware/build/helix_knomi.bin (KNOMI 2), firmware/build-halo/helix_knomi.bin (FLY-Halo)

# Install on a unit over WiFi (only when its printer is not printing or paused)
curl --data-binary @firmware/build/helix_knomi.bin http://<unit>/update
```

`firmware/sdkconfig` is generated from `firmware/sdkconfig.defaults`. After changing a default,
delete `firmware/sdkconfig` so the next build regenerates it; otherwise local builds silently
differ from CI's.

## Layout

| Path | What |
|---|---|
| `src/` | Portable C++ with no ESP-IDF: face state machine, faces and savers (LVGL), readout, menu, Moonraker protocol, settings, update manifest, boot policy, pixel renderer. Everything here builds and is tested on the desktop. |
| `firmware/main/` | ESP-IDF glue: `app_main.cpp` (startup and the UI loop), display, touch, accelerometer, WiFi and web pages (`net.cpp`, `web_settings.cpp`), discovery, updater, boot guard, `board.h` (pins per board). |
| `firmware/components/` | ESP-IDF components that compile `src/` and LVGL for the firmware. A new `src/*.cpp` goes in the root `CMakeLists.txt` and in the matching component's `CMakeLists.txt`. |
| `sim/` | Desktop simulator (`--headless` writes PPM frames; SDL window otherwise). |
| `tests/` | `knomi-tests` (TEST/CHECK from `tests/check.h`), fixtures, the time zone test. |
| `scripts/` | `make-manifest.py` (release manifests), `make-boot-logo.py`. |
| `.github/workflows/release.yml` | Tag `v<VERSION>`: tests, both boards, R2 manifests, GitHub release. |

## Constraints that must not break

- **BTT's partition table, forever.** An over-the-air install from BTT's stock firmware cannot
  change the partition table or the bootloader, so every board builds for BTT's KNOMI 2 table
  (`firmware/partitions.csv`). Never write the `spiffs` partition: it holds BTT's animations and
  keeps going back to stock lossless.
- **BTT's bootloader would roll back to stock; ours is the boot guard.** BTT's bootloader has the
  IDF's app rollback and aborts an image that never marks itself valid, so `boot_guard_early()`
  marks the running image valid at every boot. `src/boot_policy` + `firmware/main/boot_guard` do
  rollback instead:
  repeated crashes or restarts roll back, a confirmed image that crash-loops starts in safe mode.
  Never add a restart path that does not go through `boot_guard_restart()`.
- **The update page comes first.** WiFi and `/`, `/status`, `/update` start before the display or
  Moonraker code and work in safe mode. The root page is self-contained for that reason.
- **One task owns LVGL**: the UI task on core 1 in `app_main.cpp`. The web server, discovery and the
  Moonraker websocket run on other tasks and hand data over through `LatestSlot` or a mutex. Never
  touch LVGL from them.
- **Task watchdog: 10 s, then panic** (and the boot guard counts it). The UI loop never blocks
  near that.
- **Boot-time settings** (`mr_host`, `mr_port`, `face`, `done_hold_min`) restart the unit when the
  stored value differs from `applied` in the UI loop. Those automatic restarts count toward the
  boot guard's cap and can roll an image back. Write settings with `settings_update()` and mirror
  into `applied` only after the write succeeded; a menu or gesture change that needs a restart
  schedules a planned one.
- **Touch only at rest.** Gestures and the on-screen menu work only in Idle and Offline. Nothing
  responds to touch while the printer is busy: the display may be on a moving toolhead.
- **Network budget.** lwIP has 20 sockets shared by the web server (a phone opens several), the
  Moonraker websocket, captive DNS, the updater and discovery, and a 10-entry ARP table. Keep
  discovery's probe window small.
- **The setup network lives at 4.3.2.1 (`kSetupIp`), never a private range.** Current Android
  skips its captive-portal check when `connectivitycheck.gstatic.com` resolves to a private
  address and reports "no internet" instead of a sign-in page (AOSP NetworkMonitor). Unknown
  paths answer `302` to an absolute `http://4.3.2.1/setup` with a non-empty body. DHCP option 114
  is useless without https, so it isn't sent.
- **The panel cannot be read back.** `/screenshot` serves a copy of the last whole frame; use it
  (and the simulator) to see the screen.

## Boards

`board.h` holds each board's pins, its touch transform and `BOARD_ASSET`, the key a board takes
from the release manifest. Adding a board means a `board.h` block, a build in `release.yml`, and an
asset key in the manifest.

- **KNOMI 2:** USB-C is a CH340 on UART0. Installs over the air from stock (`README.md`).
- **FLY-Halo:** USB-C is the S3's native USB-Serial/JTAG. Opening that serial port resets the chip;
  `esptool --after hard_reset` can leave it in download mode, so use `--after watchdog_reset`. Its
  stock firmware has no upload page, so the first install is over USB with the full image the
  release publishes. No accelerometer.

## Working on it

- Test first for logic in `src/`; break the line a new test pins once and see it fail. UI changes
  get a simulator still before and after (`--still`, `--setup`, `--menu`).
- Never install on a unit whose printer is printing or paused; check Moonraker's
  `print_stats.state` right before each install.
- Web pages are C++ raw strings; after editing their scripts, fetch the served page and run
  `node --check` on the extracted `<script>` blocks.
- Releases: bump `VERSION`, write `release-notes/v<VERSION>.md`, add the same text at the top of
  `CHANGELOG.md` under `## <VERSION> (<date>)`, push, tag `v<VERSION>`. Units never
  install by themselves; the settings page offers the update.
- The HelixScreen side: it publishes the `helixscreen`/`theme` Moonraker record this firmware reads
  for colors and, optionally, its time zone (`tz`), and its HelixPrint plugin broadcasts
  `notify_helix_companion_status` (start phase, progress, time left, layers). Format and fallbacks:
  `docs/DESIGN.md`, "The HelixScreen link".

## Code style

- `// SPDX-License-Identifier: GPL-3.0-or-later` on every source file.
- Comments explain the code as it is now. History belongs in commit messages.
- `kConstantName` for constants. No exceptions in firmware code.
- Commit with explicit paths (`git commit -- <paths>`), never `git add -A`.
- User-facing text (README, web pages, release notes): plain sentences, American spelling.
