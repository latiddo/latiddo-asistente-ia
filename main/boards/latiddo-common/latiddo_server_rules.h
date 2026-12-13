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
