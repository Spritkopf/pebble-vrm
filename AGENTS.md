# AGENTS.md — Victron VRM Pebble Watchapp

Pebble watchapp that fetches live solar/grid/battery telemetry from the Victron VRM API via PebbleKit JS (`pkjs`) and displays a 2×2 grid of metrics: **Grid** (net import/export), **Load**, **Bat** (SOC + power), **PV**.

Project plan and historical context live in `PLAN.md`; this file covers everything needed to build, run, and test the app.

## Ground rules

- **Verify before building.** Verify CLI/SDK availability, API responses, and emulator builds empirically before moving on. Report exact commands run, observed outputs, and any deviations or blockers.
- **Don't leave the emulator running.** Once testing/screenshotting is done, kill the `qemu-pebble` process (`pkill -f qemu-pebble`). The user starts it manually via `./scripts/run_emulator.sh` if they want to look at it.
- **Never hardcode VRM installation IDs or access tokens** in source files. They come from gitignored `config.json` / `.token` and the generated gitignored `src/pkjs/credentials.js` dev fallback (see Credentials below). On a real phone, the config page (`showConfiguration` / `webviewclosed` → `localStorage`) overrides the fallback.
- **Keep AppMessage payloads compact:** small pre-formatted strings or integers; size `app_message_open()` buffers appropriately.
- **Install nothing system-wide.** Everything is local to this repo (`.venv/`, `.tools/`, both gitignored).

## Toolchain

