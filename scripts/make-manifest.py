#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes the update manifest for one firmware build.

  make-manifest.py --version 0.2.0 --channel stable --notes "Fixes" \
      --bin firmware/build/helix_knomi.bin --out manifest.json

The manifest names the asset by its final public URL
<base-url>/knomi/releases/v<version>/helix-knomi-knomi2.bin, with the size and SHA-256 of
--bin, so the same file serves every channel that points at the release. The device parses
it with src/update_manifest.cpp.
"""
import argparse
import datetime
import hashlib
import json
import re
import sys

ASSET_NAME = "helix-knomi-knomi2.bin"
ASSET_KEY = "knomi2"
DEFAULT_BASE_URL = "https://releases.helixscreen.org"
CHANNELS = ("stable", "beta")
SEMVER = re.compile(r"^\d+\.\d+\.\d+(-[0-9A-Za-z-]+(\.[0-9A-Za-z-]+)*)?$")


def build_manifest(version, channel, notes, data, base_url, published_at):
    if not SEMVER.match(version):
        raise ValueError(f"version {version!r} is not MAJOR.MINOR.PATCH[-prerelease]")
    if channel not in CHANNELS:
        raise ValueError(f"channel must be one of {', '.join(CHANNELS)}")
    if channel == "stable" and "-" in version:
        raise ValueError(f"{version} is a prerelease and cannot go on the stable channel")
    if not data:
        raise ValueError("the firmware image is empty")
    url = f"{base_url.rstrip('/')}/knomi/releases/v{version}/{ASSET_NAME}"
    return {
        "version": version,
        "tag": f"v{version}",
        "notes": notes,
        "published_at": published_at,
        "assets": {
            ASSET_KEY: {
                "url": url,
                "sha256": hashlib.sha256(data).hexdigest(),
                "size": len(data),
            }
        },
    }


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--version", required=True, help="e.g. 0.2.0 or 0.2.0-beta.1 (no leading v)")
    ap.add_argument("--channel", required=True, choices=CHANNELS)
    ap.add_argument("--bin", required=True, help="the firmware image to describe")
    ap.add_argument("--out", required=True, help="where to write manifest.json")
    ap.add_argument("--notes", default="", help="release notes text")
    ap.add_argument("--notes-file", help="read the release notes from this file instead")
    ap.add_argument("--base-url", default=DEFAULT_BASE_URL)
    ap.add_argument("--published-at", help="ISO 8601 UTC time; defaults to now")
    a = ap.parse_args()

    notes = open(a.notes_file, encoding="utf-8").read().strip() if a.notes_file else a.notes
    published = a.published_at or datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    with open(a.bin, "rb") as f:
        data = f.read()
    try:
        manifest = build_manifest(a.version, a.channel, notes, data, a.base_url, published)
    except ValueError as e:
        print(f"make-manifest: {e}", file=sys.stderr)
        return 1
    with open(a.out, "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2)
        f.write("\n")
    print(f"wrote {a.out}: {a.version} on {a.channel}, {len(data)} bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
