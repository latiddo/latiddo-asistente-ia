# Latiddo robot: Claude usage API (`/api/claude`)

The Latiddo robot (latiddo-proto, latiddo-waveshare-154) shows your Claude usage limits on its
"Claude" info screen and in its web portal. It does not compute them: something on your
computer sends them, the same way the Pulse bridge (`claude-bridge/`) sends them to a Latiddo
Pulse. The robot accepts **the same JSON as the Pulse's `POST /api/update`**, so the bridge
only needs a second URL.

## Send: `POST /api/claude`

```
POST http://<robot>/api/claude
Content-Type: application/json

{"sesion": 20, "semanal": 35, "session_reset_s": 3900, "weekly_reset_s": 223199, "fable": 0}
```

`<robot>` is the robot's IP, `latiddo-xxxx.local` (its own name, shown in the portal under
Ajustes) or `latiddo.local` (only while it is the only robot on the network).

| Field | Type | Required | Meaning |
|---|---|---|---|
| `sesion` | number 0-100 | yes | 5-hour session usage, % (rounded) |
| `semanal` | number 0-100 | yes | 7-day usage (all models), % |
| `session_reset_s` | number ≥ 0 | no | seconds until the session resets; the robot counts down from here |
| `weekly_reset_s` | number ≥ 0 | no | seconds until the weekly reset; shown as a countdown on the Claude screen and in the portal (`3d 16h`, `16h 20m`, `1h 05m`, `45m`; 0.6.14) and as `lun 02:00` (robot local time) in `week_reset` and the voice answer |
| `reset_h`, `reset_m` | numbers | no | used for the session reset when `session_reset_s` is missing |
| `reset_label` | string `"Mon 02:00"` | no | used for the weekly reset when `weekly_reset_s` is missing or the robot has no clock yet (English 3-letter day, 24 h time) |
| `fable` | number 0-100 | no | "Current week (Fable)" %. Leave it out when `/usage` has no Fable line: the robot then hides the Fable bar |
| `bridge_version` | string `"1.2.0"` | no | the bridge's version; Ajustes → Claude says when a newer one is published (as the Pulse does) |

Every other field (`extra_used`, `extra_limit`, `extra_label`, ...) is ignored, so the bridge's
payload can be sent unchanged. `GET /api/status` has `"device": "latiddo-robot"` (a Pulse says
`"latiddo"`), so the bridge's setup recognises the robot. Body: 1 KB at most. No password:
the robot portal has no login yet (same LAN only).

Answers (JSON, UTF-8):

- `200 {"ok":true,"message":"Datos de Claude recibidos"}`
- `400 {"ok":false,"error":"Faltan «sesion» y «semanal» (números de 0 a 100)"}`: missing,
  not a number, or out of 0-100 (also bad `fable`, invalid JSON, empty or too long body).
- `415`: the `Content-Type` is not `application/json`.
- `403`: the `Host` header is not the robot's IP or one of its `.local` names (protection
  against DNS rebinding). Send to the IP or name directly; no proxy that rewrites `Host`.

The robot stamps the data when it arrives (there is no timestamp field) and keeps the last
one in RAM only (lost on restart). Its Claude screen shows `● en vivo` while the last data is
at most 10 minutes old, then `hace X min` in grey. So send at least every few minutes, also
when nothing changed (as the bridge's heartbeat already does every 90 s). Sending is not
"activity": it never wakes the robot's screen or changes what it shows.

## Claude Code's live state: `POST /api/claude-state`

The bridge's Claude Code hooks (installed with `--with-hooks`) send the same JSON as to the
Pulse's `/claude-state`: `{"event": "PermissionRequest", "state": "needs_you", "sid": "a1b2c3d4",
"ts": 1763740000000, "bridge_version": "1.2.0"}`. `state`: `working`, `needs_you`, `done`,
`error`, `end` or `idle`; `sid`: a short hash of the session (1-8 hex digits); `ts`: the
computer's time in ms (an older event of a session than the last one is ignored). Only that:
never prompts, files or tool output. `200 {"ok":true,...}`, `400` when `state` or `sid` is
missing. Test without Claude Code:

Since 0.6.15, from the bridge 1.4: `"auto": true` on every hook of a turn Claude Code started by
itself (a background task's notice): it does not count as «trabajando» (needs_you and done still
show); and `"project"`, the name of the session's folder (never the path, at most 48 bytes; only
with the bridge's switch «Nombre del proyecto en «trabajando»» on for this Latiddo, off by default),
in the hooks of state `working`. The snapshot (`"event": "Snapshot"`, every 2 min) brings both in
each session and may be up to 2 KB (the other requests 1 KB). With one session working that counts
the line at the bottom says «● latiddo-web · trabajando» (the project in place of «Claude Code»,
cut with dots when long), with two or more «● Claude Code · 2 trabajando». The Pulse never gets
these keys. The line shows on the face and on the Claude screen (its own row under Fable), never
over the other info screens; Ajustes → Claude → «Trabajando» is on by default since 0.6.15.

```
curl -X POST http://192.168.1.50/api/claude-state -H "Content-Type: application/json" -d "{\"event\":\"test\",\"state\":\"needs_you\",\"sid\":\"7e57\",\"ts\":0}"
```

## Read: `GET /api/claude`

```json
{"data": {"session": 20, "week": 35, "fable": 0, "session_reset": "1 h 05", "week_reset": "lun 02:00",
          "live": true, "age": "", "age_s": 42}}
