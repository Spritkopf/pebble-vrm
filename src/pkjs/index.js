// Victron VRM PebbleKit JS (Sub-Task 3 of PLAN.md)
//
// Fetches live telemetry from the VRM API v2 and pushes the six metrics to the
// watch over AppMessage:
//   AC Import, AC Export, PV Production, AC Load, Battery SOC (%), Battery Power (W)
//
// Credentials are never hardcoded in source:
//   1. localStorage (set via the Pebble configuration page below) takes precedence
//   2. dev fallback: gitignored generated src/pkjs/credentials.js
//      (created by scripts/gen_credentials.py from config.json + .token)

var VRM_API_BASE = "https://vrmapi.victronenergy.com/v2";
var STALE_AFTER_S = 15 * 60; // mark data older than this as stale

var devCreds = require("./credentials.js");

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

function nowHHMM() {
  var d = new Date();
  var h = d.getHours();
  var m = d.getMinutes();
  return (h < 10 ? "0" : "") + h + ":" + (m < 10 ? "0" : "") + m;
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

  // sign convention: + = import, - = export
  var acImport = 0;
  var acExport = 0;
  for (var i = 0; i < gridW.length; i++) {
    if (gridW[i] > 0) acImport += gridW[i];
    else acExport += -gridW[i];
  }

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
    acImport: acImport,
    acExport: acExport,
    pvW: pvW,
    loadW: loadW,
    socPct: socPct,
    battW: battW,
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
  var creds = getCredentials();
  if (!creds.id || !creds.token) {
    sendToWatch({ STATUS: "No credentials configured" });
    return;
  }

  sendToWatch({ STATUS: "Loading..." });

  var xhr = new XMLHttpRequest();
  xhr.open("GET", VRM_API_BASE + "/installations/" + creds.id + "/diagnostics", true);
  xhr.setRequestHeader("x-authorization", "Token " + creds.token);
  xhr.onload = function () {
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
      var updated = nowHHMM();
      var payload = {
        AC_IMPORT: fmtW(m.acImport),
        AC_EXPORT: fmtW(m.acExport),
        PV_PRODUCTION: fmtW(m.pvW),
        AC_LOAD: fmtW(m.loadW),
        BATTERY_SOC: fmtPct(m.socPct),
        BATTERY_POWER: fmtW(m.battW),
        UPDATED: updated,
      };
      payload.STATUS =
        m.ageS !== null && m.ageS > STALE_AFTER_S
          ? "Updated " + updated + " (stale)"
          : "Updated " + updated;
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
    sendToWatch({ STATUS: "Network error" });
  };
  xhr.send();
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

function escAttr(s) {
  return String(s)
    .replace(/&/g, "&amp;")
    .replace(/</g, "&lt;")
    .replace(/>/g, "&gt;")
    .replace(/"/g, "&quot;");
}

function buildConfigPage(currentId, currentToken) {
  return (
    '<!DOCTYPE html><html><head>' +
    '<meta name="viewport" content="width=device-width,initial-scale=1">' +
    "<title>Victron VRM</title>" +
    "<style>" +
    "body{font-family:system-ui,sans-serif;margin:0;padding:16px;background:#111417;color:#e8ecef}" +
    "h1{font-size:18px;margin:0 0 4px}" +
    ".sub{color:#93a1ad;font-size:13px;margin:0 0 16px;line-height:1.4}" +
    "label{display:block;font-size:13px;color:#c3ccd4;margin:12px 0 4px}" +
    "input{width:100%;box-sizing:border-box;padding:10px;font-size:16px;border-radius:8px;" +
    "border:1px solid #333c44;background:#1b2127;color:#fff}" +
    "button{margin-top:20px;width:100%;padding:12px;font-size:16px;border:0;border-radius:8px;" +
    "background:#0a84ff;color:#fff}" +
    ".hint{font-size:12px;color:#7d8a94;margin-top:14px;line-height:1.4}" +
    "</style></head><body>" +
    "<h1>Victron VRM</h1>" +
    '<p class="sub">Enter your VRM installation ID and API token ' +
    "(VRM portal &rarr; Settings &rarr; Apps API).</p>" +
    '<form id="f">' +
    '<label for="iid">Installation ID</label>' +
    '<input id="iid" name="installation_id" inputmode="numeric" value="' +
    escAttr(currentId) + '">' +
    '<label for="tok">Access token</label>' +
    '<input id="tok" name="token" value="' + escAttr(currentToken) + '">' +
    '<button type="submit">Save</button>' +
    '<p class="hint">The watch refreshes automatically after saving. ' +
    "Clearing a field removes that credential.</p>" +
    "</form>" +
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
    "'&token='+encodeURIComponent(tok);" +
    "});" +
    "</script></body></html>"
  );
}

Pebble.addEventListener("showConfiguration", function () {
  var creds = getCredentials();
  var html = buildConfigPage(creds.id, creds.token);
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
  refresh();
});

// --- events ----------------------------------------------------------------

Pebble.addEventListener("ready", function () {
  console.log("pkjs ready");
  // Proactive initial fetch: avoids the startup AppMessage race (the watch's
  // launch message can be sent before pkjs is connected and would be lost).
  refresh();
});

Pebble.addEventListener("appmessage", function (e) {
  console.log("AppMessage from watch: " + JSON.stringify(e.payload));
  if (e.payload && e.payload.REFRESH) refresh();
});