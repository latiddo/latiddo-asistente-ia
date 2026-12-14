#ifndef LATIDDO_SERVER_H
#define LATIDDO_SERVER_H

// The AI's server (0.6.20): xiaozhi.me («Nube», the factory one, CONFIG_OTA_URL) or the user's own
// Xiaozhi server, by the address of its OTA saved in NVS wifi.ota_url (the same key as «Custom
// OTA URL» of the Wi-Fi setup page; Ota::GetCheckVersionUrl reads it at every start-up). The OTA
// answers with the WebSocket (or MQTT) address: Latiddo never takes a WebSocket address itself.
//
// From the portal (Ajustes → Avanzado):
// - another server: Request() puts «¿Cambiar de servidor?» on Latiddo's screen for
//   latiddo_server_rules::kConfirmSeconds; a click saves it and restarts, a double click or
//   nothing cancels it (anyone on the Wi-Fi can open the portal: the click proves someone is at
//   the robot)
// - back to xiaozhi.me: Reset() at once (the portal asks first), and restarts
// The rules (URL check, host, texts, the confirmation): latiddo_server_rules.

#include <string>

#include <cJSON.h>

#include "latiddo_server_rules.h"

namespace latiddo_server {

// The server this start-up uses: true for the user's own (a valid wifi.ota_url)
bool Custom();
// «xiaozhi.me» / «tu servidor», for sentences («Busca tu servidor»)
const char* ServiceName();

// application.cc: how the server answered (the OTA check at start-up; the protocol it gave; the
// voice channel opening or a network error), for «no contesta» in the portal. A failed check
// (0.6.30): its error (NetworkError::ToString()) and the seconds to the next one, for «No
// encuentro mi servidor» (screen and portal); when your own server's name did not resolve, it
// also asks the DNS for releases.latiddo.com (rules::kProbeHost), to tell a wrong name from a
// network without internet (in this task, a few seconds at most)
void NoteCheck(bool ok, const std::string& detail = "", int retry_s = 0);
void NoteProtocol(bool mqtt);
void NoteChannel(bool ok);

// The failed checks in a row (0 after a good one) and why the last one failed
struct Failure {
    int failures = 0;
    latiddo_server_rules::Cause cause = latiddo_server_rules::Cause::kNone;
    int http_status = 0;
    bool custom = false;
    std::string host;   // your own server's "192.168.1.20:8003" ("" xiaozhi.me)
    int retry_left_s = 0;  // to the next check (0: under way)
};
Failure GetFailure();

// «Reintentar ahora» while the check at start-up fails: the portal's button and a click on
// Latiddo (latiddo_buttons). The next check at once, never sooner than
// rules::kMinRetryGapS after the last failure. False (and why) when nothing fails.
bool RequestRetry(std::string* message);
// latiddo_buttons: true when the click was that «Reintentar ahora» (nothing else then: no
// conversation, the Idle that let the standard UI in during the activation)
bool HandleRetryClick();
// application.cc, every second of the wait: true when the next check must start now
bool RetryNow();

// Portal: another server. False (and why, in Spanish) when the URL is not valid, it is the one in
// use, another change waits, or Latiddo is busy («Reflejos», the travel mode); true: waiting for
// the click on Latiddo (the portal follows it in /api/status, server.request / server.result)
bool Request(const std::string& url, std::string* message);
// Portal: back to xiaozhi.me (erases wifi.ota_url and restarts; nothing when already on it)
bool Reset(std::string* message);

// Buttons (latiddo_buttons), before anything else: true when the click / double click answered
// «¿Cambiar de servidor?»
bool HandleClick();
bool HandleDoubleClick();
bool Pending();

// The display's tick (also expires the confirmation)
struct View {
    bool pending = false;
    std::string host;   // "192.168.1.20:8003"
    bool local = false;  // a host of the home network
    int left_s = 0;
};
View GetView();

// /api/status: "server": {custom, label, service, url (without user:password@), host, local,
// protocol, ok, pending, left, request, result; after a failed check: why (rules::CauseName),
// why_short (the words on the screen), why_text, retry (s), failures}
void AddStatus(cJSON* root);

}  // namespace latiddo_server

#endif  // LATIDDO_SERVER_H
