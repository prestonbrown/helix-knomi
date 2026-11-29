# helix-knomi

Glanceable print-status companion firmware for the BigTreeTech KNOMI 2, for Klipper printers
running Moonraker. Readable from across the room; colors match HelixScreen's theme when both
are installed. Design: [docs/DESIGN.md](docs/DESIGN.md).

![Comet and Slosh faces](docs/img/knomi-faces.png)

Two faces: **Comet**, a progress ring around one big number, and **Slosh**, which fills like a
tank as the print goes and sloshes with the toolhead (it reads the KNOMI 2's accelerometer).
Idle shows a clock and rotating screensavers. You never need to touch it: setup and settings
are web pages you open on your phone. Works with any Klipper + Moonraker printer; HelixScreen
is not required.

## Install

KNOMI 2 only for now. You need the KNOMI on your WiFi with BTT's stock firmware, and no USB
cable.

1. Download the firmware from the
   [latest release](https://github.com/prestonbrown/helix-knomi/releases/latest)
   (`helix-knomi-knomi2.bin`).
2. Open the KNOMI's address in a browser (`http://knomi.local`, or its IP from your router)
   and upload the file on the stock **Update FW** page as firmware. Never upload it as the
   filesystem: that area holds BTT's animations, and helix-knomi leaves it alone.
3. The KNOMI restarts into helix-knomi, normally at the same address. If it can't join your
   WiFi it opens a `helix-knomi-XXXX` access point instead; join it from your phone and the
   setup page opens.
4. Open `http://<address>/settings`, pick your printer from the list (or type its address)
   and choose a face.

Later updates show up in the Firmware update section of `/settings` and install only when you
click Install, never during a print. To go back to stock, upload BTT's `knomi2_firmware.bin`
on the helix-knomi page at `http://<address>/`.

## Desktop simulator

```bash
git submodule update --init
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
make -C build
./build/knomi-tests
./build/knomi-sim                                        # SDL window, looping tour of every state
./build/knomi-sim --headless --out out --seconds 40      # tour frames (PPM, 30 fps)
./build/knomi-sim --headless --out out --still printing --progress 0.47
```

Fonts: Noto Sans (SIL Open Font License, `assets/fonts/OFL.txt`).

## Settings and setup

The unit serves its pages on port 80. With no WiFi it opens the `helix-knomi-XXXX` access
point, answers every DNS name with 192.168.4.1 and redirects unknown paths to `/setup`, which
joins WiFi first (the AP stays up while it tries) and then lists Moonraker instances. Later,
`http://helix-knomi-XXXX.local/settings` edits printer, face, colors, brightness, screensaver
and done-hold time; `/` keeps the status and firmware update page.

| Endpoint | |
|---|---|
| `GET/POST /api/settings` | JSON; POST takes any subset of keys and replies with the stored values |
| `GET /api/discover` | Moonraker found via mDNS `_moonraker._tcp`, plus `_http._tcp` hosts that accept TCP on 7125 |
| `GET /api/wifi/scan`, `POST /api/wifi/join`, `GET /api/wifi/state`, `POST /api/restart` | setup flow |

Settings live in NVS namespace `knomi`: `mr_host`, `mr_port`, `face`, `colors`, `bright`,
`saver`, `done_hold`, `tz`, `channel`.

## Updates from the release server

The firmware version is the `VERSION` file. After boot (once WiFi and the clock are up) and
every six hours the unit fetches `https://releases.helixscreen.org/knomi/<channel>/manifest.json`
(`stable` or `beta`, the `channel` setting) and compares it to the running version. It never
installs by itself: the Firmware update section of `/settings` shows the latest version and notes,
and its Install button streams the image into the other slot, checks size and SHA-256, arms the
boot guard, selects the slot and restarts. Release installs are refused while the printer is
printing or paused. The raw `POST /update` upload from `/` is never refused that way, so a unit
whose printer state is wrong can still be recovered.

The boot guard (`src/boot_policy.h`) stands in for the rollback BTT's bootloader lacks. A new
image is pending until it has served a web page and run 90 s, or run 10 minutes on WiFi. Three
crash or power-cycle boots of a pending image, or eight restarts it made by itself, go back to
the previous slot; an image installed from the stock firmware gets the stock slot as its way
back. A confirmed image that crashes on three boots in a row starts in safe mode: WiFi, `/`,
`/status`, `/update`, `/wifi` and `/api/restart` only, with the display off. Restarting from
`/` or installing leaves it, and so does a power cycle after five clean minutes. If safe mode
crashes on three more boots, the unit goes back to the previous slot.

| Endpoint | |
|---|---|
| `GET /api/update` | `{"current","latest","available","notes","channel","state","progress","error","printing"}`; `state` is `idle`, `checking`, `downloading`, `verifying`, `installing` or `error` |
| `POST /api/update/check`, `POST /api/update/install` | queue a check, or an install of the version the last check found |

Manifest: `{"version","tag","notes","published_at","assets":{"knomi2":{"url","sha256","size"}}}`,
written by `scripts/make-manifest.py`. Pushing a `v<VERSION>` tag runs `.github/workflows/release.yml`,
which builds the image and uploads it and the manifests to R2 (secrets `R2_ACCESS_KEY_ID`,
`R2_SECRET_ACCESS_KEY`, `R2_ACCOUNT_ID`; optional variables `R2_BUCKET_NAME`, `R2_PUBLIC_URL`).
