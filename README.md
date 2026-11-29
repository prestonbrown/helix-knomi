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
`saver`, `done_hold`.
