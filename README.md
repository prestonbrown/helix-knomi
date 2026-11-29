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
