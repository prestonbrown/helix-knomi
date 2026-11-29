# helix-knomi

Glanceable print-status companion firmware for the BigTreeTech KNOMI 2, for Klipper printers
running Moonraker. Readable from across the room; colors match HelixScreen's theme when both
are installed. Design: [docs/DESIGN.md](docs/DESIGN.md).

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
boot guard, selects the slot and restarts. Installs are refused while the printer is printing or
paused. The raw `POST /update` upload still works.

| Endpoint | |
|---|---|
| `GET /api/update` | `{"current","latest","available","notes","channel","state","progress","error","printing"}`; `state` is `idle`, `checking`, `downloading`, `verifying`, `installing` or `error` |
| `POST /api/update/check`, `POST /api/update/install` | queue a check, or an install of the version the last check found |

Manifest: `{"version","tag","notes","published_at","assets":{"knomi2":{"url","sha256","size"}}}`,
written by `scripts/make-manifest.py`. Pushing a `v<VERSION>` tag runs `.github/workflows/release.yml`,
which builds the image and uploads it and the manifests to R2 (secrets `R2_ACCESS_KEY_ID`,
`R2_SECRET_ACCESS_KEY`, `R2_ACCOUNT_ID`; optional variables `R2_BUCKET_NAME`, `R2_PUBLIC_URL`).
