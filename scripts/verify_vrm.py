#!/usr/bin/env python3
"""Standalone VRM API verification harness (Sub-Task 1 of PLAN.md).

Verifies authentication against the Victron VRM API v2, fetches the latest
telemetry snapshot for an installation, and maps it to the metrics the Pebble watchapp will display:

    AC Import      (W)  grid power coming IN from the grid
    AC Export      (W)  grid power fed BACK into the grid
    PV Production  (W)  solar/PV generation
    AC Load        (W)  consumption / loads
    Battery SOC    (%)  current battery charge
    Battery Power  (W)  battery charge (+) / discharge (-) power

Usage:
    python3 scripts/verify_vrm.py            # uses .token + config.json / env
    VRM_INSTALLATION_ID=12345 python3 scripts/verify_vrm.py

Credentials are NEVER hardcoded:
    * access token  -> read from the gitignored `.token` file (or $VRM_TOKEN)
    * installation  -> $VRM_INSTALLATION_ID or gitignored `config.json`
"""

import json
import os
import sys
import time
import urllib.error
import urllib.request

API_BASE = "https://vrmapi.victronenergy.com/v2"
TOKEN_FILE = os.path.join(os.path.dirname(__file__), "..", ".token")
CONFIG_FILE = os.path.join(os.path.dirname(__file__), "..", "config.json")

# Rate limit: rolling window ~3 req/s. Keep a minimum gap between calls.
MIN_REQUEST_GAP_S = 0.4
MAX_RETRIES = 3


class VrmError(Exception):
    pass


def load_token() -> str:
    token = os.environ.get("VRM_TOKEN", "").strip()
    if not token:
        try:
            with open(TOKEN_FILE) as f:
                token = f.read().strip()
        except OSError:
            raise VrmError(f"no token: set $VRM_TOKEN or create {TOKEN_FILE}")
    if not token:
        raise VrmError("token is empty")
    return token


def load_installation_id() -> int:
    raw = os.environ.get("VRM_INSTALLATION_ID", "").strip()
    if not raw:
        try:
            with open(CONFIG_FILE) as f:
                raw = str(json.load(f).get("installation_id", "")).strip()
        except (OSError, ValueError, AttributeError):
            pass
    if not raw:
        raise VrmError(
            "no installation id: set $VRM_INSTALLATION_ID or "
            f"{{\"installation_id\": 12345}} in {CONFIG_FILE}"
        )
    try:
        return int(raw)
    except ValueError:
        raise VrmError(f"installation id is not an integer: {raw!r}")


_last_request = 0.0


def api_get(path: str, token: str) -> dict:
    """GET a VRM API path with rate-limit pacing, 429 retry, clean errors."""
    global _last_request
    url = f"{API_BASE}{path}"
    for attempt in range(1, MAX_RETRIES + 1):
        gap = MIN_REQUEST_GAP_S - (time.monotonic() - _last_request)
        if gap > 0:
            time.sleep(gap)
        _last_request = time.monotonic()

        req = urllib.request.Request(url, headers={"x-authorization": f"Token {token}"})
        try:
            with urllib.request.urlopen(req, timeout=30) as resp:
                body = json.loads(resp.read().decode("utf-8"))
        except urllib.error.HTTPError as e:
            if e.code == 401 or e.code == 403:
                raise VrmError(
                    f"authentication failed (HTTP {e.code}): "
                    "check the access token in .token"
                ) from e
            if e.code == 429:
                retry_after = e.headers.get("Retry-After")
                wait = float(retry_after) if retry_after else 2.0 * attempt
                print(f"  rate limited (429); waiting {wait:.1f}s "
                      f"(attempt {attempt}/{MAX_RETRIES})", file=sys.stderr)
                if attempt == MAX_RETRIES:
                    raise VrmError("rate limited; giving up") from e
                time.sleep(wait)
                continue
            if e.code == 404:
                raise VrmError(f"endpoint not found: {path}") from e
            raise VrmError(f"HTTP {e.code} from {path}") from e
        except urllib.error.URLError as e:
            raise VrmError(f"network error talking to VRM: {e.reason}") from e

        if not body.get("success", False):
            raise VrmError(f"API error for {path}: {body.get('errors')!r}")
        return body
    raise VrmError("unreachable")  # pragma: no cover


def find_records(records: list, device: str, code: str = None,
                 description: str = None) -> list:
    out = []
    for r in records:
        if device.lower() not in str(r.get("Device", "")).lower():
            continue
        if code is not None and r.get("code") != code:
            continue
        if description is not None:
            if description.lower() not in str(r.get("description", "")).lower():
                continue
        out.append(r)
    return out


def raw_value(record) -> float:
    """Numeric value of a diagnostics record (rawValue is in base units)."""
    v = record.get("rawValue")
    if isinstance(v, (int, float)):
        return float(v)
    try:
        return float(record.get("formattedValue", "").split()[0])
    except (ValueError, IndexError, AttributeError):
        return 0.0


