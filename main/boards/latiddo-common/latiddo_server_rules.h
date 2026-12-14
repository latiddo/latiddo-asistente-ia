#ifndef LATIDDO_SERVER_RULES_H
#define LATIDDO_SERVER_RULES_H

// The AI's server (0.6.20): xiaozhi.me (the factory one, «Nube») or the user's own Xiaozhi server,
// chosen in the portal (Ajustes → Avanzado) by the address of its OTA, the one the Wi-Fi setup
// page calls «Custom OTA URL» (NVS wifi.ota_url). Plain C++ (no ESP-IDF): the PC tests use it
// (tests/server_test.cc).
//
// A change to another server needs a click on Latiddo within kConfirmSeconds (anyone on the Wi-Fi
// can open the portal: the click proves someone is at the robot). Back to xiaozhi.me needs no click.

#include <cstddef>
#include <cstdint>
#include <string>

namespace latiddo_server_rules {

constexpr int kConfirmSeconds = 30;
constexpr size_t kMaxUrl = 255;  // wifi_config::kMaxOtaUrlLength (esp-wifi-connect)

// The URL without spaces around it
std::string Trim(const std::string& s);

// "host" or "host:port" of an absolute URL (any scheme), lowercase, without user info, path,
// query or fragment; "" when it has none
std::string HostPort(const std::string& url);

// The URL without any "user:password@" (the portal never shows them, 0.6.20)
std::string StripUserInfo(const std::string& url);

// A host of the home network: 10.x, 172.16-31.x, 192.168.x, 127.x, 169.254.x, *.local, localhost
// (the port, if any, is ignored)
bool IsLocalHost(const std::string& host_port);

// Why `url` (trimmed) cannot be the OTA address, in Spanish; "" when it can. The firmware also
// asks wifi_config::IsValidOtaUrl (the component's own check) before saving. An empty URL is
// not checked here: it means back to xiaozhi.me.
std::string Reject(const std::string& url);

// The header of the portal: «Nube» / «Servidor propio»
const char* HeaderLabel(bool custom);
// The service in a sentence: «xiaozhi.me» / «tu servidor» («Busca xiaozhi.me», «Busca tu servidor»)
const char* ServiceName(bool custom);
// Under the activation code: «Regístralo en xiaozhi.me» / «Regístralo en tu servidor»
const char* ActivationLine(bool custom);

// ---------------------------------------------------------------- «No encuentro mi servidor» (0.6.30)
// Why the OTA check at start-up failed, from the error's text (esp-ml307 NetworkError::ToString(),
// e.g. "DNS resolution failed (dns_failed, native=202)", "HTTP request failed 404 (http_failed)"),
// for the screen (LatiddoUi::ShowNoServer) and the portal (/api/status server.why).
enum class ErrorKind { kOther, kDns, kConnect, kTimeout, kTls, kHttp, kProtocol, kInvalid };
// The kind and, for kHttp, the status (0 otherwise); `native` the errno / code ("native=N", 0 if none)
ErrorKind ParseError(const std::string& detail, int* http_status, int* native);

enum class Cause {
    kNone,         // the check worked (or not tried yet)
    kNoWifi,       // the Wi-Fi went away
    kNoInternet,   // no name resolves (xiaozhi.me's, or yours and releases.latiddo.com's)
    kBadAddress,   // your server's name does not exist (releases.latiddo.com resolves)
    kBadPath,      // HTTP 4xx: the server answers, the path is wrong
    kRefused,      // nobody on that port (ECONNREFUSED)
    kNoAnswer,     // timeout, unreachable, disconnected and the rest
    kServerError,  // HTTP 5xx
    kNotXiaozhi,   // an answer that is not a Xiaozhi OTA (not JSON)
    kTls,          // the https handshake failed
};
// Only its name is asked to the DNS (getaddrinfo): nothing is sent to it
constexpr const char* kProbeHost = "releases.latiddo.com";
// The DNS probe (releases.latiddo.com) only helps when your own server's name did not resolve
bool NeedsDnsProbe(ErrorKind kind, bool custom);
// probe: -1 not done, 0 releases.latiddo.com did not resolve either, 1 it did
Cause Classify(ErrorKind kind, int native, int http_status, bool wifi_up, bool custom, int probe);
constexpr int kEconnrefused = 111;  // a refused connection
constexpr int kEconnreset = 104;    // lwIP's for it in practice: the RST arrives while connecting
const char* CauseName(Cause c);     // "no_wifi", "no_internet", "bad_address", ... ("" for kNone)
// The cause in a few words, the same on the screen (the line under «No encuentro mi servidor», 16
// px, at most 224 px) and in the portal (its header, the «Conexión» chip and the notice)
std::string ScreenLine(Cause c, bool custom, int http_status);
// The portal's explanation under those words (what to check)
std::string PortalText(Cause c, bool custom, int http_status, const std::string& host);

// The screen comes after this many failures in a row (a single failure is often just the router)
constexpr int kNoServerAfter = 2;
bool ShowNoServer(int failures_in_a_row);
// «Reintento en 40 s...», «Reintentando...» when the time is up (the next check is under way)
std::string RetryLine(int seconds_left);
// «Reintentar ahora» (a click on Latiddo, the portal's button): the next check at once, but never
// sooner than kMinRetryGapS after the last failure (so at most one every 10 s, whoever asks)
constexpr int kMinRetryGapS = 10;
int64_t RetryNowAt(int64_t failed_at_s, int64_t now_s);


// The confirmation on Latiddo: Start (from the portal), then a click (Accept), a double click
// (Cancel) or nothing for kConfirmSeconds (Tick: expired). Each request has its number, so the
// portal knows how its own one ended. Times in seconds of any monotonic clock.
enum class Result { kNone, kPending, kConfirmed, kCancelled, kExpired };
const char* ResultName(Result r);  // "none", "pending", "confirmed", "cancelled", "expired"

class Confirmation {
public:
    // False while another one waits
    bool Start(const std::string& url, int64_t now_s);
    // True once when the one waiting expires now
    bool Tick(int64_t now_s);
    // The URL to save, once; false when nothing waits
    bool Accept(std::string* url);
    bool Cancel();
    bool pending() const { return result_ == Result::kPending; }
    int SecondsLeft(int64_t now_s) const;
    Result result() const { return result_; }
    uint32_t seq() const { return seq_; }
    const std::string& url() const { return url_; }

private:
    Result result_ = Result::kNone;
    uint32_t seq_ = 0;
    std::string url_;
    int64_t until_s_ = 0;
};

}  // namespace latiddo_server_rules

#endif  // LATIDDO_SERVER_RULES_H
