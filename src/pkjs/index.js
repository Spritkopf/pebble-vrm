// Victron VRM PebbleKit JS (Sub-Task 3 of PLAN.md)
//
// Fetches live telemetry from the VRM API v2 and pushes the metrics to the
// watch over AppMessage:
//   Grid (AC Import + AC Export), PV Production, AC Load,
//   Battery SOC (%), Battery Power (W)
//
// Credentials are never hardcoded in source:
//   1. localStorage (set via the Pebble configuration page below) takes precedence
//   2. dev fallback: gitignored generated src/pkjs/credentials.js
//      (created by scripts/gen_credentials.py from config.json + .token)

var VRM_API_BASE = "https://vrmapi.victronenergy.com/v2";
var STALE_AFTER_S = 15 * 60; // mark data older than this as stale
var REFRESH_INTERVAL_MS = 30000; // auto-refresh every 30 seconds

var devCreds = require("./credentials.js");

// --- auto-refresh state -----------------------------------------------------

var refreshTimer = null;
var isInFlight = false;

function getCredentials() {
  var id = localStorage.getItem("vrm_installation_id") || "";
  var token = localStorage.getItem("vrm_token") || "";
  if (!id && devCreds.installationId) id = String(devCreds.installationId);
  if (!token && devCreds.token) token = devCreds.token;
  return { id: id, token: token };
}

// --- formatting -----------------------------------------------------------

function fmtW(w) {
  if (w === null || typeof w === "undefined") return "n/a";
  if (Math.abs(w) >= 1000) return (w / 1000).toFixed(1) + " kW";
  return Math.round(w) + " W";
}

function fmtPct(p) {
  if (p === null || typeof p === "undefined") return "n/a";
  return Math.round(p) + "%";
}

// Each diagnostics record carries `timestamp`: the epoch second at which VRM
// logged that value server-side. Render it in the phone's local time (the
// epoch is UTC; `Date` converts to the local timezone).
function fmtHHMM(epochS) {
  var d = new Date(epochS * 1000);
  var h = d.getHours();
  var m = d.getMinutes();
  return (h < 10 ? "0" : "") + h + ":" + (m < 10 ? "0" : "") + m;
}

// Relative age of the newest data point, kept compact so the status line
// (196 px on emery) never wraps: worst realistic case "365d 23h ago (stale)".
function fmtAge(ageS) {
  if (typeof ageS !== "number" || !isFinite(ageS)) return "";
  if (ageS < 0) ageS = 0; // guard against phone/server clock skew
  if (ageS < 60) return Math.floor(ageS) + "s ago";
  var m = Math.floor(ageS / 60);
  if (m < 60) return m + " min ago";
  var h = Math.floor(m / 60);
  if (h < 24) {
    var mm = m % 60;
    return mm === 0 ? h + "h ago" : h + "h " + mm + "m ago";
  }
  var d = Math.floor(h / 24);
  var hh = h % 24;
  return hh === 0 ? d + "d ago" : d + "d " + hh + "h ago";
}

// --- diagnostics parsing (mirrors scripts/verify_vrm.py) ------------------
//
// GET /installations/{id}/diagnostics returns the latest value of every logged
// attribute. "System overview" (virtual device, instance 0) carries:
//   g1/g2/g3  Grid L1/L2/L3 power, W, signed (+ = import, - = export)
//   a1/a2/a3  AC Consumption L1/L2/L3, W (>= 0)
//   Pdc       PV DC-coupled, W
//   bs        Battery SOC, %
//   bp        Battery Power, W, signed (+ = charging, - = discharging)
// Fallbacks: Grid meter g1p/g2p/g3p, Solar Charger PVP, Battery Monitor SOC.

function findRecords(records, device, code) {
  var out = [];
  var dev = device.toLowerCase();
  for (var i = 0; i < records.length; i++) {
    var r = records[i];
    if (String(r.Device || "").toLowerCase().indexOf(dev) === -1) continue;
    if (code !== undefined && r.code !== code) continue;
    out.push(r);
  }
  return out;
}

function rawValue(r) {
  var v = r.rawValue;
  if (typeof v === "number") return v;
  var f = parseFloat(String(r.formattedValue || "").split(" ")[0]);
  return isNaN(f) ? 0 : f;
}

