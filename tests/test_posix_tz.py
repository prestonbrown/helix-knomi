#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Checks the settings page's posixTz() against tzdata.

Runs the function (cut from firmware/main/web_settings.cpp) in node under several IANA zones
and compares the UTC offset its POSIX string gives with the zone's own, every 15 minutes
for the current year. Needs node and a system tzdata. Exit status is the number of zones
that disagree.
"""
import calendar
import os
import pathlib
import subprocess
import sys
import tempfile
import time

ZONES = ("America/New_York America/Los_Angeles America/Phoenix America/Chicago America/Anchorage "
         "Pacific/Honolulu Europe/London Europe/Berlin Europe/Helsinki Australia/Sydney "
         "Australia/Adelaide Australia/Brisbane Asia/Kolkata Pacific/Auckland America/Sao_Paulo "
         "Asia/Tokyo Australia/Lord_Howe America/St_Johns Europe/Dublin America/Santiago UTC").split()

src = (pathlib.Path(__file__).resolve().parent.parent / "firmware/main/web_settings.cpp").read_text()
fn = src[src.index("/*tz-begin*/"):src.index("/*tz-end*/")]
with tempfile.NamedTemporaryFile("w", suffix=".js", delete=False) as f:
    f.write(fn + "\nconsole.log(posixTz());\n")
    script = f.name

year = time.gmtime().tm_year
start, end = calendar.timegm((year, 1, 1, 0, 0, 0)), calendar.timegm((year + 1, 1, 1, 0, 0, 0))


def offsets(tz):
    os.environ["TZ"] = tz
    time.tzset()
    return [time.localtime(t).tm_gmtoff for t in range(start, end, 900)]


bad = 0
for zone in ZONES:
    posix = subprocess.run(["node", script], env=dict(os.environ, TZ=zone), capture_output=True,
                           text=True, check=True).stdout.strip()
    wrong = sum(a != b for a, b in zip(offsets(zone), offsets(posix)))
    print(f"{'ok  ' if not wrong else 'FAIL'} {zone:22s} {posix}" + (f"  ({wrong} quarter-hours off)" if wrong else ""))
    bad += wrong > 0
os.unlink(script)
sys.exit(bad)
