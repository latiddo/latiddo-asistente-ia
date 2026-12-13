#ifndef LATIDDO_WEBSEARCH_RULES_H
#define LATIDDO_WEBSEARCH_RULES_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// «Buscar en internet» (0.6.16). Plain C++ (no ESP-IDF): tests/websearch_test.cc. latiddo_websearch
// keeps the settings (lnvs), offers the voice tool and does the request; what it sends and how it
// reads the answer is here.
// - xiaozhi.me (the default): Latiddo offers no tool; the server searches by itself, if «Web Search»
//   is on in its console.
// - Tavily, Exa (the user's own key) or SearXNG at home (its address, set only in the portal):
//   self.web.search(query) gets only the text to search, never an address. SearXNG: only
//   GET <address>/search?q=...&format=json.
// - At most kMaxResults results, titles and snippets cut, only the domain of each: the text for the
//   model stays under kMaxToolText bytes.
// - The key is never shown whole: MaskKey (the last 4 characters).
namespace latiddo_websearch_rules {

enum class Provider { kXiaozhi, kTavily, kExa, kSearxng };

constexpr size_t kMaxQuery = 200;         // bytes
constexpr int kMaxResults = 3;
constexpr size_t kMaxTitle = 80;          // characters
constexpr size_t kMaxSnippet = 300;       // characters
constexpr size_t kMinKey = 8;
constexpr size_t kMaxKey = 128;
constexpr size_t kMaxBaseUrl = 128;
constexpr size_t kMaxAnswer = 128 * 1024; // bytes read of an answer, at most
constexpr size_t kMaxToolText = 1500;     // bytes for the model
constexpr int kTimeoutMs = 8000;
constexpr const char* kTavilyUrl = "https://api.tavily.com/search";
constexpr const char* kExaUrl = "https://api.exa.ai/search";

const char* ProviderId(Provider p);    // "xiaozhi", "tavily", "exa", "searxng"
const char* ProviderName(Provider p);  // "xiaozhi.me", "Tavily", "Exa", "SearXNG"
bool ParseProvider(const std::string& id, Provider* out);
bool NeedsKey(Provider p);             // Tavily, Exa

// Control characters to spaces, spaces collapsed, trimmed, cut at kMaxQuery bytes (UTF-8 safe)
std::string CleanQuery(const std::string& text);
// RFC 3986: unreserved characters kept, every other byte %XX
std::string UrlEncode(const std::string& text);
// SearXNG's address: http(s)://host[:port][/path], no user, no query, no fragment, no spaces;
// scheme and host lower case, no trailing '/'. False and a Spanish reason when it is not one.
bool CleanBaseUrl(const std::string& in, std::string* out, std::string* error);
// A key: trimmed, printable ASCII only, kMinKey..kMaxKey. False and a Spanish reason.
bool CleanKey(const std::string& in, std::string* out, std::string* error);
// "••••••••3f9a"; "" for no key; a key of 4 characters or fewer shows none of them
std::string MaskKey(const std::string& key);

struct Request {
    std::string method;
    std::string url;
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;
};
// False (and a reason) for xiaozhi.me, a missing key or address, an empty query
bool BuildRequest(Provider p, const std::string& base_url, const std::string& key, const std::string& query,
                  Request* out, std::string* error);

struct Result {
    std::string title;
    std::string snippet;
    std::string domain;
};
// The first kMaxResults results of an answer (cut answers too: only whole results count). False
// and a reason when there is no "results" list at all.
bool ParseResults(Provider p, const std::string& body, std::vector<Result>* out, std::string* error);

// Tags out, the common entities decoded, spaces collapsed
std::string StripHtml(const std::string& text);
// At most max characters (UTF-8), "…" when cut
std::string Cut(const std::string& text, size_t max_chars);
// "https://www.example.com:8080/a" -> "example.com"
std::string Domain(const std::string& url);

// The tool's answer for the model: the results, or that there were none
std::string ToolText(const std::string& query, const std::vector<Result>& results);
// For the screen: «Fuente: es.wikipedia.org» (the first result), "" without results
std::string SourceLine(const std::vector<Result>& results);
// An HTTP status (or -1: no connection / no answer in time) as a short Spanish text, for the screen
// and for the model
std::string ErrorText(Provider p, int status);

// ---- why a search failed (0.6.16): one text per cause, not «no responde» for all
// The memory a search needs. mbedTLS keeps its buffers in PSRAM here (CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC,
// 16 KB in + 4 KB out + the handshake); the request's task stack (8 KB) and lwIP are internal RAM.
constexpr size_t kMinInternalFree = 40 * 1024;
constexpr size_t kMinInternalBlock = 12 * 1024;   // the largest free block of internal RAM
constexpr size_t kMinPsramBlock = 40 * 1024;      // the largest free block of PSRAM
struct Memory {
    size_t internal_free = 0;
    size_t internal_block = 0;  // the largest free block
    size_t psram_block = 0;
};
// False and *why («Latiddo no tiene memoria libre ahora (bloque libre más grande: 9 KB; hacen falta 12)»)
bool EnoughMemory(const Memory& m, std::string* why);

// Where the connection stopped (latiddo_websearch maps the network library's error to it)
enum class Stage { kDns, kConnect, kTls, kTimeout, kOther };
enum class Failure : uint8_t {  // its number goes in /api/debug/events ("search_fail")
    kNone = 0,
    kNoWifi = 1,
    kMemory = 2,      // checked before searching
    kDns = 3,
    kConnect = 4,
    kTls = 5,
    kTlsMemory = 6,   // the TLS failed and memory was short then (or mbedTLS could not set up)
    kTimeout = 7,
    kHttp = 8,        // an answer with an error status
    kAnswer = 9,      // an answer not understood
    kBusy = 10,
    kNoSocket = 11,   // no free socket for the connection (0.6.16: the portal, MQTT and the audio
                      // had them all), whatever the stage
};
constexpr int kTlsSetupFailed = 0x8017;  // ESP_ERR_MBEDTLS_SSL_SETUP_FAILED: mbedTLS could not allocate
constexpr int kNoSocketNative = 0x8002;  // ESP_ERR_ESP_TLS_CANNOT_CREATE_SOCKET: lwIP had no socket left
// The cause from where it stopped, the library's native code (an esp_err_t) and the memory right after
Failure Classify(Stage stage, int native, const Memory& after);
const char* FailureId(Failure f);  // "dns", "tls_memory"... for the log and /api/debug/events
// The short Spanish text, for the screen, the portal («Probar») and the model. `code`: the native
// code (kTls: shown as 0x801A), the HTTP status (kHttp)
std::string FailText(Provider p, Failure f, int code);

// ---- Tavily's balance (0.6.17): GET kTavilyUsageUrl with the same Bearer key as the searches. It
// spends no credits, but Tavily allows only 10 of them every 10 minutes: Latiddo asks only when
// «Ver saldo» is pressed in the portal, at most once every kUsageMinSeconds (or what a 429 asked),
// and keeps the last balance in RAM. Exa gives no balance for a key; xiaozhi.me and SearXNG have none.
constexpr const char* kTavilyUsageUrl = "https://api.tavily.com/usage";
constexpr int kUsageMinSeconds = 60;
constexpr size_t kMaxPlanName = 40;  // characters
struct Usage {
    std::string plan;       // account.current_plan ("Researcher"...), "" when not said
    long plan_used = -1;    // account.plan_usage: credits of the plan this month (all its keys); -1 not said
    long plan_limit = -1;   // account.plan_limit; -1 not said (or 0)
    long key_used = -1;     // key.usage: credits of this key; -1 not said
    long key_limit = -1;    // key.limit; -1: no limit of its own (null)
    long paygo_used = -1;   // account.paygo_usage; -1 not said
    long paygo_limit = -1;  // account.paygo_limit; -1: no pay as you go (or 0)
};
// False (and a reason) for a missing key
bool BuildUsageRequest(const std::string& key, Request* out, std::string* error);
// Tavily's answer (status 200). False and a reason when it has neither "key" nor "account", or no
// count at all. Negative or non-number values count as not said.
bool ParseUsage(const std::string& body, Usage* out, std::string* error);
// For the serial log: "plan 37/1000 (Researcher), key 37/-, paygo -/-" (never the key)
std::string UsageLog(const Usage& u);
// Seconds of a Retry-After header (only the number form), -1 when there is none
int ParseRetryAfter(const std::string& header);
// «Ver saldo» pressed: may Latiddo ask now? since_s: seconds since the last ask (-1: never);
// retry_after_s: what Tavily asked with its last 429 (-1: nothing). False and *wait_s when not.
bool UsageMayAsk(int since_s, int retry_after_s, int* wait_s);
// "40 s", "3 min" (rounded up)
std::string WaitText(int seconds);
// A status other than 200: 401/403 «Tavily no acepta la clave», 429 «Tavily pide esperar 3 min para
// volver a consultar el saldo», else «Tavily respondió con error 500»
std::string UsageErrorText(int status, int retry_after_s);

}  // namespace latiddo_websearch_rules

#endif  // LATIDDO_WEBSEARCH_RULES_H
