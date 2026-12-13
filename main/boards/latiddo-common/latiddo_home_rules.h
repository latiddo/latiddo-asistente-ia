#ifndef LATIDDO_HOME_RULES_H
#define LATIDDO_HOME_RULES_H

#include <cstddef>
#include <string>
#include <vector>

#include "latiddo_websearch_rules.h"

// Home Assistant (0.6.21). Plain C++ (no ESP-IDF): tests/home_test.cc. latiddo_home keeps the address
// and the token (lnvs), offers the voice tool and does the request; what it sends and how it reads the
// answer is here.
// - self.home(texto): Latiddo sends the user's order, as words, to Home Assistant's Assist
//   (POST <address>/api/conversation/process with the token) from inside the user's network. Home
//   Assistant finds the device and does it; the AI server (xiaozhi.me or the user's own) never sees the
//   address nor the token, only the tool and Home Assistant's short answer.
// - «Probar»: GET <address>/api/config (needs the token, changes nothing).
// - The token is never shown whole (Mask: the last 4 characters), never logged, never in /api/status.
// - Changing the address erases the token (the portal has no password: else anyone on the network
//   could point Latiddo at another machine and get the token with the next order).
namespace latiddo_home_rules {

using latiddo_websearch_rules::Failure;
using latiddo_websearch_rules::Request;

constexpr size_t kMaxText = 200;          // bytes of an order
constexpr size_t kMinToken = 20;
constexpr size_t kMaxToken = 400;         // a long-lived token is about 183 characters
constexpr size_t kMaxUrl = 128;
constexpr size_t kMaxAnswer = 64 * 1024;  // bytes read of an answer, at most (/api/config lists every component)
constexpr size_t kMaxSpeech = 240;        // characters of Home Assistant's answer for the model
constexpr size_t kMaxScreen = 40;         // characters on the screen line
constexpr int kTimeoutMs = 8000;
constexpr const char* kLanguage = "es";

// The address: [http(s)://]host[:port][/path]. Without scheme: http://. A trailing «/api» and «/» go;
// no user, no query, no fragment, no spaces; scheme and host lower case. False and a Spanish reason.
bool CleanUrl(const std::string& in, std::string* out, std::string* error);
// A token: trimmed, a leading «Bearer » taken away, printable ASCII without spaces, kMinToken..kMaxToken
bool CleanToken(const std::string& in, std::string* out, std::string* error);
// "••••••••ab12"; "" for none
std::string Mask(const std::string& token);
// "http://192.168.1.20:8123/x" -> "192.168.1.20:8123" (for the messages)
std::string HostPort(const std::string& url);
// The host when it is a «.local» name over http (Latiddo asks for it with mDNS): "homeassistant.local"
bool MdnsHost(const std::string& url, std::string* host);
// The same address with another host (the IP the mDNS gave)
std::string WithHost(const std::string& url, const std::string& host);
// Control characters to spaces, spaces collapsed, trimmed, cut at kMaxText bytes (UTF-8 safe)
std::string CleanText(const std::string& text);

// ---- what is saved: the address and the token
struct Stored {
    std::string url;
    std::string token;
    bool Ready() const { return !url.empty() && !token.empty(); }  // self.home is offered
};
// A save from the portal: {"action":"save",("url"),("token")} or {"action":"forget"}. False (and the
// reason) when nothing changes. Another address without a new token erases the saved one.
bool ApplySave(const Stored& now, const std::string& action, const std::string& url, bool has_url,
               const std::string& token, bool has_token, Stored* next, std::string* message);

// ---- the requests
bool BuildProcess(const Stored& s, const std::string& text, Request* out, std::string* error);
bool BuildConfig(const Stored& s, Request* out, std::string* error);

// ---- the answers
enum class Kind { kDone, kAnswer, kError };
struct Answer {
    Kind kind = Kind::kError;
    std::string speech;               // Home Assistant's sentence, cut
    std::string code;                 // the error's code: "no_intent_match", "no_valid_targets"...
    std::vector<std::string> names;   // what it did ("Luz del salón")
};
// POST /api/conversation/process (status 200). False and a reason when it is not an Assist answer.
bool ParseProcess(const std::string& body, Answer* out, std::string* error);
// GET /api/config (status 200): the home's name and the version; an answer cut or not understood
// still means the token works (false, the caller says only «Conectado»)
bool ParseConfig(const std::string& body, std::string* name, std::string* version);

// For the model, after an order
std::string ToolText(const Answer& a);
// For the screen: «Hecho: Luz del salón», Home Assistant's answer, or the error
std::string ScreenLine(const Answer& a);
// An Assist error as a Spanish sentence
std::string AnswerError(const Answer& a);

// Why it failed, short, for the screen, the model and the portal. `host`: «192.168.1.20:8123»;
// `code`: the HTTP status (kHttp) or the native code (kTls). `test`: «Probar» (GET /api/config) and
// not an order: a 404 there means «not a Home Assistant».
std::string FailText(Failure f, int code, const std::string& host, bool test);
// What to do about it, for the portal only («¿Está encendido y en esa dirección?»), "" for nothing
std::string PortalHint(Failure f, int code);
// «Probar» went well: «Conectado a «Casa» (Home Assistant 2026.11)», «Conectado a Home Assistant»
std::string TestOkText(const std::string& name, const std::string& version);

// What the portal gets (GET /api/home), never the token: {"url","token":"••••ab12","ready",("test")}
struct View {
    Stored stored;
    std::string test_state;    // "", "running", "ok", "error"
    std::string test_message;
    std::string apply_state;   // "", "waiting", "connecting", "done", "failed"
};
std::string PortalJson(const View& v);

}  // namespace latiddo_home_rules

#endif  // LATIDDO_HOME_RULES_H
