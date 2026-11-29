#!/usr/bin/env python3
"""Converts the HelixScreen icon into the raw boot logo the firmware embeds.

make-boot-logo.py SRC.png OUT.rgb565 [SIZE]: scales SRC to SIZE x SIZE (default 150),
blends it onto black and writes big-endian RGB565, the byte order the GC9A01 takes over SPI.
"""
import sys

from PIL import Image

src, out = sys.argv[1], sys.argv[2]
size = int(sys.argv[3]) if len(sys.argv) > 3 else 150
im = Image.open(src).convert("RGBA").resize((size, size), Image.LANCZOS)
bg = Image.new("RGBA", im.size, (0, 0, 0, 255))
rgb = Image.alpha_composite(bg, im).convert("RGB")
raw = rgb.tobytes()
data = bytearray()
for i in range(0, len(raw), 3):
    r, g, b = raw[i], raw[i + 1], raw[i + 2]
    c = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
    data += bytes((c >> 8, c & 0xFF))
open(out, "wb").write(data)
print(f"{out}: {size}x{size}, {len(data)} bytes")
