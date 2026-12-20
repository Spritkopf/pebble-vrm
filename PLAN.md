# Agent Instruction: Victron VRM Pebble Watchapp

Build a Pebble watchapp that fetches live solar/grid/battery telemetry from the Victron VRM API via PebbleKit JS (`pkjs`) and displays six core metrics on the watch: **AC Import**, **AC Export**, **PV Production**, **AC Load**, **Battery SOC (%)**, and **Battery Power (W)**.

Do not hardcode real VRM installation IDs or access tokens in source files; load them from environment variables, local config files (gitignored), or a Pebble configuration page (`showConfiguration` / `webviewclosed`) with `localStorage`.

---

## Execution Rules & Architecture Overview

- **Watch vs. Phone Split:** Pebble C watchapps do not make direct HTTPS calls. Use **PebbleKit JS (`src/pkjs/index.js`)** to call the Victron VRM REST API over HTTPS, extract/format the six metrics, and send them to the C watchapp over **`AppMessage`**.
- **Verify Before Building:** Always verify CLI/SDK availability, API responses, and emulator builds empirically before moving to the next phase. Report exact commands run, observed outputs, and any deviations or blockers.
- **Keep Payloads Compact:** Send small, pre-formatted strings or integers over `AppMessage` and size `app_message_open()` buffers appropriately.
- **Don't leave the emulator running:** once testing/screenshotting is done, kill the `qemu-pebble` process; the user starts it manually (`./scripts/run_emulator.sh`) if they want to look at it.

---

## Environment & Toolchain (established in Sub-Task 2)

Everything is installed locally in this repo — do not install anything system-wide.