```

`data` is `null` until the first `POST`. `fable` is `null` when it was not sent. The texts are
the ones on the robot's screen.

## Examples

curl (Windows 10+ has `curl.exe`):

```
curl -X POST http://192.168.1.50/api/claude -H "Content-Type: application/json" -d "{\"sesion\":20,\"semanal\":35,\"session_reset_s\":3900,\"weekly_reset_s\":223199,\"fable\":0}"
curl http://192.168.1.50/api/claude
```

PowerShell:

```powershell
$body = @{ sesion = 20; semanal = 35; session_reset_s = 3900; weekly_reset_s = 223199; fable = 0 } | ConvertTo-Json
Invoke-RestMethod -Method Post -Uri http://192.168.1.50/api/claude -ContentType 'application/json' -Body $body
Invoke-RestMethod http://192.168.1.50/api/claude
```

Python, standard library only (what the bridge already does, with the robot's URL):

```python
import json, urllib.request
req = urllib.request.Request("http://192.168.1.50/api/claude", data=json.dumps(payload).encode(),
                             method="POST", headers={"Content-Type": "application/json"})
opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))  # LAN: never via a proxy
opener.open(req, timeout=1.5).read(256)
```

## From a browser script on claude.ai

A plain `fetch()` from a page of `https://claude.ai` to `http://latiddo.local` does not work:

1. **Mixed content.** An HTTPS page cannot call an `http://` address; the browser blocks it
   before sending anything. The robot only serves HTTP (no certificate on a local device).
   Recent Chrome versions can allow it for local addresses with the "local network access"
   permission and extra `fetch` options; that path is not tested with the robot.
2. **CORS.** `Content-Type: application/json` makes the browser send a preflight `OPTIONS`
   first. The robot never answers preflights (that is how it keeps other web pages from
   changing it), so the `POST` would be refused anyway. Making it work would need, on the
   robot, an `OPTIONS /api/claude` answer with
   `Access-Control-Allow-Origin: https://claude.ai`, `Access-Control-Allow-Methods: POST`,
   `Access-Control-Allow-Headers: Content-Type` and the same `Access-Control-Allow-Origin` on
   the `POST` answer.
3. **Private Network Access.** Chrome also sends `Access-Control-Request-Private-Network: true`
   in that preflight and needs `Access-Control-Allow-Private-Network: true` back.

**`GM_xmlhttpRequest` (Tampermonkey, Violentmonkey) avoids all three**: the request is made by
the extension, not by the page, so there is no mixed-content block, no CORS and no Private
Network Access check. The robot needs nothing extra. The script must declare the robot in
`@connect` (the extension asks once to allow it):

```js
// ==UserScript==
// @name        Claude usage to Latiddo
// @match       https://claude.ai/*
// @grant       GM_xmlhttpRequest
// @connect     latiddo.local
// @connect     192.168.1.50
// ==/UserScript==
function sendToLatiddo(payload) {  // payload: {sesion, semanal, session_reset_s, weekly_reset_s, fable?}
  GM_xmlhttpRequest({
    method: "POST",
    url: "http://latiddo.local/api/claude",
    headers: {"Content-Type": "application/json"},
    data: JSON.stringify(payload),
    timeout: 3000,
    onload: r => { if (r.status !== 200) console.warn("Latiddo:", r.status, r.responseText); },
    onerror: () => console.warn("Latiddo: no answer"),
  });
}
```

`latiddo.local` needs mDNS on the computer (Windows 10+, macOS, most Linux): if it does not
resolve, use the robot's IP or its own `latiddo-xxxx.local` name.

## Privacy

Only usage percentages and reset times go to the robot, on your local network. Nothing about
conversations, no tokens or credentials. The robot sends nothing anywhere with them.
