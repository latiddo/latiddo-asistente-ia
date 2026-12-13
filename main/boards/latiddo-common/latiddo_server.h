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

namespace latiddo_server {

// The server this start-up uses: true for the user's own (a valid wifi.ota_url)
bool Custom();
// «xiaozhi.me» / «tu servidor», for sentences («Busca tu servidor»)
const char* ServiceName();

// application.cc: how the server answered (the OTA check at start-up; the protocol it gave; the
// voice channel opening or a network error), for «no contesta» in the portal
void NoteCheck(bool ok);
void NoteProtocol(bool mqtt);
void NoteChannel(bool ok);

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
// protocol, ok, pending, left, request, result}
void AddStatus(cJSON* root);

}  // namespace latiddo_server

#endif  // LATIDDO_SERVER_H
