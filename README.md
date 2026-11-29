# helix-knomi

Replacement firmware for the BigTreeTech **KNOMI 2** that turns it into a print-status display
you can read from across the room. It works with any Klipper printer running Moonraker.

![Comet and Slosh faces in four states](docs/img/knomi-faces.png)

The stock KNOMI shows an animated character. helix-knomi shows what the printer is doing: one
big number for the current job, a color for its state, and smaller detail under it for when
you're standing next to the printer. You never have to touch it, which matters on something
bolted to a moving toolhead. Setup and settings are web pages you open on your phone.

It comes from the [HelixScreen](https://github.com/prestonbrown/helixscreen) project and
uses HelixScreen's theme colors when both are installed. You don't need HelixScreen to run it.

> **Status: v0.1.0, early.** It runs daily on one KNOMI 2 on a Voron 2.4. First-time setup on
> a fresh unit has had very little testing so far, so please
> [open an issue](https://github.com/prestonbrown/helix-knomi/issues) if anything goes wrong.

## Faces

There are two faces. Pick one in the settings.

| Comet | Slosh |
|:---:|:---:|
| <img src="docs/img/knomi-comet-tour.gif" width="300" alt="Comet face cycling through every state"> | <img src="docs/img/knomi-slosh-tour.gif" width="300" alt="Slosh face cycling through every state"> |
| A thick progress ring whose bright head sheds sparks. While heating it turns into a flickering ember arc. | The screen is a tank. It fills as the print goes, and the liquid tilts and sloshes when the toolhead moves, using the accelerometer on the KNOMI 2 board. |

The thin outer ring shows the color of the loaded filament (red in these captures).

## What it shows

| State | Big number | Detail | Comet | Slosh |
|---|---|---|:---:|:---:|
| **Heating** | Nozzle temperature | Target and bed temperature | <img src="docs/img/knomi-comet-heating.png" width="120" alt=""> | <img src="docs/img/knomi-slosh-heating.png" width="120" alt=""> |
| **Printing** | Percent done | Time left, layer, clock | <img src="docs/img/knomi-comet-printing.png" width="120" alt=""> | <img src="docs/img/knomi-slosh-printing.png" width="120" alt=""> |
| **Done** | Check mark, with fireworks | Print time and bed temperature | <img src="docs/img/knomi-comet-done.png" width="120" alt=""> | <img src="docs/img/knomi-slosh-done.png" width="120" alt=""> |
| **Paused** | Pause sign, pulsing amber | The reason, such as a filament runout | <img src="docs/img/knomi-comet-paused.png" width="120" alt=""> | <img src="docs/img/knomi-slosh-paused.png" width="120" alt=""> |

- **Error:** a red cross and Klipper's shutdown message.
- **Offline:** shown when Moonraker can't be reached or Klipper is still starting up.
- **Idle:** a clock over one of four screensavers (starfield, fireflies, orbits, analog), which take turns by default.
- **After a print:** the Done screen stays up for at least 10 minutes (you can change this) and until the bed has cooled below 40 °C. Then the clock comes back.

<img src="docs/img/knomi-idle-clock.png" width="240" alt="Idle clock over a screensaver">

All of these images are real frames captured from a KNOMI 2, using its demo mode to step through the states.

## Install

KNOMI 2 only for now; KNOMI 1 support is planned. You need the KNOMI on your WiFi with BTT's
stock firmware. You don't need a USB cable.

1. Download `helix-knomi-knomi2.bin` from the
   [latest release](https://github.com/prestonbrown/helix-knomi/releases/latest).
2. Open the KNOMI's address in a browser (`http://knomi.local`, or its IP from your router)
   and upload the file on the stock **Update FW** page as firmware. Never upload it as the
   filesystem: that area holds BTT's animations, and helix-knomi leaves it alone.
3. The KNOMI restarts into helix-knomi, normally at the same address. If it can't join your
   WiFi it opens a `helix-knomi-XXXX` access point instead. Join it from your phone and the
   setup page opens.
4. Open `http://<address>/settings`, tap your printer in the list (or type its address),
   choose a face, and press Save. The KNOMI searches the network right after it starts, so
   give it about a minute before you open the page.

<img src="docs/img/settings-phone.png" width="260" alt="The settings page on a phone">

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

Upload BTT's `knomi2_firmware.bin` on the helix-knomi page at `http://<address>/`. Your stock
animations are still on the KNOMI, so it comes back exactly as it was.

## Settings

| Setting | |
|---|---|
| Printer | Moonraker's address and port (7125 by default) |
| Face | `comet` or `slosh` |
| Colors | `helixscreen` uses HelixScreen's theme when it has published one; anything else uses the built-in palette |
| Brightness | Backlight, 0 to 100% |
| Screensaver | `rotate`, or one of `starfield`, `fireflies`, `orbits`, `analog` |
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
# image: firmware/build/helix_knomi.bin
curl --data-binary @firmware/build/helix_knomi.bin http://<address>/update
```

The image is built for BTT's own partition table, since an over-the-air install can't change
it. The design notes, hardware details and the reasons behind these constraints are in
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

Settings live in NVS namespace `knomi`: `mr_host`, `mr_port`, `face`, `colors`, `bright`,
`saver`, `done_hold`, `tz`, `channel`. Setting `mr_host` to `demo` runs a looping tour of
every state instead of connecting to a printer.

### Boot guard

BTT's bootloader has no app rollback, so `src/boot_policy.h` provides it. A new image is
pending until it has served a web page and run 90 s, or run 10 minutes on WiFi. Three crash or
power-cycle boots of a pending image, or eight restarts it made by itself, go back to the
previous slot; an image installed from the stock firmware gets the stock slot as its way back.
A confirmed image that crashes on three boots in a row starts in safe mode: WiFi, `/`,
`/status`, `/update`, `/wifi` and `/api/restart` only, with the display off. Restarting from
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
