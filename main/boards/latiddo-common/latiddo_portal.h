#ifndef LATIDDO_PORTAL_H
#define LATIDDO_PORTAL_H

#include <string>

#include "board.h"  // NetworkEventCallback

// Web portal of the Latiddo boards: a page served by the robot itself on the home network
// (http://latiddo-xxxx.local, also http://latiddo.local when it is the only robot, or
// http://<IP>), for any browser, nothing to install.
//
// - The PAGE (HTML/CSS/JS, latiddo-common/portal/index.html) is embedded gzip-compressed in
//   latiddo_portal_page.h (tools/gen_portal.py) and served at "/".
// - The API (JSON) is what the page uses, and what the chat, USB, Desk and MCP parts will reuse:
//     GET    /api/status          state, Focus, silence, time, Wi-Fi, version, board, volume,
//                                  battery ({level, charging, on_battery} or null)
//     GET    /api/today           timers, Focus, reminders ringing and coming
//     GET    /api/reminders       stored reminders
//     POST   /api/reminders       {"date":"YYYY-MM-DD","time":"HH:MM","text":"..."}
//     DELETE /api/reminders/<id>
//     POST   /api/action          {"action":"dismiss"|"talk"|"focus_start"|"focus_stop"|"vol_up"|
//                                  "vol_down"|"silence_on"|"silence_off"|"face"} ("face": a face
//                                  for a few seconds, 0.6.6, latiddo_face)
//     POST   /api/chat            {"text":"..."} -> {"reply","action","need"} (latiddo_chat)
//     GET    /api/chat            the last messages
//     POST   /api/claude          Claude usage from the Pulse bridge (same JSON as the Pulse's
//                                  /api/update; API_CLAUDE.md), kept in RAM (latiddo_infos)
//     GET    /api/claude          {"data": {...} or null}: the last one, with its texts
//     POST   /api/city            {"name","lat","lon"} (the page looks it up in Open-Meteo's
//                                  geocoding), or {"name":""} to remove it; saved in NVS
//     GET    /api/battery/log     the battery log of the last 24 h (latiddo_power::BatteryLogJson)
//     GET    /api/ota             the update by Wi-Fi (latiddo_ota::StatusJson, 0.6.7)
//     POST   /api/ota             {"action":"check"|"update"|"back"}
//     POST   /api/settings        {"listen_on_battery": true|false}, {"eye_color": "cyan"|...}
//                                  (0.6.6), and the others of SettingsPostHandler
//   /api/status also has "city", "weather", "latiddo_version" and "settings"; /api/today also
//   has "claude" (as GET /api/claude).
//   Every action goes through the same functions as the buttons and the voice tools
//   (latiddo_buttons, latiddo_reminders::Add / Delete, latiddo_focus::Start / Off,
//   latiddo_silence); the work that must run in the application task is handed to it.
//
// HTTP server of ESP-IDF on port 80, only while the robot is connected to the home Wi-Fi: it
// stops on NetworkEvent::Disconnected, which esp-wifi-connect sends (synchronously) before it
// starts its own setup server on port 80. mDNS: a name of its own, "latiddo-xxxx" (the same
// suffix as the Wi-Fi setup network), service _http._tcp; and "latiddo" too (a delegated
// host name with our IP) when no other device answers to latiddo.local.
//
// Basic protection: answers only requests whose Host is the robot's IP or one of its names
// (no DNS rebinding), and POST / DELETE only with Content-Type: application/json (a
// page on another site cannot send that without a CORS preflight, which is never allowed).
namespace latiddo_portal {

constexpr const char* kAlias = "latiddo";  // latiddo.local, when it is the only robot
constexpr int kPort = 80;

// The board's network event callback with the portal started on NetworkEvent::Connected and
// stopped on Disconnected / WifiConfigModeEnter; every event is passed on unchanged.
NetworkEventCallback WithPortal(NetworkEventCallback callback);

// "latiddo-xxxx" (lower case), the robot's own mDNS name
std::string Hostname();
// "http://latiddo-xxxx.local" (and "http://latiddo.local" when it answers to it) and
// "http://<IP>", or "" while not connected
std::string Address();

// self.portal.address ("¿cuál es tu dirección?"); once, from the board's InitializeTools()
void RegisterTools();

}  // namespace latiddo_portal

#endif  // LATIDDO_PORTAL_H
