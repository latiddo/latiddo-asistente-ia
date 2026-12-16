#ifndef LATIDDO_OTA_H
#define LATIDDO_OTA_H

#include <string>

// Update by Wi-Fi from the portal (0.6.7, Ajustes → General → «Buscar actualización»).
//
// - Check: GET https://releases.latiddo.com/robot/<board>/latest.json. The official shape (decided
//   23/11/2026), everything at the top:
//     {"version": "0.6.8", "date": "2026-11-24", "notes": ["...", "..."],
//      "url": "https://releases.latiddo.com/robot/latiddo-proto/LatiddoRobot-0.6.8-diy-app.bin",
//      "size": 4356640, "sha256": "<64 hex>"}
//   (other keys, e.g. "licenses", are ignored). Versions never carry «-beta» (0.6.8, 0.6.9…): the
//   word beta only on the web and in the notes. Accepted only for compatibility (0.6.8): the
//   0.6.2-beta template's shape, the app in "app": {"url", "size", "sha256"}, the notes in
//   "notes_es", the date in "released", "firmware_version" compared instead of "version".
//   ("url": a name next to latest.json or an https address of releases.latiddo.com, never
//   another site: latiddo_ota_rules::AppUrl). Newer than this one (CompareVersions): «available».
// - Update: the app (xiaozhi.bin, never the assets) streamed into the other OTA slot, SHA-256
//   computed on the way; the slot only becomes the boot one when the size, the SHA-256 and the
//   image check (esp_ota_end) are right. Then a restart. NVS (Wi-Fi, settings, reminders, habits)
//   and the assets are never touched.
// - Going back: the bootloader's rollback (CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE): the new app
//   starts «pending»; 0.6.31: it becomes valid kConfirmMs after the audio service and the screen
//   started (OnStarted, from Application::Initialize), with or without Wi-Fi; the AI's server
//   answering no longer confirms it (application.cc). Rule: latiddo_ota_rules::KeepNewApp. A crash
//   or a restart before that: the bootloader starts the previous app again, and the portal says so
//   (status "rolled_back").
//   «Volver a la versión anterior» (Back) starts the other slot's app on purpose, when it is valid.
// - The download runs in its own task at low priority, with the Wi-Fi out of its power save (0.6.8);
//   the robot goes on working meanwhile and its screen shows «Actualizando 45 %».
namespace latiddo_ota {

constexpr int kConfirmMs = 60 * 1000;

void Init();           // once at start-up: notes the rollback / pending state
// Application::Initialize, once the audio service and the screen are up (0.6.31): the confirmation
// timer of a new version (kConfirmMs), with or without Wi-Fi
void OnStarted(bool audio_started, bool display_started);

// Portal (any task). False and `error` in Spanish when it cannot start.
bool Check(std::string* error);
bool Update(std::string* error);
bool Back(std::string* error);
// {"state": "idle"|"checking"|"none"|"available"|"downloading"|"done"|"error", "current", "board",
//  "latest", "date", "notes": [...], "size", "pct", "error", "slot", "slot_size", "pending": bool,
//  "rolled_back": "0.6.7" | null, "previous": "0.6.6" | null}
std::string StatusJson();

}  // namespace latiddo_ota

#endif  // LATIDDO_OTA_H
