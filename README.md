# helix-knomi

Replacement firmware for the BigTreeTech **KNOMI 2** and the Mellow **FLY-Halo** that turns them
into a print-status display you can read from across the room. It works with any Klipper
printer running Moonraker.

![Comet and Slosh faces in four states](docs/img/knomi-faces.png)

The stock KNOMI shows an animated character. helix-knomi shows what the printer is doing: one
big number for the current job, a color for its state, and smaller detail under it for when
you're standing next to the printer. You never have to touch it while it prints, which matters
on something bolted to a moving toolhead. Setup starts from a QR code on the screen, and a few
settings can be changed on the screen itself while the printer is idle.

It comes from the [HelixScreen](https://github.com/prestonbrown/helixscreen) project and
uses HelixScreen's theme colors when both are installed. You don't need HelixScreen to run it.
What changed in each release is in [CHANGELOG.md](CHANGELOG.md).

> **Status: early.** It runs daily on a KNOMI 2 on a Voron 2.4 and has been tested on a FLY-Halo.
> Please [open an issue](https://github.com/prestonbrown/helix-knomi/issues) if anything goes
> wrong, especially during first-time setup.

## Faces

There are two faces. Pick one in the settings.

| Comet | Slosh |
|:---:|:---:|
| <img src="docs/img/knomi-comet-tour.gif" width="300" alt="Comet face cycling through every state"> | <img src="docs/img/knomi-slosh-tour.gif" width="300" alt="Slosh face cycling through every state"> |
| A thick progress ring whose bright head sheds sparks. While heating it turns into a flickering ember arc. | The screen is a tank. It fills as the print goes, and the liquid tilts and sloshes when the toolhead moves, using the accelerometer on the KNOMI 2 board (the FLY-Halo has none, so its liquid stays level). |

The thin outer ring shows the color of the loaded filament (red in these captures).

## What it shows

| State | Big number | Detail | Comet | Slosh |
|---|---|---|:---:|:---:|
| **Heating** | Nozzle temperature | Target and bed temperature | <img src="docs/img/knomi-comet-heating.png" width="120" alt=""> | <img src="docs/img/knomi-slosh-heating.png" width="120" alt=""> |
| **Printing** | Percent done | Time left, layer, clock | <img src="docs/img/knomi-comet-printing.png" width="120" alt=""> | <img src="docs/img/knomi-slosh-printing.png" width="120" alt=""> |
| **Done** | Check mark, with fireworks | Print time and bed temperature | <img src="docs/img/knomi-comet-done.png" width="120" alt=""> | <img src="docs/img/knomi-slosh-done.png" width="120" alt=""> |
| **Paused** | Pause sign, pulsing amber | The reason, such as a filament runout | <img src="docs/img/knomi-comet-paused.png" width="120" alt=""> | <img src="docs/img/knomi-slosh-paused.png" width="120" alt=""> |
| **Getting ready** | The start step's progress, or the temperature while heating or soaking | The step, such as BED MESH, and the time until the print starts | <img src="docs/img/knomi-comet-meshing.png" width="120" alt=""> | <img src="docs/img/knomi-slosh-meshing.png" width="120" alt=""> |
| **Busy** | Nozzle temperature | Printer name | <img src="docs/img/knomi-comet-busy.png" width="120" alt=""> | <img src="docs/img/knomi-slosh-busy.png" width="120" alt=""> |

- **Getting ready:** with HelixScreen's HelixPrint plugin installed, the start of a print names
  each step HelixScreen sees (homing, leveling, bed mesh, heat soak, purging) with its progress and
  how long until the print starts. Percent done, time left and layers then match what HelixScreen
  shows. Without the plugin, these come from Moonraker, and a printer busy homing or leveling
  outside a print shows **Busy**.
- **Error:** a red cross and Klipper's shutdown message.
- **Offline:** shown when Moonraker can't be reached or Klipper is still starting up.
- **Idle:** a clock over one of five screensavers (starfield, fireflies, orbits, analog, eyes), which take turns by default.
- **Eyes:** a pair of eyes that blink, look around and react to the printer. They're pleased after a print finishes,
  glum after a cancel or error, sleepy late at night and sweating while the bed cools. On a KNOMI 2 a bump of the
  toolhead startles them and a shake makes them dizzy. Four looks: nozzle, layers, classic and pixel, or a different
  one each time.
- **After a print:** the Done screen stays up for at least 10 minutes (you can change this) and until the bed has cooled below 40 °C. Then the clock comes back.

<img src="docs/img/knomi-idle-clock.png" width="240" alt="Idle clock over a screensaver">

These images are real frames captured from a KNOMI 2, using its demo mode to step through the
states. Getting ready and Busy come from the simulator, which runs the same drawing code.

## Install

It runs on the BTT KNOMI 2 and the Mellow FLY-Halo, not the original KNOMI 1. Download the files
below from the [latest release](https://github.com/prestonbrown/helix-knomi/releases/latest).

### KNOMI 2 (over WiFi, no cable)

You need the KNOMI on your WiFi with BTT's stock firmware.

1. Download `helix-knomi-knomi2.bin`.
2. Open the KNOMI's address in a browser (`http://knomi.local`, or its IP from your router)
   and upload the file on the stock **Update FW** page as firmware. Never upload it as the
   filesystem: that area holds BTT's animations, and helix-knomi leaves it alone.
3. The KNOMI restarts into helix-knomi, normally at the same address, and carries over the
   WiFi it already knew. Continue with [Setup](#setup).

### FLY-Halo (USB, once)

Mellow's stock firmware has no upload page, so the first install is over USB. After that,
updates come over WiFi like on the KNOMI. You need `esptool`
(`pip install esptool`) and `helix-knomi-fly-halo-usb-full.bin`.

1. Hold the **B** button on the back of the Halo while you plug it into your computer over
   USB-C, then let go. It is now waiting for a download.
2. Back up the stock firmware first, so you can always go back (this takes about 25 minutes):
   `esptool.py --chip esp32s3 read_flash 0 0x1000000 halo-stock.bin`
3. Install: `esptool.py --chip esp32s3 write_flash 0x0 helix-knomi-fly-halo-usb-full.bin`
4. Unplug it and plug it back in **without** holding B. You should see the HelixScreen logo
   fade in, then a QR code. Continue with [Setup](#setup).

To go back to stock: hold B while plugging in, then
`esptool.py --chip esp32s3 write_flash 0x0 halo-stock.bin`.

### Coming from another KNOMI firmware (for example DiverOfDark's)

Other KNOMI firmware may use a different partition table, and then the stock **Update FW**
page path above can't work. Install over USB instead, with `esptool`
(`pip install esptool`) and `helix-knomi-knomi2-usb-full.bin`. That image carries the
bootloader and BTT's partition table along with helix-knomi, so it puts the KNOMI back on
BTT's layout. The KNOMI 2's USB-C is a CH340 on a plain serial port, so it needs no special
reset handling.

1. Hold the button on the KNOMI while you plug it into your computer over USB-C, then let go.
   It is now waiting for a download.
2. Back up what is on it first, so you can go back (this takes about 25 minutes):
   `esptool.py --chip esp32s3 read_flash 0 0x1000000 knomi-before.bin`. To go back later, put
   it in download mode the same way and run `esptool.py --chip esp32s3 write_flash 0x0 knomi-before.bin`.
3. Install: `esptool.py --chip esp32s3 write_flash 0x0 helix-knomi-knomi2-usb-full.bin`
4. Unplug it and plug it back in without holding the button. Continue with [Setup](#setup).

The image ends well before the filesystem area at 0x910000, so whatever is stored there is
left alone. It does overwrite the settings area at 0x9000, so the KNOMI forgets its WiFi and
shows the setup QR code.

### Setup

<img src="docs/img/setup-qr.png" width="200" align="right" alt="The setup QR code on the screen">

If the display doesn't know your WiFi, it shows **Scan to set up** with a QR code. Scan it with
your phone's camera (iPhone and Android both read it) and accept joining the
`helix-knomi-XXXX` network. The setup page opens by itself; if it doesn't, open
`http://4.3.2.1` in the browser (or scan the second code the screen shows once your phone has joined). Pick your WiFi, enter the password, then pick your printer.

Once it's on your WiFi without a printer, the screen shows a second QR code that opens the
settings page, and on a touch screen you can also pick the printer from the on-screen menu
(below). The display searches the network for Moonraker right after it starts, so the printer
list fills in within a minute.

<img src="docs/img/settings-phone.png" width="260" alt="The settings page on a phone">

### On the screen

While the printer is idle, the touch screen does two things. Nothing responds to touch while
the printer is busy.

- **Swipe** left or right on the clock to change the screensaver. Your pick sticks.
- **Hold** for about a second, on the clock or on the no-printer screen, to open a menu:
  printer (from the list the display found), face, screensaver and brightness. It closes
  itself after 20 seconds, or as soon as the printer starts doing something.

<img src="docs/img/menu.png" width="520" alt="The on-screen menu: main page, printer list, screensavers">

### Updates

The KNOMI checks for a new release after it starts and every six hours after that. When one is
out, the Firmware update section of `/settings` shows it with its notes. It installs only when
you press Install, and never while the printer is printing or paused. You can also upload a
`.bin` by hand at `http://<address>/`.

Each update goes into the slot that isn't running. If a new version keeps crashing or
restarting before it has proved itself, the KNOMI switches back to the previous one on its own.
That includes BTT's stock firmware after your first install. If a version that was working
starts crashing, it boots into a minimal safe mode with the update page still available, so you
can always install another version.

### Going back to stock

KNOMI 2: upload BTT's `knomi2_firmware.bin` on the helix-knomi page at `http://<address>/`.
Your stock animations are still on the KNOMI, so it comes back exactly as it was. FLY-Halo:
restore the backup you made over USB (see above).

## Settings

| Setting | |
|---|---|
| Printer | Moonraker's address and port (7125 by default) |
| Face | `comet` or `slosh` |
| Colors | `helixscreen` uses HelixScreen's theme when it has published one; anything else uses the built-in palette |
| Brightness | Backlight, 0 to 100% (25/50/75/100% from the on-screen menu) |
| Screensaver | `rotate`, or one of `starfield`, `fireflies`, `orbits`, `analog`, `eyes` |
| Eyes look | `nozzle`, `layers`, `classic`, `pixel`, or `any` for a different one each time |
| Done hold | Minimum minutes the finished-print screen stays up |
| Time zone | POSIX TZ string for the clock, for example `EST5EDT,M3.2.0,M11.1.0` or `CET-1CEST,M3.5.0,M10.5.0/3` |
| Update channel | `stable` or `beta` |

## For developers

### Desktop simulator and tests

Everything outside `firmware/` is plain C++ with no ESP-IDF dependency, so the faces, the
printer-state logic and the update policy all build and run on a desktop.

```bash
git submodule update --init
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
make -C build
./build/knomi-tests
./build/knomi-sim                                        # SDL window, looping tour of every state
./build/knomi-sim --headless --out out --seconds 40      # tour frames (PPM, 30 fps)
./build/knomi-sim --headless --out out --still printing --progress 0.47
```

### Firmware

ESP-IDF 5.5.5 with LVGL 9. The easiest way to build is the official container:

```bash
docker run --rm -u $(id -u):$(id -g) -e HOME=/tmp -v $PWD:/work -w /work/firmware \
  espressif/idf:v5.5.5 idf.py build
# image: firmware/build/helix_knomi.bin; for the FLY-Halo add -B build-halo -DKNOMI_BOARD=fly-halo
curl --data-binary @firmware/build/helix_knomi.bin http://<address>/update
```

Both boards use BTT's KNOMI 2 partition table, since an over-the-air install from BTT's stock
firmware can't change it. Board pins live in `firmware/main/board.h`. The design notes, hardware details and the reasons behind these constraints are in
[docs/DESIGN.md](docs/DESIGN.md).

### Web endpoints

The KNOMI serves these on port 80.

| Endpoint | |
|---|---|
| `GET /` , `GET /status` | Status page and firmware upload; plain-text status with a per-state frame-time table |
| `POST /update` | Raw image upload into the other slot |
| `GET/POST /api/settings` | JSON; POST takes any subset of keys and replies with the stored values |
| `GET /api/discover` | `{"scanning","probed","total","printers":[...]}`: Moonraker instances found so far, from mDNS and a sweep of port 7125 across the local /24 that runs after boot. `?scan=1` starts another sweep |
| `GET /api/wifi/scan`, `POST /api/wifi/join`, `GET /api/wifi/state`, `POST /api/restart` | Setup flow |
| `GET /api/update` | `{"current","latest","available","notes","channel","state","progress","error","printing"}` |
| `POST /api/update/check`, `POST /api/update/install` | Queue a check, or an install of the version the last check found |
| `GET /screenshot` | The last whole frame sent to the panel, as a 240x240 BMP |
| `GET /accel` | Latest accelerometer reading, plus the minimum and maximum since the previous read |
| `GET /log`, `GET /api/log?since=N` | The recent log (an 8 KiB RAM ring); the API returns `{"seq","text"}` with the text written since sequence `N`. A line logged at the same moment as another may be missing; the USB serial log has every line |
| `GET /api/coredump`, `DELETE /api/coredump`, `POST /api/coredump/erase` | Download the last crash dump (ELF, from the `coredump` partition; 404 when there is none), or erase it |

The `/log` page, linked from the status page, follows the log as the unit runs:

<img src="docs/img/log-page.png" width="600" alt="The log page">

Settings live in NVS namespace `knomi`: `mr_host`, `mr_port`, `face`, `colors`, `bright`,
`saver`, `eyes_look`, `done_hold`, `tz`, `channel`. Setting `mr_host` to `demo` runs a looping tour of
every state instead of connecting to a printer.

### Boot guard

BTT's bootloader is built with the ESP-IDF's own app rollback, which would send an image
installed from the stock firmware back to stock on its second boot. The boot guard marks the
running image valid for the bootloader at every boot and handles rollback itself, in
`src/boot_policy.h`. A new image is
pending until it has served a web page and run 90 s, or run 10 minutes on WiFi. Three crash or
power-cycle boots of a pending image, or eight restarts it made by itself, go back to the
previous slot; an image installed from the stock firmware gets the stock slot as its way back.
A confirmed image that crashes on three boots in a row starts in safe mode: WiFi, `/`,
`/status`, `/update`, `/wifi`, `/api/restart`, `/log` and `/api/coredump` only, with the display off. Restarting from
`/` or installing leaves safe mode, and so does a power cycle after five clean minutes. If safe
mode crashes on three more boots, the unit goes back to the previous slot.

### Releases

The firmware version is the `VERSION` file. Pushing a `v<VERSION>` tag runs
`.github/workflows/release.yml`, which runs the tests, builds the image, uploads it and the
`stable` and `beta` manifests to `https://releases.helixscreen.org/knomi/`, and attaches the
image to a GitHub release. Release notes come from `release-notes/v<VERSION>.md` when it
exists. Manifest format:
`{"version","tag","notes","published_at","assets":{"knomi2":{"url","sha256","size"}}}`,
written by `scripts/make-manifest.py`.

## License

GPL-3.0-or-later. Fonts: Noto Sans (SIL Open Font License, `assets/fonts/OFL.txt`).
[LVGL](https://lvgl.io) is MIT-licensed.

Other open firmware for the KNOMI 2 worth a look:
[KNOMI-NG](https://github.com/thediymaker/voron-knomi) and
[DiverOfDark/KNOMI](https://github.com/DiverOfDark/KNOMI).