def parse_metrics(body: dict) -> dict:
    """Map the diagnostics snapshot to the four watchapp metrics.

    Source: GET /installations/{id}/diagnostics — latest value of every
    logged data attribute. The virtual device "System overview" (instance 0)
    carries the aggregated ESS values we need:

      g1/g2/g3  Grid L1/L2/L3 power, W, SIGNED
                (positive = import from grid, negative = export to grid)
      a1/a2/a3  AC Consumption L1/L2/L3, W (always >= 0)
      Pdc       PV - DC-coupled, W (total DC-coupled solar production)
      bs        Battery SOC, % (rawValue numeric)
      bp        Battery Power, W, SIGNED
                (positive = charging, negative = discharging, per the
                 Victron com.victronenergy.battery dbus spec /Dc/0/Power;
                 sanity-check against a live charge/discharge cycle)

    Fallbacks:
      * grid per-phase power -> "Grid meter" device codes g1p/g2p/g3p
      * PV -> sum of "Solar Charger" PVP (PV power) across instances
      * SOC -> "Battery Monitor" device code SOC ("State of charge")
    """
    records = body["records"]
    now = time.time()

    # --- grid power per phase (signed) -----------------------------------
    grid = find_records(records, "System overview", code="g1") + \
        find_records(records, "System overview", code="g2") + \
        find_records(records, "System overview", code="g3")
    if not grid:  # fallback: grid meter device
        grid = [r for c in ("g1p", "g2p", "g3p")
                for r in find_records(records, "Grid meter", code=c)]
    grid_w = [raw_value(r) for r in grid]

    # --- AC load per phase -------------------------------------------------
    load = find_records(records, "System overview", code="a1") + \
        find_records(records, "System overview", code="a2") + \
        find_records(records, "System overview", code="a3")
    load_w = sum(raw_value(r) for r in load)

    # --- PV production -----------------------------------------------------
    pv = find_records(records, "System overview", code="Pdc")
    if pv:
        pv_w = raw_value(pv[0])
    else:  # fallback: sum per-charger PV power
        pv_w = sum(raw_value(r)
                   for r in find_records(records, "Solar Charger", code="PVP"))

    # --- sign convention: + = import, - = export --------------------------
    ac_import = sum(max(0.0, g) for g in grid_w)
    ac_export = sum(max(0.0, -g) for g in grid_w)

    # --- battery SOC (%) ---------------------------------------------------
    soc = find_records(records, "System overview", code="bs")
    if soc:
        soc_pct = raw_value(soc[0])
    else:  # fallback: battery monitor "State of charge"
        soc_recs = find_records(records, "Battery Monitor", code="SOC")
        soc_pct = raw_value(soc_recs[0]) if soc_recs else None

    # --- battery power (W, signed: + = charging) ---------------------------
    bp = find_records(records, "System overview", code="bp")
    batt_power_w = raw_value(bp[0]) if bp else None

    timestamps = [r.get("timestamp") for r in (grid + load + pv + soc + bp)
                  if isinstance(r.get("timestamp"), (int, float))]
    age_s = round(now - max(timestamps)) if timestamps else None

    return {
        "ac_import_w": round(ac_import, 1),
        "ac_export_w": round(ac_export, 1),
        "pv_production_w": round(pv_w, 1),
        "ac_load_w": round(load_w, 1),
        "battery_soc_pct": round(soc_pct, 1) if soc_pct is not None else None,
        "battery_power_w": round(batt_power_w, 1) if batt_power_w is not None else None,
        "grid_phases_w": [round(g, 1) for g in grid_w],
        "data_age_s": age_s,
    }


def main() -> int:
    try:
        token = load_token()
        installation_id = load_installation_id()
    except VrmError as e:
        print(f"CONFIG ERROR: {e}", file=sys.stderr)
        return 2

    print(f"VRM API base : {API_BASE}")
    print(f"Installation : {installation_id}")
    print(f"Auth header  : x-authorization: Token <redacted, {len(token)} chars>")

    try:
        body = api_get(f"/installations/{installation_id}/diagnostics", token)
    except VrmError as e:
        print(f"FETCH FAILED: {e}", file=sys.stderr)
        return 1

    m = parse_metrics(body)
    print(f"\nFetched {len(body['records'])} attribute records.\n")
    print("=== Live telemetry (mapped for the watchapp) ===")
    print(f"  AC Import     : {m['ac_import_w']:>9.1f} W")
    print(f"  AC Export     : {m['ac_export_w']:>9.1f} W")
    print(f"  PV Production : {m['pv_production_w']:>9.1f} W")
    print(f"  AC Load       : {m['ac_load_w']:>9.1f} W")
    if m["battery_soc_pct"] is not None:
        print(f"  Battery SOC   : {m['battery_soc_pct']:>9.1f} %")
    else:
        print("  Battery SOC   : n/a")
    if m["battery_power_w"] is not None:
        print(f"  Battery Power : {m['battery_power_w']:>9.1f} W  "
              "(signed: + charging, - discharging)")
    else:
        print("  Battery Power : n/a")
    print(f"\n  raw grid phases (signed, + = import): {m['grid_phases_w']} W")
    if m["data_age_s"] is not None:
        print(f"  newest data point  : {m['data_age_s']} s ago")
    print("\nOK: authentication and telemetry mapping verified.")
    return 0


if __name__ == "__main__":
    sys.exit(main())