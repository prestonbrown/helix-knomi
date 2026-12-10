# helix-knomi: design

Replacement firmware for the BigTreeTech KNOMI 2 that turns it into a glanceable print-status
companion for a Klipper printer. Owners asked for it after seeing HelixScreen's K-Touch port.
Agreed with Preston on 2026-11-28.

## Intent

The KNOMI sits on a moving toolhead. Its job is to tell you what the printer is doing from
across the room: is it heating, how far along is the print, does it need you, is it done.
Standing at the printer you can read more detail, but nothing needs a touch.

People buy KNOMIs for the animation and personality, so motion and fun are a goal, not
decoration. The stock "pet" character goes; the fun comes from animated faces, state
transitions and screensavers.

## Goals

- **Readable at 2 to 3 meters.** One huge reading plus a state color and motion. Words and
  small figures are for people standing at the printer.
- **No touch during use.** Touch is for setup only. Touching a moving toolhead is a bad idea.
- **Fun.** Animated faces, animated transitions between states, a celebration when a print
  finishes, screensavers when idle.
- **Themes.** A theme is two independent choices: the **face** (how state is drawn) and the
  **colors**. Ship two faces: Comet ring (default) and Slosh.
- **Companion to HelixScreen.** Colors match HelixScreen's theme by default when both are
  installed.
- **Installs over the air from the stock firmware**, with no USB, because most owners can't
  easily reach the port.

## Non-goals

- Replacing HelixScreen or any main screen. No printer control.
- KNOMI 1. It is a classic ESP32 with no touch screen and no accelerometer, so it would need its own
  build, display driver and button-only setup.
- The camera header (OV2640).

## Anti-goals (failure even if it works)

- **A unit that needs USB to recover.** Every image we ship must bring its own update page up
  early and keep it up when Klipper or Moonraker is broken.
- **Needing HelixScreen.** The KNOMI must work fully on a printer that runs KlipperScreen,
  Mainsail only, or no screen at all.
- **A face that reads only up close.** If the 3 m view does not tell you the state, it failed.

## Hardware (KNOMI 2, from BTT's schematic)

| Part | Detail |
|---|---|
| SoC | ESP32-S3R8: 8 MB in-package PSRAM, 16 MB SPI flash |
| Display | 1.28" round, 240x240, GC9A01 over SPI |
| Touch | Capacitive, I2C (TP_INT, TP_RST) |
| Accelerometer | LIS2DW12 on I2C |
| Other | OV2640 camera header (unused), CH340 USB-UART on USB-C, 5 V in |

Pin map: take it from the schematic (`bigtreetech/KNOMI`, `KNOMI2/Hardware`) and confirm on
the device with a probe image (color bars, touch ID read, accelerometer WHO_AM_I).

Our test unit is at 192.168.1.246 (`KNOMI.local`), on the Voron 2.4's toolhead, running stock
firmware pointed at 192.168.1.112. Its chip has not been read over USB. The stock firmware
binary BTT publishes is an S3 image (chip id 9).

## Hard constraints from over-the-air install

BTT's published KNOMI 2 partition table (`knomi2_partitions.bin`):

| Name | Type | Offset | Size |
|---|---|---|---|
| nvs | data/nvs | 0x9000 | 20 KB |
| otadata | data/ota | 0xe000 | 8 KB |
| app0 | app/ota_0 | 0x10000 | 4.5 MB |
| app1 | app/ota_1 | 0x490000 | 4.5 MB |
| spiffs | data/spiffs | 0x910000 | 6.9 MB |
| coredump | data/coredump | 0xff0000 | 64 KB |

- An OTA install cannot change the partition table or the bootloader. **We keep BTT's table
  forever** and build our image to it: the app fits a 4.5 MB slot (target: under 2 MB).
- **We never write the `spiffs` partition.** It holds the stock firmware's GIFs, so leaving
  it alone makes going back to stock lossless: upload BTT's `knomi2_firmware.bin` through our
  update page. Fonts and images are compiled into the app; settings live in NVS.
- **The bootloader stays BTT's: ESP-IDF v4.4.5** (from its strings). Proven 2026-11-28 on an
  ESP32-S3R8 board (the K-Touch, same chip, PSRAM and flash) carrying BTT's bootloader and
  partition table byte for byte: our IDF 5.5.5 probe booted from app0, wrote app1 through the
  OTA API and booted from it, then installed a different build over HTTP into app0 and booted
  that. Both directions of the slot switch work.