function parseMetrics(body) {
  var records = body.records || [];
  var now = Math.floor(Date.now() / 1000);
  var stamps = [];

  function collect(arr) {
    for (var i = 0; i < arr.length; i++) {
      var t = arr[i].timestamp;
      if (typeof t === "number") stamps.push(t);
    }
  }

  // grid power per phase (signed)
  var grid = findRecords(records, "System overview", "g1")
    .concat(findRecords(records, "System overview", "g2"))
    .concat(findRecords(records, "System overview", "g3"));
  if (!grid.length) {
    grid = findRecords(records, "Grid meter", "g1p")
      .concat(findRecords(records, "Grid meter", "g2p"))
      .concat(findRecords(records, "Grid meter", "g3p"));
  }
  collect(grid);
  var gridW = [];
  for (var i = 0; i < grid.length; i++) gridW.push(rawValue(grid[i]));

  // AC load per phase
  var load = findRecords(records, "System overview", "a1")
    .concat(findRecords(records, "System overview", "a2"))
    .concat(findRecords(records, "System overview", "a3"));
  collect(load);
  var loadW = 0;
  for (var i = 0; i < load.length; i++) loadW += rawValue(load[i]);

  // PV production
  var pv = findRecords(records, "System overview", "Pdc");
  var pvW;
  if (pv.length) {
    collect(pv);
    pvW = rawValue(pv[0]);
  } else {
    var chargers = findRecords(records, "Solar Charger", "PVP");
    collect(chargers);
    pvW = 0;
    for (var i = 0; i < chargers.length; i++) pvW += rawValue(chargers[i]);
  }

  // Grid card = net grid flow: signed sum of per-phase power (+ = import,
  // - = export), so exporting phases cancel importing ones.
  var gridFlowW = 0;
  for (var i = 0; i < gridW.length; i++) gridFlowW += gridW[i];

  // battery SOC (%)
  var soc = findRecords(records, "System overview", "bs");
  var socPct = null;
  if (soc.length) {
    collect(soc);
    socPct = rawValue(soc[0]);
  } else {
    var bm = findRecords(records, "Battery Monitor", "SOC");
    if (bm.length) {
      collect(bm);
      socPct = rawValue(bm[0]);
    }
  }

  // battery power (W, signed: + = charging)
  var bp = findRecords(records, "System overview", "bp");
  var battW = null;
  if (bp.length) {
    collect(bp);
    battW = rawValue(bp[0]);
  }

  var newest = 0;
  for (var i = 0; i < stamps.length; i++) {
    if (stamps[i] > newest) newest = stamps[i];
  }
  var ageS = stamps.length ? now - newest : null;

  return {
    gridFlowW: gridFlowW,
    pvW: pvW,
    loadW: loadW,
    socPct: socPct,
    battW: battW,
    newest: newest,
    ageS: ageS,
  };
}

// --- AppMessage / fetch ----------------------------------------------------

function sendToWatch(payload) {
  Pebble.sendAppMessage(
    payload,
    function () {
      console.log("AppMessage ACK: " + JSON.stringify(payload));
    },
    function (err) {
      console.log("AppMessage NACK: " + JSON.stringify(err));
    }
  );
}

