#ifndef LATIDDO_HOME_H
#define LATIDDO_HOME_H

#include <string>

// Home Assistant (0.6.21): latiddo_home_rules decides what is sent and read; this keeps the settings
// and does the request, like «Buscar en internet» (latiddo_websearch).
// - Settings in lnvs (latiddo_lnvs), namespace "home": "url" and "token". Set only from the portal
//   (Ajustes → Conexiones → Home Assistant). Another address erases the token.
// - self.home(texto): offered to the AI server only with an address and a token (McpTool's visible),
//   so a Latiddo without Home Assistant has one tool less. Saving or forgetting it reconnects to the
//   server (it reads the tools only when it connects).
// - The order goes from Latiddo to Home Assistant inside the user's network (POST
//   /api/conversation/process): it works with xiaozhi.me and with the user's own server alike.
// - The request runs in its own task, the caller waits up to kTimeoutMs + 2 s. One at a time.
// - The token never leaves Latiddo except to Home Assistant: the portal sees Mask() only, the serial
//   log never has it, nor the order's words.
namespace latiddo_home {

void Init();  // once, from the board's InitializeTools(): the settings and the tool

// The portal (GET /api/home): {"url","token":"••••••••ab12","ready",("test"),("apply")}
std::string SettingsJson();
// {"action":"save",("url"),("token")} | {"action":"forget"}: false and a Spanish reason when nothing
// was saved
bool Save(const std::string& action, const std::string& url, bool has_url, const std::string& token, bool has_token,
          std::string* message);
// «Probar»: GET /api/config with the saved settings in its own task, returns at once; the result comes
// in SettingsJson()'s "test" ({"state":"running"|"ok"|"error","message"}), the page asks every second
bool StartTest(std::string* message);

// The last order that failed since the start: {"up_s","kind","code","ms"} or null (never the words, the
// address nor the token). In GET /api/debug/events.
std::string LastErrorJson();

}  // namespace latiddo_home

#endif  // LATIDDO_HOME_H