- The stock bootloader has the ESP-IDF's app rollback (Arduino-ESP32 2.x builds it with
  `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`). The stock updater marks a new image NEW, the
  bootloader makes it PENDING_VERIFY on its first boot and ABORTED on the next, and then boots
  the other slot. Our app is built without that option, so the boot guard calls
  `esp_ota_mark_app_valid_cancel_rollback()` at every boot and does rollback itself. Our app
  must be robust on its own: update page up before the display or Moonraker code runs, and
  never blocked behind Moonraker.
- The first install goes through the stock web page's "Update FW" upload: a multipart POST to
  `/update` (KNOMI-NG documents `curl -F "MD5=<md5>" -F "firmware=@fw.bin;filename=firmware"
  http://<knomi>/update`). Later installs use our page: a raw POST of the image to `/update`.
- WiFi: the probe joins with credentials esp_wifi already holds in NVS (`nvs.net80211`). KNOMI-NG
  reports that recent stock firmware keeps its own format, so on a real KNOMI expect the setup
  access point on first boot.

### Prior art

Other open firmwares for the KNOMI 2, for comparison and pin cross-checks:
[KNOMI-NG](https://github.com/thediymaker/voron-knomi) (MIT, Arduino; drawn eyes, thumbnail
progress, Box Turtle screen; keeps the stock table and installs over stock OTA),
[DiverOfDark/KNOMI](https://github.com/DiverOfDark/KNOMI) (its own partition table), and
[knomi-toolchanger](https://github.com/PrintStructor/knomi-toolchanger). None aims at reading
from across the room, theme matching with a main screen, or accelerometer-driven faces.

## Architecture

Its own repo with its own ESP-IDF version, releases and CI. No code shared with HelixScreen
or `firmware/helixscreen-esp32`; nothing in one repo's gates can break the other.

- **ESP-IDF + LVGL 9**, plain C++. No XML engine. Faces draw on LVGL canvases or custom
  draw callbacks.
- **Display**: GC9A01 over SPI with DMA, full-frame double buffers in PSRAM (240x240 RGB565
  is 115 KB a frame). Target 30 fps or better during animation, lower when static.
- **Moonraker client**: a small websocket JSON-RPC client. Subscribes to:
  - `print_stats` (state, filename, print_duration, message, info.current_layer and
    info.total_layer)
  - `display_status` (progress), `virtual_sdcard` (progress, is_active)
  - `extruder` and `heater_bed` (temperature, target)
  - `webhooks` (Klippy state and message)
  - the active spool's color through Spoolman (`notify_active_spool_set`), when Spoolman is
    present
- **State model**: one small struct the faces read, updated on the main loop. The face never
  sees JSON.
- **Accelerometer**: LIS2DW12 sampled at about 100 Hz, low-pass filtered, fed to faces that
  want motion (Slosh). Faces that don't want it ignore it.
- **Desktop simulator**: the same UI built for LVGL's SDL driver at 240x240 with a round
  mask, with a fake printer that steps through every state and a fake accelerometer. Faces
  are designed and tested here; flashing is for hardware questions only.

## States

Each state has one reading for 3 m and small print for people at the printer.

| State | From across the room | Up close |
|---|---|---|
| Heating | Ring fills toward target, warm color, flame shimmer; big current temperature. A start step that is not heating (bed mesh, leveling) shows its own progress in the ring and the big number | Nozzle and bed, current and target; the PRINT_START step and time until the print starts |
| Printing | Progress ring in the theme's primary color; big percent | Time left, finish time, layer N/M |
| Needs you | Warning color, slow pulse, big pause glyph | Klipper's pause reason or message |
| Error / shutdown | Danger color fill, big X | Klipper's message |
| Done | Success color, check mark, short fireworks burst | Elapsed time, bed cooling |
| Idle | Screensaver | Clock, printer name |
| No connection | Dim, quiet icon, nothing alarming | Address it is trying |

- **Done** stays up until 10 minutes have passed and the bed has cooled below 40 C, or
  a new job starts, then goes to the screensaver.
- **Idle** goes straight to the screensaver. Anything heating brings the status face back.
- **Getting ready**: while Klipper reports printing and the print has not moved, HelixScreen's
  PRINT_START phase (homing, leveling, bed mesh, soak, purge) shows on the Heating face. Without
  HelixScreen, only a heater still climbing shows there.
- **Busy**: Klipper's `idle_timeout` state "Printing" outside a print (homing or leveling
  between prints) leaves Idle after 2 s and shows "BUSY" on the Heating face, so touch is off
  while the toolhead may move.
- A thin outer rim shows the loaded filament's color when known.
- Text stays inside the clear circle: inside the Comet ring while it shows, inside the rim
  otherwise. Each small line gets the circle's width at its height; one wider than that
  scrolls. A big number that would reach the ring (three-digit temperatures, 100%) drops from
  84 px to 64 px. On Slosh, where the liquid rises behind the text, every line has a dark
  outline and is drawn opaque.
- State changes animate; for example, a pause drains the ring color to the warning color.

"Needs you" covers `print_stats.state == paused` and Klipper prompts. The reason comes from
`print_stats.message` or the pause macro's response. AFC and Happy Hare error detail is a
later addition.

Time left: HelixScreen's own estimate while its companion status is live (below). Otherwise a
progress-based estimate from `print_duration / progress`, falling back to the file's slicer
estimate early in the print, a deliberate small port of the rule.

## Themes

**Faces** (the reference is `face-mockup.html` in this directory, an animated mockup):

- **Comet ring** (default): thick progress ring with a glowing head that sheds sparks; calm
  center for the number.
- **Slosh**: the whole face is a tank; fill height is progress; the surface tilts and waves
  with the toolhead's real acceleration from the LIS2DW12.

A face is one class behind a small interface (draw the current state; react to a state
change; optional accelerometer input), so new faces are additive.

**Colors**: a palette of semantic slots: `primary`, `secondary`, `success`, `warning`,
`danger`, `info`, background and text. States map onto slots: printing uses `primary`, done
`success`, needs you `warning`, error `danger`, idle accents `info`. Heating has no slot and
uses a fixed warm hue tinted toward `warning`.

Color sources, chosen in settings:

1. **Match HelixScreen** (default). Read from Moonraker (below). With no entry, fall back to
   the built-in palette. Keep the last palette seen in NVS so a reboot while HelixScreen is off
   doesn't change colors.
2. One of the KNOMI's own palettes.

## The HelixScreen link

HelixScreen writes its active theme palette to Moonraker's database whenever the theme or
dark/light mode changes:

- namespace `helixscreen`, key `theme`
- value: `{"version": 1, "mode": "dark"|"light", "primary": "#RRGGBB", "secondary": ...,
  "success": ..., "warning": ..., "danger": ..., "info": ..., "screen_bg": ..., "text": ...}`

The record may also carry `"tz"`: the POSIX TZ string of the zone HelixScreen itself runs in.

Moonraker sends no notification when a database item changes, so the KNOMI reads the entry
on connect, on `notify_klippy_ready`, and every 60 seconds. The contract is documented in both
repos; `version` lets either side evolve it.

**Companion status** (live print figures). HelixScreen's app posts its own view of the print to
its HelixPrint Moonraker plugin, which broadcasts it to every websocket client as
`notify_helix_companion_status` with params `[status]`:

`{"version":1, "phase":"BED_MESH"|null, "phase_progress":0-100, "phase_message":"...",
"preprint_remaining_s":int|null, "progress":0-100, "eta_s":int|null, "layer":int|null,
"layers":int|null}`

`phase` is HelixScreen's PrintStartPhase name, null outside PRINT_START. `progress` is the
percent HelixScreen displays. The app sends on change and every 15 s during a print; the plugin
rebroadcasts an unchanged status at most every 10 s. On connect the KNOMI calls
`server.helix.companion_status` with no params and gets `{"status": last or null}`, null when
the plugin's copy is over 60 s old. Fallbacks: without the plugin the method does not exist,
and 45 s after the last status the KNOMI drops HelixScreen's figures; either way progress,
time left and layers come from Moonraker as before, and the phase is unknown.

HelixScreen side: one writer hooked to theme changes, fed from `ThemePalette`
(`include/theme_manager.h`). Tracked as prestonbrown/helixscreen#2216.

## Diagnostics

- `/log` and `/api/log`: an `esp_log_set_vprintf` hook copies every log line into an 8 KiB RAM
  ring as well as the UART. The hook never blocks and never logs: it formats into a static
  buffer under a try-lock and drops the line when the lock is busy. Pages poll it; no
  websocket, for the socket budget.
- `/api/coredump`: core dumps go to BTT's `coredump` partition (ELF, crc32). A crash is still a
  panic reset, so the boot guard counts it as before.
- Both work in safe mode.

## Setup (touch allowed here)

1. First boot with no WiFi: start an access point named `helix-knomi-XXXX`; the face shows the
   AP name and a QR code for it.
2. The setup page (captive portal) picks the WiFi network, then lists Moonraker instances
   found over mDNS, with manual host and port entry as a fallback.
3. The settings page stays reachable at `http://helix-knomi-XXXX.local`: printer, face,
   colors, brightness, screensaver choice, firmware update.

Touch on the device is limited to setup and recovery: for example, a long press at boot
restarts the access point.

## Idle screensavers

Rewritten for a 240px circle, using HelixScreen's screensavers as inspiration. They are
re-implemented here, not shared. `src/screensaver.h` holds the base class, the name registry
and "rotate"; each saver lives in `src/savers/`. A face owns one saver, chosen by name
(`Face::set_screensaver`, default "rotate"), builds it between the background and the
state widgets, and ticks it every frame. A saver shows itself only in Idle.

| Name | Look | Clock readout |
|---|---|---|
| fireflies | Glowing dots drifting on loose loops | digital |
| starfield | Stars stream out of the center and streak to the rim | digital |
| analog | Tick-mark dial, hour and minute hands, continuously sweeping second hand | hidden |
| orbits | Three faint rings with small bodies and short trails circling at different speeds | digital |
| eyes | Two flat eyes with pupils and brows that blink, look around and change mood | small, its own |

"rotate" builds all five and cross-fades (1.2 s) to the next after 10 minutes of Idle time.
Savers draw with a few small moving objects or one draw callback, with no full-screen
effects, to stay light on the SPI panel. `FaceModel::clock_s` carries local seconds since
midnight for the analog dial.

Simulator: `knomi-sim --headless --still idle --frames --seconds 20 --saver analog --out DIR`
(`--rotate-every S` shortens the rotation).

### Eyes

A KNOMI-style character, drawn flat in the theme's primary color. Three parts, all portable:

- `src/eyes.h` **Director** picks the mood from the face state, the job, the bed, the clock and
  the accelerometer (`FaceModel::accel_x/y`). Event moods outrank background ones:
  pleased (hearts first) for 3 minutes of Idle after Done, glum for 5 after a cancel or error
  seen happen, then cooling (bed from 32 °C until it drops under 30; Done hands over under 40),
  then asleep (23:00 to 06:00), then neutral. A minute Offline (the printer switched off)
  forgets the cancel, error or finished print; a firmware restart is quicker than that.
  A jolt over 0.2 g startles it from any of them; 1.2 s of shaking makes it dizzy. Side-eye
  and peek beats come every 20 to 40 s on the neutral or cooling background.
- **Animator** turns a mood into a frame: a mood is a pose of lids, brows and pupils that the
  eyes ease into, plus random blinks and darting, held gazes. Every look draws every pose.
- `src/eyes_draw.h` rasterizes a frame with signed distances (anti-aliased, no LVGL), and
  `advance()` names the parts that moved, so the saver invalidates only those. The frame the
  saver keeps is the one on screen; motion too small to redraw waits until it adds up.

The look (`eyes_look`: nozzle, layers, classic, pixel, any) changes live. The saver draws its
own small clock under the eyes and keeps the readout's printer name; Peek hides the name
(`IdleReadout::Nothing`) for a large clock above the rising eyes.

## Order of work (riskiest first)

1. **Simulator + Comet ring on fake data.** Proves the face design and the state model with no
   hardware.
2. **Image size**: build the full app skeleton (WiFi, Moonraker client, LVGL, two faces) and
   measure it against the 4.5 MB slot.
3. **Boot on BTT's bootloader**: a throwaway image that shows a test pattern and brings up our
   update page, nothing else. Install it over the stock "Update FW" page on the test unit,
   then replace it from our own update page. Only after this works does anything else
   go onto the device.
4. **Display throughput** on the device: SPI clock, DMA, fps for each face. The probe's main
   loop measured 12 to 14 frames per second on the K-Touch (no SPI panel attached there), so
   rendering cost needs profiling on the real KNOMI: shadows, full-screen redraws and the
   loop's own delay are the first suspects.
5. Moonraker live data, Slosh with the real accelerometer, setup portal, themes, the
   HelixScreen theme writer.
6. Screensavers, release packaging, user install docs.

Every OTA onto the test unit (it is on the Voron's toolhead) is announced and confirmed with
Preston first, and never while the Voron is printing.

## Left to the builder

- Pin assignments and SPI clock (from the schematic, confirmed on device).
- Filesystem in the `spiffs` partition (LittleFS is the obvious choice).
- Font choice and sizes, within the rule that the big reading is about 80 to 90 px tall.
- Exact animation timings and colors of the built-in palettes.
- License: GPL-3.0-or-later to match HelixScreen, unless Preston says otherwise.