function refresh() {
  if (isInFlight) return; // skip if previous request still pending
  var creds = getCredentials();
  if (!creds.id || !creds.token) {
    sendToWatch({ STATUS: "No credentials configured" });
    return;
  }

  isInFlight = true;

  var xhr = new XMLHttpRequest();
  xhr.open("GET", VRM_API_BASE + "/installations/" + creds.id + "/diagnostics", true);
  xhr.setRequestHeader("x-authorization", "Token " + creds.token);
  xhr.onload = function () {
    isInFlight = false;
    if (xhr.status === 200) {
      var body;
      try {
        body = JSON.parse(xhr.responseText);
      } catch (e) {
        sendToWatch({ STATUS: "Bad JSON from VRM" });
        return;
      }
      if (!body.success) {
        sendToWatch({ STATUS: "VRM API error" });
        return;
      }
      var m = parseMetrics(body);
      // Header time = when the data was logged server-side (newest record
      // timestamp), not when we fetched it. "--" if no timestamps came back.
      var updated = m.newest > 0 ? fmtHHMM(m.newest) : "--";
      var payload = {
        GRID: fmtW(m.gridFlowW),
        PV_PRODUCTION: fmtW(m.pvW),
        AC_LOAD: fmtW(m.loadW),
        BATTERY_SOC: fmtPct(m.socPct),
        BATTERY_POWER: fmtW(m.battW),
        UPDATED: updated,
      };
      // Status line = relative data age (+ stale marker). Kept short so it
      // never wraps on the 196 px status layer.
      var status = m.ageS !== null ? fmtAge(m.ageS) : "No data timestamp";
      if (m.ageS !== null && m.ageS > STALE_AFTER_S) status += " (stale)";
      payload.STATUS = status;
      sendToWatch(payload);
    } else if (xhr.status === 401 || xhr.status === 403) {
      sendToWatch({ STATUS: "Auth failed (" + xhr.status + ")" });
    } else if (xhr.status === 429) {
      sendToWatch({ STATUS: "Rate limited (429)" });
    } else {
      sendToWatch({ STATUS: "HTTP " + xhr.status });
    }
  };
  xhr.onerror = function () {
    isInFlight = false;
    sendToWatch({ STATUS: "Network error" });
  };
  xhr.send();
}

function startAutoRefresh() {
  if (refreshTimer) return;
  refreshTimer = setInterval(refresh, REFRESH_INTERVAL_MS);
}

function stopAutoRefresh() {
  if (refreshTimer) {
    clearInterval(refreshTimer);
    refreshTimer = null;
  }
}

// --- configuration page (showConfiguration / webviewclosed) ----------------
//
// package.json declares the "configurable" capability, so the phone app shows a
// "Settings" entry for this app (Locker app page). Tapping it starts pkjs and
// fires "showConfiguration"; within 10 s we must hand the phone a page URL via
// Pebble.openURL (a data: URL needs no network permission). Saving navigates to
// pebblejs://close#<query>, which the companion app intercepts and delivers
// back as the webviewclosed response (e.response = the decoded fragment).
// The emulator's browser flow (pebble emu-app-config / BrowserController)
// instead passes its own close URL as a ?return_to query param; the page uses
// it when present so the save loop is testable on the dev PC. On a phone the
// param is absent and the pebblejs://close# default applies.

// --- backlight timeout setting ---------------------------------------------
// Stored value is seconds: 0 = "system default" (no override — the watch's
// own backlight setting governs), otherwise 3..10. The settings-page slider
// has 8 stops (index i): i == 0 -> system default (0), i >= 1 -> i + 2
// seconds (3..10).

var BACKLIGHT_TIMEOUT_KEY = "vrm_backlight_timeout_s";

function sanitizeBacklightTimeout(v) {
  var n = parseInt(v, 10);
  if (isNaN(n)) return 0;
  if (n === 0 || (n >= 3 && n <= 10)) return n;
  return 0; // invalid -> system default
}

function getBacklightTimeout() {
  return sanitizeBacklightTimeout(localStorage.getItem(BACKLIGHT_TIMEOUT_KEY));
}

function sendBacklightTimeout() {
  sendToWatch({ BACKLIGHT_TIMEOUT: getBacklightTimeout() });
}

