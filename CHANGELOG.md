# Changelog

What changed in each helix-knomi release, newest first. Each entry is also the release's notes on GitHub (from `release-notes/v<version>.md`).

## 0.1.6 (2026-12-07)

Status screen layout fixes, and a matching log page.

- Text on the status screens stays inside the circle. Three-digit temperatures and 100% use a slightly smaller number so they no longer run into the Comet ring, and a line too long for its row scrolls instead of being cut off at the edge.
- On Slosh, text is outlined in black so it stays readable over the liquid.
- The Paused and Done screens move their pause sign and check mark up, so the reason underneath has room to fit.
- During a bed mesh or leveling step before a print, the Comet ring shows that step's progress, the same as the big number. Before, it showed the bed temperature.
- The `/log` page uses the same header, tabs and theme colors as the other pages, and every page's tabs link to it.
- The README now says the original KNOMI 1 is not supported. helix-knomi runs on the KNOMI 2 and the FLY-Halo.

## 0.1.5 (2026-12-06)

The KNOMI now says what the printer is doing before a print starts, and has tools for reporting problems.

- With HelixScreen's HelixPrint plugin, the start of a print names each step HelixScreen sees: homing, leveling, bed mesh, heat soak, purging. It shows the step's progress and how long until the print starts. During the print, percent done, time left and layers match what HelixScreen shows. This needs a HelixScreen release with the plugin's companion status feature; until then the KNOMI uses Moonraker's figures as before.
- Without the plugin, a printer homing or leveling between prints shows Busy instead of the clock. Touch stays off while it is busy.
- New `/log` page shows the unit's recent log, and `/api/coredump` downloads the last crash dump. Both are linked from the status page and work in safe mode.
- New `helix-knomi-knomi2-usb-full.bin` installs over USB on a KNOMI 2 that runs other firmware, such as DiverOfDark's, and puts back BTT's partition table. See the README.

## 0.1.4 (2026-12-06)

A fix for the first install from BTT's stock firmware.

- On a KNOMI 2, helix-knomi installed from the stock Update FW page now stays installed. Before, it ran once and every restart after that (a power cycle, or saving settings) went back to the stock firmware. If that happened to you, install 0.1.4 from the stock page again.

## 0.1.3 (2026-11-29)

A cleaner look, matched to HelixScreen.

- New setup, settings and status pages that work well on phones and desktop browsers: cards, two columns on a wide screen, a Save bar that stays in reach, and real dropdowns for the screensaver and colors.
- The pages and the on-screen menu take their colors from HelixScreen's active theme. Without HelixScreen, the display and the pages use HelixScreen's default theme instead of the old teal.
- The printer list highlights the printer you already use, and no longer shows an address twice.

## 0.1.2 (2026-11-29)

Setup fixes, mostly for Android.

- Android phones now show the "Sign in to network" page when they join the setup network. Current Android skips that check when the setup network uses a private address, so the setup network moved to 4.3.2.1. If you open setup by hand, the address is now http://4.3.2.1.
- Once your phone has joined, the screen says "Phone connected" and shows a second QR code that opens the setup page.
- Joining your WiFi from the setup page no longer reports a failure when it actually worked.
- Tapping a printer in the list stops the search and selects it.

## 0.1.1 (2026-11-29)

Second release, and the first for the Mellow FLY-Halo.

- FLY-Halo support. Its first install is over USB (helix-knomi-fly-halo-usb-full.bin, steps in the README); after that it updates over WiFi like the KNOMI.
- Setup starts from the screen: a QR code joins your phone to the setup network, and a second one opens the settings page once it's on your WiFi.
- Printer discovery finds Moonraker on your network even when it doesn't announce itself, and the list fills in as it searches.
- On touch screens, while the printer is idle: swipe the clock to change the screensaver, or hold for a small menu (printer, face, screensaver, brightness).
- The clock uses your phone's time zone, picked up during setup (or with a button on the settings page). If HelixScreen publishes the printer's time zone, that is used until you set one.
- A preheated printer keeps showing its temperatures, marked AT TEMP, instead of going back to the clock. The clock returns when the heaters are turned off.
- The HelixScreen logo fades in at boot instead of the color test bars.
- A cleaner status page, a show-password toggle on the WiFi forms, and the status page now says why the unit last restarted.

## 0.1.0 (2026-11-29)

First release of helix-knomi for the BTT KNOMI 2.

- Two faces: Comet (progress ring) and Slosh (liquid that fills with the print and sloshes with the toolhead).
- Idle clock with rotating screensavers; fireworks when a print finishes.
- Setup and settings from your phone; no touching the screen.
- Installs from stock over WiFi through the stock Update FW page. BTT's animations partition is never touched, so going back to stock is a plain upload.
- Updates over WiFi, installed only when you click; A/B slots with automatic rollback.

Install steps are in the README. This build has only run on one KNOMI so far, so expect rough edges.
