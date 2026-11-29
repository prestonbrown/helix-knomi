#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes the update manifest for one firmware build.

  make-manifest.py --version 0.2.0 --channel stable --notes "Fixes" \
      --asset knomi2=release-files/helix-knomi-knomi2.bin \
      --asset fly-halo=release-files/helix-knomi-fly-halo.bin --out manifest.json

Each --asset KEY=FILE becomes assets[KEY], named by its final public URL
<base-url>/knomi/releases/v<version>/helix-knomi-<KEY>.bin with the size and SHA-256 of
FILE, so the same files serve every channel that points at the release. A board fetches
the key it was built with (BOARD_ASSET); --bin FILE is short for --asset knomi2=FILE. The
device parses the manifest with src/update_manifest.cpp.
"""
import argparse
import datetime
import hashlib
import json
import re
import sys

ASSET_KEY = re.compile(r"^[a-z0-9][a-z0-9-]*$")
DEFAULT_BASE_URL = "https://releases.helixscreen.org"
CHANNELS = ("stable", "beta")
SEMVER = re.compile(r"^\d+\.\d+\.\d+(-[0-9A-Za-z-]+(\.[0-9A-Za-z-]+)*)?$")


def build_manifest(version, channel, notes, assets, base_url, published_at):
    """assets: {key: image bytes}."""
    if not SEMVER.match(version):
        raise ValueError(f"version {version!r} is not MAJOR.MINOR.PATCH[-prerelease]")
    if channel not in CHANNELS:
        raise ValueError(f"channel must be one of {', '.join(CHANNELS)}")
    if channel == "stable" and "-" in version:
        raise ValueError(f"{version} is a prerelease and cannot go on the stable channel")
    if not assets:
        raise ValueError("no firmware images given")
    entries = {}
    for key, data in assets.items():
        if not ASSET_KEY.match(key):
            raise ValueError(f"asset key {key!r} must be lowercase letters, digits and '-'")
        if not data:
            raise ValueError(f"the {key} image is empty")
        entries[key] = {
            "url": f"{base_url.rstrip('/')}/knomi/releases/v{version}/helix-knomi-{key}.bin",
            "sha256": hashlib.sha256(data).hexdigest(),
            "size": len(data),
        }
    return {
        "version": version,
        "tag": f"v{version}",
        "notes": notes,
        "published_at": published_at,
        "assets": entries,
    }


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--version", required=True, help="e.g. 0.2.0 or 0.2.0-beta.1 (no leading v)")
    ap.add_argument("--channel", required=True, choices=CHANNELS)
    ap.add_argument("--asset", action="append", default=[], metavar="KEY=FILE",
                    help="a board's image, e.g. knomi2=helix-knomi-knomi2.bin (repeatable)")
    ap.add_argument("--bin", help="short for --asset knomi2=FILE")
    ap.add_argument("--out", required=True, help="where to write manifest.json")
    ap.add_argument("--notes", default="", help="release notes text")
    ap.add_argument("--notes-file", help="read the release notes from this file instead")
    ap.add_argument("--base-url", default=DEFAULT_BASE_URL)
    ap.add_argument("--published-at", help="ISO 8601 UTC time; defaults to now")
    a = ap.parse_args()

    notes = open(a.notes_file, encoding="utf-8").read().strip() if a.notes_file else a.notes
    published = a.published_at or datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    pairs = list(a.asset) + ([f"knomi2={a.bin}"] if a.bin else [])
    assets = {}
    for pair in pairs:
        key, sep, path = pair.partition("=")
        if not sep or not path:
            print(f"make-manifest: --asset wants KEY=FILE, got {pair!r}", file=sys.stderr)
            return 1
        with open(path, "rb") as f:
            assets[key] = f.read()
    try:
        manifest = build_manifest(a.version, a.channel, notes, assets, a.base_url, published)
    except ValueError as e:
        print(f"make-manifest: {e}", file=sys.stderr)
        return 1
    with open(a.out, "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2)
        f.write("\n")
    print(f"wrote {a.out}: {a.version} on {a.channel}, " + ", ".join(f"{k} {len(v)} bytes" for k, v in assets.items()))
    return 0


if __name__ == "__main__":
    sys.exit(main())