- **Pebble CLI:** `.venv/bin/pebble` (Pebble Tool v5.3.0, coredevices fork, Python 3). Created with `python3 -m venv .venv && .venv/bin/pip install pebble-tool`.
- **SDK:** v4.44 via `.venv/bin/pebble sdk install 4.44` (lives in `~/.local/share/pebble-sdk/SDKs/4.44`). The official devcloud server is dead; the `sdk.repebble.com` fallback works. There is no `pebble sdk use` — use `pebble sdk activate` when switching versions.
- **Emulator:** QEMU-based (not the old SDL emulator), using `.tools/bin/qemu-pebble` (**v10.1.5-pebble23** from https://github.com/coredevices/qemu/releases, asset `qemu-pebble-linux-x86_64.tar.gz`). The old April build (v10.1.5-pebble5) is kept as `.tools/bin/qemu-pebble.pebble5.bak`. The pebble23 build resolves SDL2/glib/pixman/zlib from system libraries; older builds needed `libsndio.so.7` (host has `.so.9`), with a copy in `.tools/lib/`.

**Before any `pebble` command that touches the emulator, always export:**

```sh
export PEBBLE_QEMU_PATH=$PWD/.tools/bin/qemu-pebble
export LD_LIBRARY_PATH=$PWD/.tools/lib
```

## Build & run in the emulator

All commands run from the repo root.

```sh
export PEBBLE_QEMU_PATH=$PWD/.tools/bin/qemu-pebble   # required for emulator commands
export LD_LIBRARY_PATH=$PWD/.tools/lib
export DEV_CREDS=1                                    # embed real dev credentials in the build
.venv/bin/pebble build                                # all platforms -> build/victron-vrm.pbw
.venv/bin/pebble install --emulator emery             # boots emulator + installs/launches app
```

There is **no `pebble launch`** — `pebble install --emulator ...` boots the emulator and launches the app. `pebble install` has no boot timeout, so a bad boot hangs until killed.

Shortcut: `./scripts/run_emulator.sh [platform]` does all of the above (env exports, `DEV_CREDS=1`, build, install); platform defaults to **emery**. It can run in its own terminal or be backgrounded:

```sh
setsid nohup ./scripts/run_emulator.sh >/tmp/run_emu.log 2>&1 &
```

The emulator stays alive after `install` returns (`App install succeeded.`).

## Logs & interaction

```sh
.venv/bin/pebble install --emulator emery --logs      # install and stream logs (C app + pkjs via pypkjs)
.venv/bin/pebble logs --emulator emery                # stream logs from a running emulator
.venv/bin/pebble emu-button click select --emulator emery   # simulate Select (triggers REFRESH over AppMessage)
.venv/bin/pebble emu-app-config                       # open the config page in a desktop browser (no phone needed)
```

`emu-app-config`: pypkjs serves the data-URI page at `http://localhost:<pypkjs-port>/config/<uuid>/` and opens it in a browser, passing its own `/close` URL as `?return_to=…` (on a phone the param is absent and the `pebblejs://close#` default applies). Saving round-trips through pkjs `localStorage` (persisted under `<persist-dir>/localstorage/<uuid>.{dat,dir}`) and refreshes the watch.

## Editor support (clangd)

The coredevices pebble-tool fork has a native `compile-commands` command — no bear/compilation-database hacks needed:

```sh
.venv/bin/pebble build                 # once first, so generated headers + build/c4che/<platform>_cache.py exist
.venv/bin/pebble compile-commands      # writes compile_commands.json to the repo root
```

- It re-runs `waf configure`, then uses the SDK's built-in `waf clangdb` (SDK ≥ 4.34; older SDKs get hand-reconstructed entries from the waf cache) to record the **exact** compile commands the build runs — same flags, defines, and include paths, including generated headers (`message_keys.auto.h`, `resource_ids.auto.h`).
- Platform: defaults to **emery** if targeted (widest API surface — colour, `PBL_TOUCH`, etc.), else the first target platform; override with `--platform basalt`. Since the display variant is picked by `PBL_DISPLAY_WIDTH` at compile time, emery is the right choice for clangd.
- It pins the absolute path to the bundled `arm-none-eabi-gcc` so clangd can query the cross-compiler for builtin headers (`stdint.h`, `stdbool.h`, …).
- Re-run after changing `wscript`, includes, or target platforms. The file is a local dev artifact — do not commit it (not currently in `.gitignore`).

## Screenshots

```sh
export PEBBLE_QEMU_PATH=$PWD/.tools/bin/qemu-pebble
export LD_LIBRARY_PATH=$PWD/.tools/lib
.venv/bin/pebble screenshot --emulator emery /tmp/emu.png   # or: uv run pebble screenshot ...
```

- Success prints `Saved screenshot to /tmp/emu.png` (exit 0). View with any image viewer or the agent `read` tool.
- **Wait ~5–6 s after install** so pkjs can fetch live VRM data — otherwise the screenshot shows placeholders/stale status.
- Resolutions on this qemu fork: **emery captures are 200×228 native**; basalt/chalk captures are **144×168** (the fork's basalt board exposes an aplite-sized framebuffer).
- Stop the emulator afterwards by closing its SDL window or `pkill -f qemu-pebble`.

## Credentials

- Gitignored `config.json` (installation ID) and `.token` (access token) hold dev credentials.
- `scripts/gen_credentials.py` reads them and writes gitignored `src/pkjs/credentials.js` (webpack `module.exports`, chmod 0600) as the pkjs dev fallback.
- **Every `pebble build` regenerates `src/pkjs/credentials.js` itself:** with `DEV_CREDS=1` set it holds the real values (so after editing `.token`/`config.json`, just rebuild); plain builds (including `pebble publish`) embed **empty** credentials, so release bundles never carry secrets.
- On a real phone, the Settings page (enabled by `"capabilities": ["configurable"]` in `package.json`) writes `localStorage`, which overrides the dev fallback. pkjs opens the form via `Pebble.openURL('data:text/html;charset=utf-8,…')` and save navigates to `pebblejs://close#installation_id=…&token=…`.
- VRM API auth uses the `x-authorization` header (`Token <token>`); legacy Bearer tokens were deprecated June 2026. Respect rate limits (~3 req/s rolling window; handle HTTP 429 / `Retry-After`).
- Standalone API verification (no Pebble): `scripts/verify_vrm.py` — checks auth, parses the six metrics, handles 401/403/429/network errors with clean messages and exit codes.

## Gotchas

- **Startup AppMessage race:** the C app's startup `AppMessage` to JS races with the pypkjs connection (a message sent before pkjs `ready` is lost). Re-send on demand (e.g. Select click) instead of relying on startup sends.
- **pkjs network permissions:** `package.json` declares `"usesPermissions": ["https://vrmapi.victronenergy.com/*"]` — required for VRM fetches to work.
- **`app_message_open(app_message_inbox_size_maximum(), app_message_outbox_size_maximum())`** consumes ~8.2 KB of heap each — fine for basalt, be mindful on aplite (24 KB RAM total).
- **Keep the qemu binary matched to the SDK version:** emery/flint/gabbro use newer qemu board models whose firmware asserts when the emulator binary predates required machine changes (e.g. PSRAM on emery, added in qemu pebble21). With the old pebble5 build + SDK 4.44, `--emulator emery` bootlooped (`Dangerously rebooted due to Assert` ~3×/sec; basalt unaffected). Fix: use a current release asset from coredevices/qemu (pebble23 verified to boot emery to `Ready for communication`). If state got wedged during bad boots, delete `~/.local/share/pebble-sdk/<sdk-version>/<platform>/qemu_spi_flash.bin` so the tool re-copies a pristine image from the SDK.
- **Data refresh is API-limited:** pkjs polls every 30 s (`REFRESH_INTERVAL_MS` in `src/pkjs/index.js`; Select forces an immediate refresh), but `/diagnostics` returns the latest *logged* snapshot and VRM logs new values roughly once a minute — displayed values typically change ~1/min no matter how often we poll.

## Source layout & display policy

```
src/c/victron-vrm-app.c   shared shell: window lifecycle, AppMessage, Select handler — platform-agnostic, no rendering
src/c/display.h           display interface (display_build/destroy, display_set_value/status/updated/sub_value) + CellIndex enum
src/c/display_large.c     high-res variant, compiled when PBL_DISPLAY_WIDTH >= 200 (emery 200×228, gabbro 260×260)
src/c/display_small.c     low-res variant, compiled when PBL_DISPLAY_WIDTH < 200 (aplite/basalt/diorite/flint 144×168, chalk 180×180)
src/pkjs/index.js         VRM fetch/parse/format, AppMessage, config page
scripts/                  run_emulator.sh, gen_credentials.py, verify_vrm.py
```

- Display variant is chosen **at compile time** by `PBL_DISPLAY_WIDTH` (a per-platform `-D` flag from the SDK's `pebble_sdk_platform.py`); each platform compiles exactly one variant, the other becomes an empty translation unit. `pebble build` still builds all platforms into one `.pbw`.
- **All new display changes go into `display_large.c`** (emery/gabbro). Richer emery graphics (bigger fonts, gauges, colors, touch via `PBL_TOUCH`) can be developed there freely; emery-only tweaks can be nested under `#if defined(PBL_PLATFORM_EMERY)`. No backwards compatibility with low-res platforms is required or expected.
- **`display_small.c` is FROZEN.** It is the fallback for older/lower-resolution devices and must not be modified unless the user explicitly asks. Do not "keep the two variants in sync" — divergence is intentional.
- Current layout (both variants): 2×2 grid — GRID (top-left, signed net grid flow, key `GRID`), LOAD (top-right, `AC_LOAD`), BAT (bottom-left, `BATTERY_SOC` + `BATTERY_POWER` sub-value), PV (bottom-right, `PV_PRODUCTION`). Cell order in code is GRID, LOAD, BAT, PV (`CELL_GRID … CELL_PV` in `display.h`).
- VRM field mapping (from `GET /v2/installations/{id}/diagnostics`, System overview virtual device instance 0): `g1..g3` grid L1–L3 power (W, signed: + import / − export) → Grid; `a1..a3` AC consumption → Load; `Pdc` → PV; `bs` → SOC %; `bp` → battery power (W, signed: + charging / − discharging / 0 idle). Fallbacks: Grid meter `g1p/g2p/g3p`, Solar Charger `PVP`, Battery Monitor `SOC`. Details in `PLAN.md` (Sub-Task 1).