function escAttr(s) {
  return String(s)
    .replace(/&/g, "&amp;")
    .replace(/</g, "&lt;")
    .replace(/>/g, "&gt;")
    .replace(/"/g, "&quot;");
}

// Visual style mirrors the Pebble companion app's light "Apps" screen:
// white background, coral-red accent (#fa4a36), light-gray outlined controls
// (#d0ccd5), muted gray helper text (#999), and a settings-style button
// (white, salmon border, rounded corners, red gear icon, dark label).
var GEAR_SVG =
  '<svg viewBox="0 0 24 24" width="20" height="20" fill="#fa4a36" aria-hidden="true">' +
  '<path d="M19.14 12.94c.04-.3.06-.61.06-.94 0-.32-.02-.64-.07-.94l2.03-1.58' +
  'c.18-.14.23-.41.12-.61l-1.92-3.32c-.12-.22-.37-.29-.59-.22l-2.39.96' +
  'c-.5-.38-1.03-.7-1.62-.94l-.36-2.54c-.04-.24-.24-.41-.48-.41h-3.84' +
  'c-.24 0-.43.17-.47.41l-.36 2.54c-.59.24-1.13.57-1.62.94l-2.39-.96' +
  'c-.22-.08-.47 0-.59.22L2.74 8.87c-.12.21-.08.47.12.61l2.03 1.58' +
  'c-.05.3-.09.63-.09.94s.02.64.07.94l-2.03 1.58c-.18.14-.23.41-.12.61' +
  'l1.92 3.32c.12.22.37.29.59.22l2.39-.96c.5.38 1.03.7 1.62.94l.36 2.54' +
  'c.05.24.24.41.48.41h3.84c.24 0 .44-.17.47-.41l.36-2.54c.59-.24 1.13-.56 1.62-.94' +
  'l2.39.96c.22.08.47 0 .59-.22l1.92-3.32c.12-.22.07-.47-.12-.61l-2.01-1.58z' +
  'M12 15.6c-1.98 0-3.6-1.62-3.6-3.6s1.62-3.6 3.6-3.6 3.6 1.62 3.6 3.6-1.62 3.6-3.6 3.6z"' +
  '/></svg>';

function buildConfigPage(currentId, currentToken, currentTimeoutS) {
  // Slider index for the current setting: 0 -> 0 (system default),
  // seconds s (3..10) -> s - 2.
  var blIdx = currentTimeoutS === 0 ? 0 : Math.min(8, Math.max(1, currentTimeoutS - 2));
  return (
    '<!DOCTYPE html><html lang="en"><head>' +
    '<meta charset="utf-8">' +
    '<meta name="viewport" content="width=device-width,initial-scale=1">' +
    '<meta name="color-scheme" content="light">' +
    "<title>Victron VRM</title>" +
    "<style>" +
    "html{color-scheme:light}" +
    "body{margin:0;background:#fff;color:#211f26;font-family:Roboto,-apple-system," +
    "BlinkMacSystemFont,'Segoe UI',system-ui,sans-serif;-webkit-font-smoothing:antialiased}" +
    ".page{max-width:480px;margin:0 auto;padding:22px 20px 30px;box-sizing:border-box}" +
    "h1{margin:0 0 6px;font-size:30px;line-height:1.2;font-weight:500;color:#fa4a36}" +
    ".sub{margin:0;font-size:14px;line-height:1.5;color:#999}" +
    "form{margin-top:16px}" +
    "label{display:block;margin:18px 2px 6px;font-size:13px;font-weight:500;color:#3d3a44}" +
    "input{display:block;width:100%;box-sizing:border-box;padding:12px 14px;font-size:16px;" +
    "color:#211f26;background:#fff;border:1.5px solid #d0ccd5;border-radius:10px;outline:none}" +
    "input:focus{border-color:#fa4a36;box-shadow:0 0 0 3px rgba(250,74,54,.12)}" +
    "button{display:inline-flex;align-items:center;gap:10px;margin-top:24px;padding:10px 16px;" +
    "font-family:inherit;font-size:16px;font-weight:500;color:#2d2b31;background:#fff;" +
    "border:2px solid #f6978c;border-radius:10px;cursor:pointer}" +
    "button:hover{background:#fff8f7}" +
    "button:active{background:#fdf0ee}" +
    "button:focus-visible{outline:2px solid #fa4a36;outline-offset:2px}" +
    "input[type=range]{width:100%;box-sizing:border-box;padding:0;border:none;" +
    "background:transparent;accent-color:#fa4a36;height:28px;cursor:pointer}" +
    "input[type=range]:focus{box-shadow:none}" +
    ".slider-row{display:flex;align-items:center;gap:12px}" +
    "#blval{flex:0 0 96px;font-size:14px;color:#3d3a44;text-align:right}" +
    ".ticks{display:flex;justify-content:space-between;margin-right:108px;" +
    "font-size:11px;color:#999}" +
    ".hint{margin:18px 0 0;font-size:13px;line-height:1.5;color:#999}" +
    "</style></head><body>" +
    '<div class="page">' +
    "<h1>Victron VRM</h1>" +
    '<p class="sub">Enter your VRM installation ID and API token ' +
    "(VRM portal &rarr; Settings &rarr; Apps API).</p>" +
    '<form id="f">' +
    '<label for="iid">Installation ID</label>' +
    '<input id="iid" name="installation_id" inputmode="numeric" value="' +
    escAttr(currentId) + '">' +
    '<label for="tok">Access token</label>' +
    '<input id="tok" name="token" value="' + escAttr(currentToken) + '">' +
    '<label for="bl">Backlight timeout</label>' +
    '<div class="slider-row">' +
    '<input type="range" id="bl" name="backlight_timeout" min="0" max="8" step="1" value="' +
    blIdx + '">' +
    '<span id="blval"></span>' +
    '</div>' +
    '<div class="ticks"><span>Default</span><span>3 s</span><span>4 s</span>' +
    '<span>5 s</span><span>6 s</span><span>7 s</span><span>8 s</span>' +
    '<span>9 s</span><span>10 s</span></div>' +
    '<button type="submit">' + GEAR_SVG + "Save</button>" +
    '<p class="hint">The watch refreshes automatically after saving. ' +
    "Clearing a field removes that credential.</p>" +
    "</form>" +
    "</div>" +
    "<script>" +
    "function getQueryParam(name){" +
    "var m=location.search.match(new RegExp('[?&]'+name+'=([^&]*)'));" +
    "return m?decodeURIComponent(m[1]):null;" +
    "}" +
    "document.getElementById('f').addEventListener('submit',function(ev){" +
    "ev.preventDefault();" +
    "var id=document.getElementById('iid').value.trim();" +
    "var tok=document.getElementById('tok').value.trim();" +
    "var base=getQueryParam('return_to')||'pebblejs://close#';" +
    "document.location=base+'installation_id='+encodeURIComponent(id)+" +
    "'&token='+encodeURIComponent(tok)+'&backlight_timeout='+blSeconds();" +
    "});" +
    "var bl=document.getElementById('bl');" +
    "function blSeconds(){var i=parseInt(bl.value,10);return i===0?0:i+2;}" +
    "function blLabel(s){return s===0?'System default':s+' s';}" +
    "var blval=document.getElementById('blval');" +
    "function blUpdate(){blval.textContent=blLabel(blSeconds());}" +
    "bl.addEventListener('input',blUpdate);" +
    "blUpdate();" +
    "</script></body></html>"
  );
}

// --- events ----------------------------------------------------------------

Pebble.addEventListener("ready", function () {
  console.log("pkjs ready");
  // Push the backlight timeout setting first (independent of credentials),
  // then fetch proactively: avoids the startup AppMessage race (the watch's
  // launch message can be sent before pkjs is connected and would be lost).
  sendBacklightTimeout();
  refresh();
  startAutoRefresh();
});

Pebble.addEventListener("showConfiguration", function () {
  stopAutoRefresh();
  var creds = getCredentials();
  var html = buildConfigPage(creds.id, creds.token, getBacklightTimeout());
  Pebble.openURL("data:text/html;charset=utf-8," + encodeURIComponent(html));
});

Pebble.addEventListener("webviewclosed", function (e) {
  if (!e || !e.response) return;
  // The companion app delivers the pebblejs://close fragment, already
  // URL-decoded (e.g. "installation_id=262411&token=abc"). Older Clay-style
  // responses may carry a leading "?..."; handle both.
  var raw = String(e.response).replace(/^\?+/, "");
  var params = {};
  var parts = raw.split("&");
  for (var i = 0; i < parts.length; i++) {
    var eq = parts[i].indexOf("=");
    if (eq > 0) {
      params[decodeURIComponent(parts[i].slice(0, eq))] =
        decodeURIComponent(parts[i].slice(eq + 1));
    }
  }
  if (params.installation_id !== undefined) {
    localStorage.setItem("vrm_installation_id", params.installation_id);
  }
  if (params.token !== undefined) {
    localStorage.setItem("vrm_token", params.token);
  }
  if (params.backlight_timeout !== undefined) {
    localStorage.setItem(
      BACKLIGHT_TIMEOUT_KEY,
      String(sanitizeBacklightTimeout(params.backlight_timeout))
    );
  }
  sendBacklightTimeout();
  refresh();
  startAutoRefresh();
});

Pebble.addEventListener("appmessage", function (e) {
  console.log("AppMessage from watch: " + JSON.stringify(e.payload));
  if (e.payload && e.payload.REFRESH) refresh();
});