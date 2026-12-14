// Latiddo (0.6.30): the pure rules of the Wi-Fi setup page (no ESP-IDF here: tested on the PC,
// tests/wifi_setup_test.cc). Why a test connection failed, said for a person; the SSIDs in JSON;
// the security of a network as the page shows it.
#ifndef WIFI_SETUP_RULES_H_
#define WIFI_SETUP_RULES_H_

#include <string>
#include <string_view>

namespace wifi_setup {

// The reasons of WIFI_EVENT_STA_DISCONNECTED that the page tells apart (esp_wifi_types_generic.h;
// checked against the real enum with static_asserts in wifi_configuration_ap.cc)
inline constexpr int kReasonMicFailure = 14;
inline constexpr int kReason4WayHandshakeTimeout = 15;
inline constexpr int kReasonTimeout = 39;
inline constexpr int kReasonBeaconTimeout = 200;
inline constexpr int kReasonNoApFound = 201;
inline constexpr int kReasonAuthFail = 202;
inline constexpr int kReasonHandshakeTimeout = 204;
inline constexpr int kReasonNoApFoundCompatibleSecurity = 210;
inline constexpr int kReasonNoApFoundAuthmodeThreshold = 211;
inline constexpr int kReasonNoApFoundRssiThreshold = 212;

enum class Failure { kNone, kWrongPassword, kNotFound, kTimeout, kOther };

// One attempt: its disconnect reason (0: none came) and whether it ran out of time
Failure FailureOf(int reason, bool timed_out);
// Two attempts: the one that says more (wrong password > not found > other > timeout)
Failure Worse(Failure a, Failure b);
// For /status: "wrong_password", "not_found", "timeout", "other" ("" for kNone)
const char* FailureName(Failure f);
// What the page shows; reason only for kOther
std::string FailureMessage(Failure f, std::string_view ssid, int reason);

// The inside of a JSON string: " \ and the control characters escaped; bytes that are not
// UTF-8 become U+FFFD (an SSID is any 32 bytes; JSON must be UTF-8)
std::string JsonEscape(std::string_view s);

// wifi_auth_mode_t as the page shows it: "open" (also OWE: no password), "wep", "enterprise"
// (a user and a password: not possible here), "psk" (a password)
const char* SecurityOf(int authmode);

// After «¡Conectado!» the page calls /exit; if it never does (the phone's mini-window closed),
// the setup ends by itself after this long
inline constexpr int kAutoExitAfterOkS = 60;

}  // namespace wifi_setup

#endif  // WIFI_SETUP_RULES_H_
