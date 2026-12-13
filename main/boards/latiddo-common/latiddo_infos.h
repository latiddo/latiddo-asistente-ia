#ifndef LATIDDO_INFOS_H
#define LATIDDO_INFOS_H

#include <cstdint>
#include <string>

#include "latiddo_info_data.h"
#include "latiddo_infos_rules.h"  // Page and the round (0.6.17)

// Info screens of the Latiddo boards: the double press goes to the screen after the one on view
// (Inicio -> Próximo recordatorio -> Hábitos -> Hoy -> Claude -> Lista de la compra -> the face or
// the standby screen; Hábitos and Hoy (today's habits) are skipped without habits, Claude without
// data, the list with nothing to buy), and so does a single press on a page. 0.6.17: the standby
// screen of «En reposo, mostrar» counts as the screen on view and its page is skipped
// (latiddo_infos_rules.h); a double press no longer goes back to the face: the end of the round or
// kTimeoutMs does. While a screen is on, a single press never starts a conversation ("Latido"
// does, and the face comes back). This module keeps which page is on and the data behind them;
// LatiddoDisplay draws them (latiddo_info_ui) on its idle tick and closes them when the screen is
// not free.
//
// - Step(): only in standby (idle, no alert ringing) and outside the Focus (the board's
//   double press leaves the Focus first, latiddo_buttons). Claude is skipped while no data has
//   arrived. A page counts as activity (latiddo_activity): on battery the dimmed screen wakes up.
// - Back to the face by itself kTimeoutMs after the last press, and at once when the screen is
//   needed (conversation, alert, reminder, Focus, a notification): LatiddoDisplay calls Close().
// - Claude: the last data sent by the Pulse bridge (POST /api/claude, same JSON as the Pulse's
//   /api/update; latiddo_info_data::ParseClaude), in RAM only.
// - Weather: Open-Meteo (no key) for the city chosen in the portal (name, latitude, longitude
//   in NVS, namespace "latiddo_info"). Every kWeatherEverySeconds, only in standby with Wi-Fi
//   (never during a conversation; else again kWeatherRetrySeconds later), in a short-lived task
//   started only with enough internal RAM (kMinInternalHeap; the TLS buffers themselves go to
//   PSRAM, CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC). A failure keeps the last data.
namespace latiddo_infos {

constexpr int kTimeoutMs = 15000;
constexpr int kWeatherEverySeconds = 30 * 60;
constexpr int kWeatherRetrySeconds = 60;
constexpr int kFirstWeatherSeconds = 20;    // after start-up (or a new city), once in standby
constexpr size_t kMinInternalHeap = 40 * 1024;
constexpr size_t kMaxCityName = 60;

// Once, from the board's InitializeTools(): the city from NVS and the weather timer
void Init();

// Any task; the work runs in the application task
void Step();     // the double press: the screen after the one on view
// A single press on a page (0.6.22): on the shopping list with more pages, its next page, from the
// last one back to the first (the 15 s start again); else (one page, any other screen) Step()
void Click();
Page Current();  // any task; kNone after kTimeoutMs
bool IsOpen();   // Current() != kNone
void Close();    // any task (LatiddoDisplay, when the screen is needed)
// The Claude screen for `ms` (the jump when the usage changes, latiddo_claude), if there is data;
// any task, only call it when the screen is free
void ShowClaude(int ms);
// The shopping list for `ms` (latiddo_shopping, after a voice change or question); any task. Also
// during the conversation: LatiddoDisplay shows this page whenever no full screen is on.
// ms 0 (kFixed, «muéstrame la lista»): it stays until a press, a new conversation («Latido»), an
// alert, the Focus or a full screen; a voice change while it is fixed keeps it fixed.
constexpr int kFixed = 0;
void ShowShopping(int ms);
// LatiddoDisplay's info tick: a shopping page opened in standby (or left after its conversation)
// closes when a new conversation starts. idle: the device is in standby.
void ShoppingTick(bool idle);
// «Portal» (0.6.18, self.portal.address: «¿cuál es tu IP?»): a QR with http://<ip>/, the IP and the
// name, for kPortalMs; also during the conversation, like the shopping list (and closed the same
// way: a new conversation, an alert, the Focus or a full screen), and a press closes it. Any task.
constexpr int kPortalMs = 30 * 1000;
void ShowPortal(const std::string& ip, const std::string& name, int ms);
struct PortalView {
    std::string ip;    // "192.168.1.115"
    std::string name;  // "latiddo-a1b2.local"
};
PortalView Portal();

// The next reminder, as it was when its page opened (application task snapshot)
struct NextReminder {
    bool any = false;
    int64_t at = 0;    // UTC seconds
    std::string text;
    int more = 0;      // how many more after it
};
NextReminder Reminder();

int64_t MonoSeconds();  // seconds since start-up (ages of the data)

// Claude data (any task)
bool SetClaude(const std::string& json, std::string* error);
bool GetClaude(latiddo_info_data::Claude* out);
// The bridge version published on the release site (latest.json, asked a minute after start-up
// and then every 12 h, like the Pulse does), "" not known yet. Any task.
constexpr const char* kBridgeLatestUrl = "https://releases.latiddo.com/pulse/latest.json";
std::string BridgeLatest();

// City and weather (any task)
struct City {
    std::string name;
    double lat = 0;
    double lon = 0;
};
bool GetCity(City* out);
bool SetCity(const City& city, std::string* error);  // saved in NVS; weather asked for soon
void ClearCity();
// The last weather of the current city and its age in seconds
bool GetWeather(latiddo_info_data::Weather* out, int64_t* age_s);
// The chat's answer to "¿qué tiempo hace?"
std::string WeatherSentence();

}  // namespace latiddo_infos

#endif  // LATIDDO_INFOS_H
