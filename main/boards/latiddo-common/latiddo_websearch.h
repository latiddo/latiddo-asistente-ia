#ifndef LATIDDO_WEBSEARCH_H
#define LATIDDO_WEBSEARCH_H

#include <string>

// «Buscar en internet» (0.6.16): latiddo_websearch_rules decides what is sent and read; this keeps
// the settings and does the request.
// - Settings in lnvs (latiddo_lnvs), namespace "websearch": the service ("xiaozhi" by default), a key
//   per service (Tavily, Exa) and SearXNG's address. Set only from the portal (Ajustes → Conexiones).
// - self.web.search(query): offered to the server only with Tavily, Exa or SearXNG (McpTool's
//   visible); with xiaozhi.me the server searches by itself and Latiddo offers nothing, so they
//   never both search for the same question. Changing it in the portal reconnects to the server.
// - The request runs in its own task (TLS needs its stack), the caller waits up to kTimeoutMs + 2 s.
//   One at a time; at least 40 KB of internal RAM free.
// - On screen, at the bottom: «Buscando en internet...», then «Fuente: dominio» or the error.
// - The key never leaves Latiddo except to its service: the portal and the log only see MaskKey.
namespace latiddo_websearch {

void Init();  // once, from the board's InitializeTools(): the settings and the tool

// The portal: {"provider","providers":[{"id","name","key":"••••3f9a"}],"searxng",("test"),("apply"),("usage")}
// "apply":{"state":"waiting"|"connecting"|"done"|"failed"}: the reconnection after the last Save that
// offered or took away self.web.search (Application::LatiddoReconnectServer)
// "usage" (0.6.17, «Ver saldo»): {"state":"running"|"ok"|"error",("message"),("note"),("age_s","plan",
// "plan_used","plan_limit","key_used","key_limit","paygo_used","paygo_limit")}: the last balance of
// Tavily, kept in RAM with its age (also under a later error); a count Tavily did not give is left out
// (key_limit out: no limit of its own)
std::string SettingsJson();
// {"action":"save","provider",("key")?,("searxng")?} | {"action":"forget","provider"}: false and a
// Spanish reason when it cannot be saved. Going from xiaozhi.me to another search or back, Latiddo
// connects to the server again: xiaozhi.me reads the tools only when it connects (0.6.16)
bool Save(const std::string& action, const std::string& provider, const std::string& key, bool has_key,
          const std::string& searxng, bool has_searxng, std::string* message);
// «Probar»: starts one search with the saved settings in its own task and returns at once. The
// result comes in SettingsJson()'s "test": {"state":"running"|"ok"|"error","message"}, e.g.
// «Funciona: 3 resultados en 1,4 s» or the error; the portal asks every second.
bool StartTest(std::string* message);
// «Ver saldo» (0.6.17, Tavily only): GET https://api.tavily.com/usage with the saved Tavily key, in its
// own task; returns at once and the page asks GET /api/websearch every second for "usage". It spends
// no credits, but Tavily allows 10 every 10 minutes: at most one every minute (or what a 429 asked),
// else the last balance stays with a "note" of when to ask again. A new or removed key forgets it.
// Never in the search diary (LastErrorJson).
bool StartUsage(std::string* message);

// The last search that failed, also after a power cut (kept in lnvs): {"utc","up_s","provider","kind",
// "code","text","ms","internal_free","internal_block","psram_block"} or null. In GET /api/debug/events.
// Never the query nor the key.
std::string LastErrorJson();

}  // namespace latiddo_websearch

#endif  // LATIDDO_WEBSEARCH_H