- **Pebble CLI:** `.venv/bin/pebble` (Pebble Tool v5.3.0, coredevices fork, Python 3). Created with `python3 -m venv .venv && .venv/bin/pip install pebble-tool`.
- **SDK:** v4.44, installed via `.venv/bin/pebble sdk install 4.44` (lives in `~/.local/share/pebble-sdk/SDKs/4.44`). The official devcloud server is dead; the tool's `sdk.repebble.com` fallback works. `pebble sdk use` does not exist — use `pebble sdk activate` if switching versions.
- **Emulator:** QEMU-based (not the old SDL emulator). Requires a custom `qemu-pebble` binary:
  - Binary: `.tools/bin/qemu-pebble` (**v10.1.5-pebble23**, from https://github.com/coredevices/qemu/releases — asset `qemu-pebble-linux-x86_64.tar.gz`; updated 2026-12-14, see the qemu-version gotcha below). The old April build (v10.1.5-pebble5) is kept as `.tools/bin/qemu-pebble.pebble5.bak`.
  - The pebble23 build resolves SDL2/glib/pixman/zlib from system libraries and no longer links `libsndio`. Older builds needed `libsndio.so.7` (the host has `.so.9`); a copy extracted from an Arch archive package lives in `.tools/lib/`. The `LD_LIBRARY_PATH` export below is kept regardless — it is harmless.
  - **Always export these before any `pebble` command that touches the emulator:**
    ```sh
    export PEBBLE_QEMU_PATH=$PWD/.tools/bin/qemu-pebble
    export LD_LIBRARY_PATH=$PWD/.tools/lib
    ```
  - `.venv/` and `.tools/` are gitignored.

### Common commands

```sh
.venv/bin/pebble build                          # build all platforms -> build/victron-vrm.pbw
.venv/bin/pebble install --emulator emery      # launch emulator + install app
.venv/bin/pebble install --emulator emery --logs  # install and stream logs (incl. pkjs via pypkjs)
.venv/bin/pebble logs --emulator emery         # stream logs from a running emulator
.venv/bin/pebble emu-button click select --emulator emery   # simulate a button press
.venv/bin/pebble screenshot --emulator emery /tmp/emu.png
.venv/bin/pebble enu-app-config                 # emulate the application config page
```

There is no `pebble launch` command; `pebble install --emulator ...` boots the emulator and installs/launches the app.

### Gotchas observed

- The C app's startup `AppMessage` to JS races with pypkjs connection (message sent before pkjs `ready` is lost). Re-send on demand (e.g., Select click) instead of relying on startup sends.
- `package.json` currently declares no `usesPermissions`; pkjs **network requests (VRM API) will require declaring permissions** (or `"manifestVersion": 1`) before Sub-Task 3 fetches will work.
- `app_message_open(app_message_inbox_size_maximum(), app_message_outbox_size_maximum())` consumes ~8.2 KB each of heap — fine for basalt, but be mindful on aplite (24 KB RAM total).
- **Keep the qemu binary matched to the SDK version** (hit 2026-12-14): emery/flint/gabbro use the newer qemu board models, whose firmware asserts when the emulator binary predates required machine changes (e.g. PSRAM on the Emery machine, added in qemu pebble21). With the April v10.1.5-pebble5 build + SDK 4.44, `--emulator emery` bootlooped (`Dangerously rebooted due to Assert` ~3×/sec; basalt was unaffected). `pebble install` has no boot timeout, so it hangs until you kill it. Fix: use a current release asset from coredevices/qemu (verified: pebble23 boots emery to `Ready for communication`), and if state got wedged during bad boots, delete `~/.local/share/pebble-sdk/<sdk-version>/<platform>/qemu_spi_flash.bin` so the tool re-copies a pristine image from the SDK.

---

## Running the App in the Emulator Manually

Prerequisites: the local toolchain above (`.venv/`, `.tools/`) and credentials (`config.json` + `.token`). All commands run from the repo root.

1. **Export the emulator environment** (required for every `pebble` command that touches the emulator):
   ```sh
   export PEBBLE_QEMU_PATH=$PWD/.tools/bin/qemu-pebble
   export LD_LIBRARY_PATH=$PWD/.tools/lib
   ```
2. **Request dev credentials for the build** (every build regenerates the gitignored `src/pkjs/credentials.js` itself; plain builds embed empty credentials, so a dev run needs this export):
   ```sh
   export DEV_CREDS=1
   ```
3. **Build all platforms** → `build/victron-vrm.pbw`:
   ```sh
   .venv/bin/pebble build
   ```
4. **Boot the emulator and install/launch the app.** There is no `pebble launch`; `install` boots the emulator and launches the app:
   ```sh
   .venv/bin/pebble install --emulator emery
   ```
   To also stream logs (C app + pkjs via pypkjs), add `--logs`:
   ```sh
   .venv/bin/pebble install --emulator emery --logs
   # or, against an already-running emulator:
   .venv/bin/pebble logs --emulator emery
   ```
5. **Interact with the running app:**
   - Manual refresh (Select button → `REFRESH` over AppMessage):
     ```sh
     .venv/bin/pebble emu-button click select --emulator emery
     ```
   - Capture the watch screen (native framebuffer PNG; view with any image viewer or the `read` tool):
     ```sh
     .venv/bin/pebble screenshot --emulator emery /tmp/emu.png
     ```
     Give pkjs ~5–6 s after install to fetch live data before screenshotting.
6. **Stop the emulator:** close its SDL window, or kill the `qemu-pebble` process.

Notes:
- Credentials come from the gitignored `src/pkjs/credentials.js` dev fallback in the emulator. Every build regenerates it automatically: with `DEV_CREDS=1` set it holds the real values (so after editing `.token`/`config.json` just rebuild), while plain builds without it embed empty credentials. On a real phone the config page (`showConfiguration`/`webviewclosed` → `localStorage`) overrides it — the phone app shows a **Settings** entry for the installed app because `package.json` declares `"capabilities": ["configurable"]`.
- This qemu fork's basalt board exposes a 144×168 framebuffer, so emulator screenshots are 144×168; the adaptive C layout keeps the UI readable there and uses larger fonts on a real 480×360 basalt.

## Taking Screenshots of the Emulator

Verified 2026-12-17 end-to-end on emery: `run_emulator.sh` → wait for live data → `uv run pebble screenshot` produced a 200×228 PNG rendering the large display variant with live VRM values (PV 1.1 kW, Load 3.9 kW, Import 4.0 kW, Export 0 W, SOC 86%, Battery 1.1 kW, "Updated 11:00").

1. **Boot the emulator with the app installed** — `scripts/run_emulator.sh` runs steps 1–4 of "Running the App in the Emulator Manually" (env exports, `DEV_CREDS=1`, build, install). Its first argument is the platform, **defaulting to emery**:
   ```sh
   ./scripts/run_emulator.sh                 # boots + installs on emery
   ./scripts/run_emulator.sh basalt          # any other platform explicitly
   ```
   It can run in its own terminal or be backgrounded (`setsid nohup ./scripts/run_emulator.sh >/tmp/run_emu.log 2>&1 &`); the emulator stays alive after `install` returns (`App install succeeded.`).
2. **Wait ~5–6 s** after install so pkjs can fetch live VRM data before capturing — otherwise the screenshot shows placeholders/stale status.
3. **Capture the screen** (env exports are required for any `pebble` command touching the emulator):
   ```sh
   export PEBBLE_QEMU_PATH=$PWD/.tools/bin/qemu-pebble
   export LD_LIBRARY_PATH=$PWD/.tools/lib
   uv run pebble screenshot --emulator emery /tmp/emu.png
   ```
   `uv run` just uses the repo's local `.venv`, so `.venv/bin/pebble screenshot --emulator emery /tmp/emu.png` is equivalent. Success prints `Saved screenshot to /tmp/emu.png` and writes the raw framebuffer as a PNG (exit 0).
4. **What you get:** the framebuffer at the platform's real resolution — on this qemu fork emery captures are **200×228 native**, while basalt captures are 144×168 (aplite-sized, see note above). View with any image viewer or the agent `read` tool.

Stop the emulator by closing its SDL window or killing the `qemu-pebble` process (`pkill -f qemu-pebble`). **Kill it when testing/screenshotting is done** — don't leave it running; the user starts it manually via `./scripts/run_emulator.sh` if they want to look at it.

---

## Sub-Task 1: Establish API Connection to the VRM Portal & Fetch Data

1. **Inspect VRM API v2 Requirements:**
   - Base URL: `https://vrmapi.victronenergy.com/v2`.
   - Authenticate using a VRM API **access token** in the `x-authorization` HTTP header (avoid legacy Bearer tokens, which were deprecated in June 2026).
   - use the token in the file .token inside the current working directory. It is a temporary token for the purpose of developing this app. it will not be used in production.
   - Respect rate limits (rolling window averaging roughly 3 requests/second max; handle HTTP `429` and `Retry-After` if encountered).
2. **Identify & Test the Telemetry Endpoint:**
   - Query the installation's relevant endpoint (such as installation stats/widgets/diagnostics/overview endpoints under `/installations/{idInstallation}/...`) for a given VRM installation ID.
   - Map the returned JSON fields cleanly to:
     - **AC Import** (grid power/energy coming in from the grid)
     - **AC Export** (grid power/energy fed back into the grid)
     - **PV Production** (solar/PV generation)
     - **AC Load** (consumption/loads)
     - **Battery SOC** (current battery charge, %)
     - **Battery Power** (battery charge/discharge power, W)
   - Document any sign conventions (e.g., positive vs. negative grid power or split import/export fields) and units (`W` vs. `kW` vs. `kWh`).
   - Verified mapping via `GET /installations/{idInstallation}/diagnostics` (latest value of every logged attribute; "System overview" virtual device, instance 0):
     - `g1`/`g2`/`g3` — Grid L1/L2/L3 power, W, **signed: + = import, − = export** (AC Import = Σ max(0, gN), AC Export = Σ max(0, −gN)); fallback: "Grid meter" codes `g1p`/`g2p`/`g3p`.
     - `a1`/`a2`/`a3` — AC Consumption L1/L2/L3, W (always ≥ 0) → AC Load.
     - `Pdc` — PV DC-coupled, W → PV Production; fallback: sum of "Solar Charger" `PVP` per instance.
     - `bs` — Battery SOC, % (rawValue numeric); fallback: "Battery Monitor" code `SOC`.
     - `bp` — Battery Power, W, **signed: + = charging, − = discharging, 0 = idle** (per Victron `com.victronenergy.battery` dbus spec `/Dc/0/Power`; 0 W idle reading confirmed live).
     - Each record carries a `timestamp` (unix s) for staleness checks. Units are base units (`W`, `%`); `rawValue` is numeric, `formattedValue` is a display string.
3. **Create a Standalone Verification Script/Harness:**
   - Write a small test script (e.g. Python) outside the Pebble project to verify authentication, parse the metrics (AC Import, AC Export, PV Production, AC Load, Battery SOC %, Battery Power W), and handle network/auth/HTTP errors cleanly.
   - Confirm live data retrieval works before integrating into PebbleKit JS.
   - Done: `scripts/verify_vrm.py` (+ gitignored `config.json` for the installation ID, `.token` for the access token). Verified live against installation 262411; error paths (401/403/429/network) handled with clean messages and exit codes.

---

## Sub-Task 2: Set Up the Pebble SDK & Run a Basic App in the Emulator

1. **Set Up Toolchain & Project:**
   - Install or verify the Pebble SDK / CLI (`pebble`) and emulator dependencies in the development environment.
   - If something needs to be installed, use local dev environments, like python venv or subpaths, dont pollute the host system
   - Initialize a new C + PebbleKit JS project (`pebble new-project ...`) and inspect `package.json`, `wscript`, `src/c/...`, and `src/pkjs/index.js`.
   - Declare `messageKeys` in `package.json` under the `pebble` object for the six metrics (plus status/error state if helpful).
2. **Build & Run a Baseline Watchapp in the Emulator:**
   - Build the starter/hello-world app (`pebble build`) and launch it in the Pebble emulator (`pebble install --emulator ...` / `pebble logs`).
   - Verify `AppMessage` round-trip communication between `src/pkjs/index.js` and the C app in the emulator, including `Pebble.addEventListener('ready', ...)` and `app_message_open(...)`.
   - Done: Toolchain installed locally (`.venv/bin/pebble` v5.3.0, SDK 4.44, `.tools/bin/qemu-pebble` emulator). Project builds (`build/victron-vrm.pbw`) and runs in the basalt emulator. AppMessage round-trip verified empirically via emulator screenshots: after install the C→JS test message gets the pkjs reply rendered as "JS->C OK", and `pebble emu-button click select` updates the screen to "Select" (button simulation + click handler confirmed).

---

## Sub-Task 3: Create the Pebble App Displaying the 6 Main Metrics

1. **Implement `src/pkjs/index.js`:**
   - Fetch VRM telemetry via `XMLHttpRequest` on app startup and when requested by the watch (e.g., manual refresh via button press), avoiding tight automatic polling loops to respect VRM API rate limits and battery life.
   - Parse **AC Import**, **AC Export**, **PV Production**, **AC Load**, **Battery SOC**, and **Battery Power** into clean display strings or integers, handle missing/stale/error states gracefully, and send via `Pebble.sendAppMessage(...)` with `ACK`/`NACK` logging.
2. **Implement the C Watchapp UI (`src/c/...`):**
   - Build a clean, readable screen layout that clearly labels and displays all six values:
     - `AC Import`
     - `AC Export`
     - `PV Production`
     - `AC Load`
     - `Battery SOC`
     - `Battery Power` (signed: + charging / − discharging / 0 idle)
   - Show loading/error/last-updated status without crashing or overflowing text layers.
   - Support manual refresh (e.g., Select button) to request fresh data from `pkjs` over `AppMessage`.
3. **Test & Validate End-to-End:**
   - Test in the Pebble emulator with real/mocked VRM responses, covering normal values, zero/negative values, API errors, and manual refresh.
   - check the emulator output with screenshots if possible (grim/slurp)
   - Summarize file changes, how to configure credentials/installation ID safely, and any remaining edge cases.
   - Done: All three parts implemented and verified empirically in the basalt emulator via `pebble screenshot`.
     - **`package.json`:** added `messageKeys` `BATTERY_SOC:5`, `BATTERY_POWER:6`, `UPDATED:7`, `REFRESH:8` (alongside existing `AC_IMPORT:0`…`STATUS:4`) and `"usesPermissions": ["https://vrmapi.victronenergy.com/*"]` inside the `pebble` object (manifest v2 default).
     - **`src/pkjs/index.js`:** fetches `GET /v2/installations/{id}/diagnostics` with `x-authorization: Token <token>`; parses System-overview records (`g1..g3` grid → Import/Export with +import/−export sign convention, `a1..a3` → Load, `Pdc` → PV, `bs` → SOC, `bp` → Battery Power) with Grid-meter/Solar-Charger/Battery-Monitor fallbacks; formats W/kW and %; 15-min staleness check; handles 401/403, 429, other HTTP, network error, bad JSON, `success:false`, and missing credentials; ACK/NACK logging; `showConfiguration`/`webviewclosed` config page writing `localStorage`; proactive `refresh()` on `ready` and on `REFRESH` from the watch.
     - **Credentials:** `scripts/gen_credentials.py` reads gitignored `config.json` (installation ID) + `.token` and writes gitignored `src/pkjs/credentials.js` (webpack `module.exports`, chmod 0600) as the pkjs dev fallback; localStorage (config page) wins. Run it before `pebble build`.
   - **Settings entry (fixed after first phone test):** the phone app only shows a Settings row when the pbw is configurable (`PebbleWebServices.kt`: `capabilities` contains `"configurable"` or a bundled `configPage`). `package.json` now declares `"capabilities": ["configurable"]`. The pkjs `showConfiguration` listener builds a small form page (prefilled from `localStorage`/dev fallback) and opens it with `Pebble.openURL('data:text/html;charset=utf-8,…')` — the old code called a non-existent `Pebble.showConfiguration()` and submitted to `https://config.invalid`, neither of which works on a real phone. Saving navigates to `pebblejs://close#installation_id=…&token=…`, which the companion app intercepts (`SettingsRequestInterceptor` in `WatchappSettingsScreen.kt`) and delivers back as the `webviewclosed` response; pkjs stores both keys in `localStorage` (empty values clear them) and calls `refresh()`.
     - **Settings page testable on the dev PC (verified without a phone):** with the emulator running (`scripts/run_emulator.sh basalt`), `pebble emu-app-config` fires `showConfiguration`; pypkjs serves the data-URI page at `http://localhost:<pypkjs-port>/config/<uuid>/` and the tool opens it in a desktop browser, passing its own `/close` URL as `?return_to=…` (the page honours that param; on a phone it is absent and the `pebblejs://close#` default applies). Save round-trip verified end-to-end: saving fake credentials made the watch show "Auth failed (401)" — proving localStorage overrides the dev fallback — and saving the real ones restored live metrics ("Updated 21:37"); pkjs persisted both keys under `<persist-dir>/localstorage/<uuid>.{dat,dir}` (the `.dir` index flushes lazily; `.dat` writes immediately). The page's save script is additionally unit-tested headlessly in both modes (default and `return_to`, encoded and raw).
     - **`src/c/victron-vrm-app.c`:** 2×3 grid of label+value layers for the six metrics, header with title + last-updated, status line for loading/error, Select button sends `REFRESH`. Layout is resolution-adaptive (narrow vs. wide font/row sizing) so it reads correctly at both the emulator's 144×168 framebuffer and real basalt 480×360. *(Superseded by Sub-Task 4: the narrow/wide layouts are now separate compile-time variants in `display_small.c` / `display_large.c`.)*
     - **Verified:** live values render (e.g. Load 9.5 kW, Import 9.6 kW, SOC 48%, "Updated 21:17"); Select-click refresh returns to "Updated …"; bad-token path shows "Auth failed (401)" with `--` placeholders; real token restored afterward.
     - **Note:** this qemu fork's basalt board exposes a 144×168 framebuffer (aplite-sized), so emulator screenshots are 144×168; the adaptive C layout keeps it readable and will use the larger fonts on a real 480×360 basalt.

---

## Sub-Task 4: Platform-Specific Display Split (Small Variant Frozen)

Split the C app into a shared shell plus two display implementations selected at **compile time** by screen width, so high-res platforms (emery) can evolve independently of low-res ones.

- Done: Refactor implemented and verified empirically (all 7 platforms build; emulator screenshots on basalt and emery confirm both layouts render unchanged, with live VRM data).

### Structure (`src/c/`)

- **`victron-vrm-app.c`** — shared shell for all platforms: window lifecycle, AppMessage handling (JS→watch telemetry, watch→JS `REFRESH`), Select-button handler. No rendering code.
- **`display.h`** — display interface (`display_build`/`display_destroy`, `display_set_value/status/updated`) + `CellIndex` enum (`CELL_PV … CELL_BATTERY`).
- **`display_small.c`** — low-res variant, compiled only when `PBL_DISPLAY_WIDTH < 200`: aplite/basalt/diorite/flint (144×168) and chalk (180×180, round). Original narrow layout (Gothic 09/14/18 fonts, 44 px header) kept verbatim.
- **`display_large.c`** — high-res variant, compiled only when `PBL_DISPLAY_WIDTH >= 200`: emery (200×228) and gabbro (260×260, round). Original wide layout (Gothic 14/18/28 fonts, 52 px header) kept verbatim.

Selection mechanism: the build system passes `PBL_DISPLAY_WIDTH=<n>` as a per-platform `-D` flag (see `pebble_sdk_platform.py` in the SDK), so each platform compiles exactly one variant and the other file becomes an empty translation unit (guarded by a sentinel typedef). No runtime branching, zero cost on any device; `pebble build` still builds all platforms into one `.pbw`.

### Policy (applies from now on)

- **All display changes go into `display_large.c`** (the emery/gabbro variant). Richer graphics for emery (bigger fonts, gauges, colors, touch via `PBL_TOUCH`) can be developed there freely — no backwards compatibility with low-res platforms is required or expected.
- **`display_small.c` is FROZEN.** It is the fallback for older/lower-resolution devices and must not be modified unless the user explicitly asks for it. Do not "keep the two variants in sync" — divergence is intentional. *(Superseded for layout by the 4-card rework below — the user explicitly authorised the change.)*
- The shared shell (`victron-vrm-app.c`) and `pkjs` stay platform-agnostic; new display features should extend the `display.h` interface only if the shell genuinely needs them (e.g., new AppMessage keys), not for emery-only visuals.
- Caveats: gabbro currently shares `display_large.c`; emery-only tweaks can be nested under `#if defined(PBL_PLATFORM_EMERY)` there. Neither variant accounts for round screens (unchanged from before).

### Verified

- `.venv/bin/pebble build` (with `DEV_CREDS=1`): all 7 platforms compile and link; exactly one display variant links per platform.
- basalt emulator: small variant renders ("VRM" title, compact 2×3 grid) with live data ("Updated 10:07", PV 2.4 kW, Load 3.9 kW, SOC 76%).
- emery emulator: large variant renders ("Victron VRM" title, larger fonts) with live data (PV 2.8 kW, SOC 76%).

---

## Display Arrangement (current)

Supersedes the six-metric descriptions above (Sub-Tasks 1–3) and the frozen-small-variant policy in Sub-Task 4 for layout purposes: the user explicitly requested the 4-item rework, and `display_small.c` was adapted accordingly.

The app shows **four** values, arranged as a **2×2 grid on both variants**:

```
------ -----
|GRID| |LOAD|
------ -----
|BAT | | PV |
-----  -----
```

- **Grid** — top-left; net grid flow: signed sum of per-phase power (`Σ gN`, aggregated in pkjs; positive = importing, negative = exporting), AppMessage key `GRID`.
- **Load** — top-right; AC consumption, unchanged (`AC_LOAD`).
- **Bat** — bottom-left; Battery SOC stacked above battery power on two lines. `BATTERY_SOC` feeds `display_set_value`, `BATTERY_POWER` feeds `display_set_sub_value`. Large variant: two text layers inside the card; small variant: label + SOC + power as three centred lines.
- **PV** — bottom-right; unchanged (`PV_PRODUCTION`).

Cell order in code is GRID, LOAD, BAT, PV (`CELL_GRID … CELL_PV` in `display.h`); each variant maps those indices to its own geometry:

- `display_large.c`: card-style quadrants (border plate + inner surface), 52 px header.
- `display_small.c`: plain centred text layers per quadrant (no card plates), 44 px header. The 2×2 rewrite also fixed the previously blank Bat value row on basalt/chalk, which was tied to the old full-width-row geometry.

Verified with emulator screenshots on emery (large) and basalt + chalk (small).

---

## Sub-Task 5: Configurable Backlight Timeout on Launch (DONE — implemented & verified on emery; basalt deferred)

**Goal:** when the app starts, force the backlight on and auto-disable it after a user-configurable duration, set via a slider on the settings page.

### Requirements

- On app start: `light_enable(true)`, then a one-shot timer that calls `light_enable(false)` after N seconds.
- **Any button press re-arms** (UP/DOWN/SELECT): each click forces the backlight back on and restarts the N-second timer (no-op when the setting is "System default" — the system already wakes the backlight on button presses itself). BACK is deliberately excluded — it must keep the system default pop/leave-app behavior (see design note below).
- N is configured on the pkjs settings page as a **slider** with 9 stops:
  - leftmost = **"System default"** (no override — the watch's own backlight setting governs);
  - then **3 s, 4 s, 5 s, 6 s, 7 s, 8 s, 9 s**, rightmost = **10 s**.
- "System default" means the app does **not** call `light_enable` at all (backlight stays fully under system control).

### Design

**1. Slider mapping (pkjs settings page).**

- `<input type="range" min="0" max="8" step="1">` — index `i` maps to seconds: `i == 0` → system default (stored as `0`); `i >= 1` → `i + 2` seconds (3…10, rightmost = 10 s).
- Live readout next to the slider showing the current choice ("System default" / "3 s" … "10 s"), tick labels under the track, styled to match the existing coral-accent form.
- Prefilled from `localStorage` on page open; default `0` (system default) on first run.

**2. Persistence.**

- New `localStorage` key `vrm_backlight_timeout_s` (integer seconds, `0` = system default), following the existing `vrm_` key convention.
- The save flow appends `&backlight_timeout=<n>` to the `pebblejs://close#` payload alongside `installation_id`/`token`; `webviewclosed` parses it, range-checks it (`0` or `3…10`, else ignore), stores it, and pushes it to the watch.

**3. Delivery to the C app — new AppMessage key.**

- `package.json` messageKeys: add `"BACKLIGHT_TIMEOUT": 9` (next free index; payload is a single compact uint8 — seconds, `0` = system default).
- pkjs sends `BACKLIGHT_TIMEOUT` on `ready` (proactive, like the initial `refresh()`) and again after a config save. It is **not** piggybacked on the 30 s auto-refresh — re-sending every poll would restart the timer repeatedly.
- Startup-race caveat (known gotcha): this is a JS→watch message, and the watch opens its inbox at launch before pypkjs connects, so delivery on `ready` is reliable in practice; if it is ever missed the app simply stays on system default until the next config save.

**4. C app behavior (shared shell `src/c/victron-vrm-app.c`).**

- This is lifecycle/backlight logic, not rendering — it belongs in the platform-agnostic shell, **not** in `display_large.c`/`display_small.c` (no display-variant changes; `display.h` untouched).
- State: `s_backlight_timeout_s` (default `0`) and a single `AppTimer *s_backlight_timer`.
- Shared helper `prv_backlight_rearm()`: stops any pending timer, then (if `s_backlight_timeout_s > 0`) `light_enable(true)` + `app_timer_register(n * 1000, …)` → handler calls `light_enable(false)` and clears the pointer. No-op when the setting is `0`.
- On `BACKLIGHT_TIMEOUT` receipt (apply only when the value **changes**, so duplicate sends are no-ops):
  - stop/remove any pending timer;
  - if `n > 0`: `light_enable(true)` + register the timer (same as re-arm);
  - if `n == 0`: `light_enable(false)` (hand backlight back to automatic control).
- **Re-arm on button press (UP/DOWN/SELECT only):** subscribe UP/DOWN/SELECT in the click-config provider instead of SELECT alone; every handler calls `prv_backlight_rearm()`. SELECT additionally sends `REFRESH` as today. When the setting is `0`, re-arm is a no-op (system handles wake-on-press). **BACK must NOT be subscribed:** per pebble.h ("About the Back button"), subscribing it overrides the system default (pop previous window / leave the app when it's the only window) — an earlier version subscribed it and broke app exit (fixed: BACK unsubscribed, system default restored). Re-arming on BACK would also be pointless: the app exits immediately and `prv_deinit` hands the backlight back to the system.
- On `prv_deinit`: stop the pending timer and, if we forced the backlight on, `light_enable(false)` so the system regains control on app exit.
- `APP_LOG` lines on apply/timeout for verification (qemu's framebuffer does not encode backlight state, so logs are the observable signal).

**5. Files touched.**

- `package.json` — `BACKLIGHT_TIMEOUT: 9` message key.
- `src/pkjs/index.js` — slider + readout in `buildConfigPage`, `localStorage` persistence, `webviewclosed` parsing, send on `ready`/save.
- `src/c/victron-vrm-app.c` — timer state, apply/stop logic, deinit cleanup.
- No changes to `display.h`, `display_large.c`, `display_small.c`.

### Verification plan

1. `.venv/bin/pebble build` with `DEV_CREDS=1` — all 7 platforms compile (logic is in the shared shell, so it builds everywhere; functional testing is emery-only for now, basalt deferred — see Decisions).
2. Emulator (**emery only**) with `--logs`:
   - default path logs no `light_enable` activity (system default);
   - after moving the slider via `pebble emu-app-config` in a browser and saving, the watch logs the applied timeout and the timer firing;
   - button-press re-arm: `pebble emu-button click up|down|select|back` each logs a re-arm (timer restarted, backlight forced on again) when a timeout is set; no-op logs when system default.
3. Config-page save script extended for the new param, headlessly unit-tested in both `return_to` and default modes (as done for credentials in Sub-Task 3).
4. Edge cases: first run (no localStorage → system default), invalid/out-of-range value ignored, config change while app running re-arms the timer.

### Verification results (all passed)

- **Build:** `DEV_CREDS=1 .venv/bin/pebble build` — all 7 platforms compile. Deviation: this SDK fork exposes `app_timer_cancel()`, not `app_timer_stop()` (used the former; the timer handler NULLs the handle on fire, so an elapsed timer is never cancelled).
- **Headless unit test** (24 assertions, Node + vm stubs of Pebble/localStorage/DOM): slider geometry (`max="8"`, 9 tick labels), prefill mapping (0 s→idx 0, 3 s→1, 7 s→5, 10 s→8), live readout labels, save payload in both `pebblejs://close#` and `?return_to=` modes (pypkjs passes `…/close?`, so the page's separator-less concatenation yields a valid URL), `webviewclosed` persistence + sanitization (invalid `2`→`0`), legacy responses without the param keep the stored value, `ready` pushes the setting.
- **Emery emulator (logs; framebuffer doesn't encode backlight state):**
  - default path: Select/Up/Down/Back each logged `Backlight re-arm skipped (system default)` — no `light_enable` calls;
  - config save driven headlessly via `curl http://localhost:<port>/close?backlight_timeout=7` (emu-app-config's `/close` endpoint delivers the same `webviewclosed` a browser save would): C logged `Backlight timeout setting changed: 0 -> 7 s` + `Backlight forced on, auto-off after 7 s`, then `Backlight timeout elapsed` at exactly +7 s;
  - re-arm while active: Up click restarted the timer (`forced on` → elapsed +7 s later);
  - duplicate save (same value 7): pkjs re-sent `BACKLIGHT_TIMEOUT:7` but the C app made it a no-op (no timer restart) — change-detection works;
  - persistence: `vrm_backlight_timeout_s` = `7` in pypkjs `localstorage/<uuid>.{dir,dat}`; the real page served by pypkjs prefilled the slider at `value="5"` (7 s) on reopen;
  - 30 s auto-refresh does not re-send the setting (no timer restarts between saves).
- Emulator stopped after testing (`qemu-pebble` + `pypkjs` killed).
- **Post-verification fix (back button):** the initial implementation subscribed `BUTTON_ID_BACK` to the re-arm handler, which overrode the system default back behavior (pop window / leave the app — pebble.h "About the Back button") and broke app exit. Fixed by **not subscribing BACK**; re-arm remains on UP/DOWN/SELECT. Re-verified on emery: launch push from persisted localStorage (`changed: 7 -> 5` on config save proves the `ready` push delivered 7), Up re-arms (`forced on, auto-off after 5 s`), and Back click exits to the watchface (screenshot confirms).

### Decisions (confirmed by user)

- **Re-triggering:** re-arm on button press (UP/DOWN/SELECT), plus on launch and on config change while running. SELECT keeps its existing `REFRESH` behavior. BACK keeps the system default (pop/leave app) — it is not subscribed for re-arm (subscribing it broke app exit; re-arming on an exiting app is pointless).
- **"System default" semantics:** confirmed — *no override at all* (no `light_enable` calls); the watch's own backlight setting governs, including wake-on-button-press.
- **Platform scope:** logic in the shared shell applies to **all 7 platforms** (`light_enable` exists everywhere). Functional testing now on **emery only**; **basalt verification is a separate follow-up task**.
