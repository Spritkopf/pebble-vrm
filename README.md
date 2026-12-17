# victron-vrm-app

A Pebble watchapp/watchface written in C using the Pebble SDK.

## Building & running

```sh
pebble build                          # build for all targetPlatforms
pebble install --emulator emery       # install on the emery emulator
pebble install --phone <ip>           # install to a paired phone
```

> **Emulator:** requires current Pebble tooling — an up-to-date `qemu-pebble`
> binary matched to your SDK version. Older builds assert-bootloop on
> emery/flint/gabbro; use the latest release asset from
> <https://github.com/coredevices/qemu/releases>.

`pebble build` regenerates `src/pkjs/credentials.js` (gitignored) automatically.
Plain builds — including `pebble publish` — embed **empty** credentials, so
release bundles never carry your installation ID or token. Users enter them on
the phone: because `package.json` declares `"capabilities": ["configurable"]`,
the app's page in the locker shows a **Settings** entry that opens a form for
the installation ID and API token. Values are kept in pkjs `localStorage` and
override the dev fallback. For a dev bundle with real fallback credentials from
`config.json` + `.token`, build with `DEV_CREDS=1 pebble build` (which is what
`scripts/run_emulator.sh` does).

To try the Settings flow without a phone, run the app in the emulator and open
the page in a desktop browser with `pebble emu-app-config`; saving there closes
the loop through pkjs `localStorage` and refreshes the watch, just like on a
real phone.

## Data refresh rate

While the app is open, PebbleKit JS polls the VRM API every 30 seconds
(`REFRESH_INTERVAL_MS` in `src/pkjs/index.js`; the select button forces an
immediate refresh). Note that **the effective data refresh rate is limited by
the API, not by this interval**: the `/diagnostics` endpoint returns the latest
*logged* snapshot of each attribute, and a VRM installation only logs new
values roughly once a minute (measured on a test installation: record
timestamps advanced by exactly 60 s between snapshots). Polling faster than
that re-fetches the same numbers — displayed values typically change about
once a minute no matter how often we poll. Requests that are still in flight
when the next tick fires are skipped, so slow responses never pile up.

## Target platforms

`targetPlatforms` in `package.json` controls which watches you build for. The
modern Pebble hardware is **emery** (Pebble Time 2), **gabbro** (Pebble Round
2), and **flint** (Pebble 2 Duo); the original Pebble platforms (aplite,
basalt, chalk, diorite) are included by default for backwards compatibility.

With `"flexible": true` beside it, `rect` and `round` build one binary for every
display of that shape, in colour and in black and white, so the app also fills
the display of watches newer than the SDK. Lay out from the window bounds rather
than from a display size, and ask `platform_has_feature()` for what a watch has.
Run `pebble doctor` to find what ties the source to one display.

## Project layout

```
src/c/           C source for the watchapp
src/pkjs/        PebbleKit JS (phone-side) source, if any
worker_src/c/    Background worker source, if any
resources/       Images, fonts, and other bundled resources
package.json     Project metadata (UUID, platforms, resources, message keys)
wscript          Build rules — usually no need to edit
```

By default this project is configured as a watchapp. To make it a watchface,
set `pebble.watchapp.watchface` to `true` in `package.json`.

## Documentation

Full SDK docs, tutorials, and API reference: <https://developer.repebble.com>
