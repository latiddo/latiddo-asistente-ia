#ifndef LATIDDO_INFO_DATA_H
#define LATIDDO_INFO_DATA_H

#include <cstdint>
#include <ctime>
#include <string>

// Data of the info screens (Inicio, Recordatorio, Claude) and their texts: the Claude usage sent
// by the Pulse bridge, the Open-Meteo weather, dates. Plain C++ (no ESP-IDF), unit-tested on
// the PC (tests/info_test.cc). Local times use the TZ of the process (latiddo_clock on the
// robot, UTC0 in the tests).
namespace latiddo_info_data {

// ---------------------------------------------------------------- Claude usage
// The same JSON the Pulse bridge (claude-bridge/latiddo_*.py) sends to the Pulse's
// /api/update, received here at POST /api/claude (docs: latiddo-common/API_CLAUDE.md):
//   sesion, semanal         0-100, required
//   session_reset_s         seconds to the session reset (else reset_h + reset_m)
//   weekly_reset_s          seconds to the weekly reset (else reset_label, "Mon 02:00")
//   fable                   0-100, optional
//   bridge_version          "1.2.0", optional: the portal compares it with the published one
// Anything else (extra_*...) is ignored.
struct Claude {
    int session = -1;
    int week = -1;
    int fable = -1;               // -1: not sent
    int64_t session_reset_s = -1; // at reception; -1 unknown
    int64_t week_reset_s = -1;    // at reception; -1 unknown
    std::string week_reset;       // "lun 02:00", "" unknown (worked out at reception)
    std::string bridge_version;   // "" not sent (bridges before 1.1.0)
    int64_t received = 0;         // monotonic seconds of the reception
};

constexpr int64_t kLiveSeconds = 10 * 60;  // "● en vivo" up to this age, then "hace X min"

// now: UTC seconds (0 or before 2025: clock not set); mono: monotonic seconds. On error false
// and a short Spanish reason in *error.
bool ParseClaude(const std::string& json, time_t now, int64_t mono, Claude* out, std::string* error);

std::string SessionReset(const Claude& c, int64_t mono);  // "1 h 05", "45 min", "" unknown (the voice answer)
int64_t SessionLeft(const Claude& c, int64_t mono);       // seconds to the session reset, -1 unknown
int64_t WeekLeft(const Claude& c, int64_t mono);          // seconds to the weekly reset, -1 unknown
// A countdown, the same on the robot's Claude screen and in the portal (Hoy, Ajustes → Claude): "3d 16h", under a day "16h 20m", under an hour
// "1h 05m" (minutes with two digits), "45m" (at least "1m"), 0 "ahora", "" when negative
// (unknown). Rounded down.
std::string Countdown(int64_t seconds);
// The weekly reset on the robot's Claude screen (0.6.14): Countdown(WeekLeft); with a bridge that
// sends only "reset_label", its "lun 02:00"
std::string WeekReset(const Claude& c, int64_t mono);

// The bridge: "1.10.0" > "1.9.2" (numbers compared one by one; a missing one is 0). <0, 0, >0.
int CompareVersions(const std::string& a, const std::string& b);
// "bridge_version" of the release site's latest.json (https://releases.latiddo.com/pulse/latest.json)
bool ParseBridgeLatest(const std::string& json, std::string* version);
// "1.2.0": digits and dots only, at most 15 characters
bool ValidVersion(const std::string& v);
bool Live(const Claude& c, int64_t mono);
std::string Ago(const Claude& c, int64_t mono);           // "hace 12 min", "hace 3 h", "hace 2 d"

// The answer to "¿cuánto Claude me queda?" (voice tool self.claude.usage and the portal chat),
// from the last data (nullptr: none yet): the session and the week with their resets, Fable, and
// how old the data is
std::string ClaudeSentence(const Claude* c, int64_t mono);

std::string WeekdayTime(time_t t);                        // "lun 02:00" (to the nearest minute)
std::string SpanishLabel(const std::string& english);     // "Mon 02:00" -> "lun 02:00", or ""

// ---------------------------------------------------------------- weather (Open-Meteo)
struct Weather {
    double temp = 0;
    int code = 0;          // WMO weather code
    bool day = true;
    bool has_feels = false;
    double feels = 0;
    bool has_humidity = false;
    int humidity = 0;
    bool has_max = false;
    double max = 0;
    std::string timezone;  // IANA, of the coordinates ("Europe/Madrid"); "" not sent
    bool has_offset = false;
    int utc_offset = 0;    // seconds east of UTC in force now
};

std::string OpenMeteoUrl(double lat, double lon);
bool ParseOpenMeteo(const std::string& json, Weather* out);

enum class Icon { kSun, kMoon, kPartlyDay, kPartlyNight, kCloud, kFog, kRain, kSnow, kThunder };
Icon IconFor(int code, bool day);
const char* Word(int code);                    // "nublado", "lluvia"...
// The short state of the Inicio label: "Despejado", "Nubes", "Lluvia", "Nieve", "Tormenta",
// "Niebla"
const char* ShortWord(int code);
std::string Degrees(double t);                 // "14°", "-3°"
std::string Detail(const Weather& w);          // "nublado · máx 16° · humedad 80 %"
// The chat's answer: "Madrid: 14°, nublado (sensación 12°). Máx 16°, humedad 80 %."; age_s
// over an hour adds "(dato de hace 2 h)"
std::string Sentence(const std::string& city, const Weather& w, int64_t age_s);

// ---------------------------------------------------------------- dates (local time)
std::string Clock(time_t t);                   // "18:30"
std::string LongDate(time_t t);                // "viernes 20/11/2026"
std::string NumericDate(time_t t);             // "20/11/2026"
std::string ShortDay(time_t t);                // "vie"
std::string DayWord(time_t at, time_t now);    // "hoy", "mañana", "vie 27/11"

}  // namespace latiddo_info_data

#endif  // LATIDDO_INFO_DATA_H
