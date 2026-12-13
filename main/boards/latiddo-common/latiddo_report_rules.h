#ifndef LATIDDO_REPORT_RULES_H
#define LATIDDO_REPORT_RULES_H

#include <cstddef>
#include <cstdint>
#include <string>

// «Contar un fallo» (0.6.13): the rules, without ESP-IDF (tests/report_test.cc). The robot's part
// is latiddo_report.h (it sends it, from Latiddo itself, by HTTPS to latiddo.com/api/fallo); the form
// is in the portal (Ajustes → Ayuda).
//
// What goes, as JSON: {"device","board","version","commit","text","tech"}. device is a summary of the
// MAC (16 hex of a SHA-256), never the MAC. tech (only with «Enviar también los datos técnicos»):
// the reason of the last start-up, the time on, the free memory, the Wi-Fi signal (dBm only) and the
// last events of the diary (codes and numbers, never a text of the user). Never the SSID, the IP,
// the MAC, a password, nor the names of habits, reminders or the chat.
namespace latiddo_report_rules {

constexpr size_t kMaxTextChars = 1000;   // «¿Qué ha pasado?»
constexpr int kMaxPerDay = 5;            // sends a day per device (the web limits them too)
constexpr int kEvents = 60;              // the last events of the diary
constexpr const char* kUrl = "https://latiddo.com/api/fallo";
constexpr int kRetryDelayMs = 5000;      // a send that failed on the network: once more, 5 s later

// SHA-256 of bytes, as 64 lower-case hex
std::string Sha256Hex(const std::string& bytes);
// The device's summary: 16 hex of SHA-256("latiddo-device:" + the MAC as aa:bb:cc:dd:ee:ff)
std::string DeviceId(const uint8_t mac[6]);
// The user's text: valid UTF-8 only, CR LF as LF, no control characters but LF and TAB, trimmed,
// at most max_chars characters
std::string CleanText(const std::string& utf8, size_t max_chars = kMaxTextChars);
// A JSON string, quotes included
std::string JsonString(const std::string& s);
// "latiddo-proto" -> "diy", "latiddo-waveshare-154" -> "waveshare", else ""
std::string BoardKey(const std::string& board_name);
// esp_reset_reason() as a word ("power_on", "software", "panic", "brownout", ...)
const char* ResetName(int reason);

struct Tech {
    std::string reset;               // ResetName
    int64_t uptime_s = 0;
    uint32_t heap_internal = 0;      // bytes free now
    uint32_t heap_internal_min = 0;  // the lowest since start-up
    uint32_t psram_free = 0;
    int rssi = 0;                    // dBm; 0 not connected
    std::string events_json = "[]";  // latiddo_trace::EventsJson(kEvents): [[ms,utc,"name",value],...]
};

// The JSON sent. text_json: the text as a JSON value ("null" for the preview); tech null: none
std::string Payload(const std::string& device, const std::string& board, const std::string& version,
                    const std::string& commit, const std::string& text_json, const Tech* tech);

// The day's count, kept in NVS: at most kMaxPerDay a day
struct DayCount {
    int day = -1;
    int sent = 0;
};
int SentToday(const DayCount& c, int today);
bool CanSend(const DayCount& c, int today);
DayCount AfterSend(const DayCount& c, int today);
// After try `attempt` (0 the first) with HTTP status `code` (-1: no answer, the network failed): try
// once more? Only after a network failure, only once (0.6.13). Neither try counts in the day's 5:
// only a send that went (AfterSend)
bool RetryAfter(int attempt, int code);

}  // namespace latiddo_report_rules

#endif  // LATIDDO_REPORT_RULES_H
