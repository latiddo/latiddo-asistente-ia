#include "latiddo_info_data.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "latiddo_json.h"

namespace latiddo_info_data {

namespace {

constexpr const char* kDays[] = {"dom", "lun", "mar", "mié", "jue", "vie", "sáb"};
constexpr const char* kLongDays[] = {"domingo", "lunes", "martes", "miércoles",
                                     "jueves",  "viernes", "sábado"};
constexpr const char* kEnglishDays[] = {"sun", "mon", "tue", "wed", "thu", "fri", "sat"};
constexpr int64_t kMaxResetSeconds = 8 * 24 * 3600;  // a week and a bit

bool ClockSet(time_t now) {
    return now >= 1735689600;  // 2025-01-01
}

struct tm Local(time_t t) {
    struct tm out = {};
    localtime_r(&t, &out);
    return out;
}

// 0-100 from a number (rounded); false when missing, not a number or out of range
bool Percent(const latiddo_json::Value& root, const char* key, int* out) {
    double v = 0;
    if (!root.Number(key, &v) || v < 0 || v > 100) {
        return false;
    }
    *out = static_cast<int>(std::lround(v));
    return true;
}

bool Seconds(const latiddo_json::Value& root, const char* key, int64_t* out) {
    double v = 0;
    if (!root.Number(key, &v) || v < 0 || v > kMaxResetSeconds) {
        return false;
    }
    *out = static_cast<int64_t>(v);
    return true;
}

// Days between two local dates (b - a)
int DayDiff(time_t a, time_t b) {
    struct tm ta = Local(a), tb = Local(b);
    ta.tm_hour = tb.tm_hour = 12;  // midday: no trouble with summer time
    ta.tm_min = tb.tm_min = ta.tm_sec = tb.tm_sec = 0;
    ta.tm_isdst = tb.tm_isdst = -1;
    const double d = difftime(mktime(&tb), mktime(&ta));
    return static_cast<int>(std::lround(d / 86400.0));
}

}  // namespace

// ---------------------------------------------------------------- Claude usage

bool ParseClaude(const std::string& json, time_t now, int64_t mono, Claude* out, std::string* error) {
    latiddo_json::Value root;
    if (!latiddo_json::Parse(json, &root) || !root.IsObject()) {
        *error = "JSON no válido";
        return false;
    }
    Claude c;
    if (!Percent(root, "sesion", &c.session) || !Percent(root, "semanal", &c.week)) {
        *error = "Faltan «sesion» y «semanal» (números de 0 a 100)";
        return false;
    }
    if (root.Get("fable") != nullptr && !Percent(root, "fable", &c.fable)) {
        *error = "«fable» tiene que ser un número de 0 a 100";
        return false;
    }
    if (!Seconds(root, "session_reset_s", &c.session_reset_s)) {
        double h = 0, m = 0;
        if (root.Number("reset_h", &h) && root.Number("reset_m", &m) && h >= 0 && m >= 0 && h < 200) {
            c.session_reset_s = static_cast<int64_t>(h) * 3600 + static_cast<int64_t>(m) * 60;
        }
    }
    int64_t week_s = -1;
    std::string label;
    if (Seconds(root, "weekly_reset_s", &week_s)) {
        c.week_reset_s = week_s;
    }
    if (week_s >= 0 && ClockSet(now)) {
        c.week_reset = WeekdayTime(now + static_cast<time_t>(week_s));
    } else if (root.String("reset_label", &label)) {
        c.week_reset = SpanishLabel(label);
    }
    std::string bridge;
    if (root.String("bridge_version", &bridge) && ValidVersion(bridge)) {
        c.bridge_version = bridge;
    }
    c.received = mono;
    *out = c;
    return true;
}

std::string SessionReset(const Claude& c, int64_t mono) {
    if (c.session_reset_s < 0) {
        return "";
    }
    int64_t left = c.session_reset_s - (mono - c.received);
    if (left < 0) {
        left = 0;
    }
    const int64_t minutes = (left + 59) / 60;  // 30 s left: "1 min"
    char buf[24];
    if (minutes >= 60) {
        snprintf(buf, sizeof(buf), "%d h %02d", static_cast<int>(minutes / 60), static_cast<int>(minutes % 60));
    } else {
        snprintf(buf, sizeof(buf), "%d min", static_cast<int>(minutes));
    }
    return buf;
}

int64_t SessionLeft(const Claude& c, int64_t mono) {
    if (c.session_reset_s < 0) {
        return -1;
    }
    const int64_t left = c.session_reset_s - (mono - c.received);
    return left < 0 ? 0 : left;
}

int64_t WeekLeft(const Claude& c, int64_t mono) {
    if (c.week_reset_s < 0) {
        return -1;
    }
    const int64_t left = c.week_reset_s - (mono - c.received);
    return left < 0 ? 0 : left;
}

std::string Countdown(int64_t seconds) {
    if (seconds < 0) {
        return "";
    }
    if (seconds == 0) {
        return "ahora";
    }
    char buf[24];
    if (seconds >= 86400) {
        snprintf(buf, sizeof(buf), "%dd %dh", static_cast<int>(seconds / 86400), static_cast<int>(seconds % 86400 / 3600));
    } else if (seconds >= 3600) {
        snprintf(buf, sizeof(buf), "%dh %02dm", static_cast<int>(seconds / 3600), static_cast<int>(seconds % 3600 / 60));
    } else {
        const int minutes = static_cast<int>(seconds / 60);
        snprintf(buf, sizeof(buf), "%dm", minutes < 1 ? 1 : minutes);
    }
    return buf;
}

std::string WeekReset(const Claude& c, int64_t mono) {
    const int64_t left = WeekLeft(c, mono);
    return left < 0 ? c.week_reset : Countdown(left);
}

bool ValidVersion(const std::string& v) {
    if (v.empty() || v.size() > 15 || v.front() == '.' || v.back() == '.') {
        return false;
    }
    for (char ch : v) {
        if (!(ch == '.' || (ch >= '0' && ch <= '9'))) {
            return false;
        }
    }
    return true;
}

int CompareVersions(const std::string& a, const std::string& b) {
    size_t i = 0, j = 0;
    while (i < a.size() || j < b.size()) {
        long x = 0, y = 0;
        while (i < a.size() && a[i] != '.') {
            x = x * 10 + (a[i] >= '0' && a[i] <= '9' ? a[i] - '0' : 0);
            i++;
        }
        while (j < b.size() && b[j] != '.') {
            y = y * 10 + (b[j] >= '0' && b[j] <= '9' ? b[j] - '0' : 0);
            j++;
        }
        if (x != y) {
            return x < y ? -1 : 1;
        }
        if (i < a.size()) i++;
        if (j < b.size()) j++;
    }
    return 0;
}

bool ParseBridgeLatest(const std::string& json, std::string* version) {
    latiddo_json::Value root;
    std::string v;
    if (!latiddo_json::Parse(json, &root) || !root.IsObject() || !root.String("bridge_version", &v) ||
        !ValidVersion(v)) {
        return false;
    }
    *version = v;
    return true;
}

bool Live(const Claude& c, int64_t mono) {
    return mono - c.received <= kLiveSeconds;
}

std::string Ago(const Claude& c, int64_t mono) {
    int64_t age = mono - c.received;
    if (age < 0) {
        age = 0;
    }
    char buf[24];
    if (age < 3600) {
        snprintf(buf, sizeof(buf), "hace %d min", static_cast<int>(age / 60));
    } else if (age < 48 * 3600) {
        snprintf(buf, sizeof(buf), "hace %d h", static_cast<int>(age / 3600));
    } else {
        snprintf(buf, sizeof(buf), "hace %d d", static_cast<int>(age / 86400));
    }
    return buf;
}

std::string ClaudeSentence(const Claude* c, int64_t mono) {
    if (c == nullptr) {
        return "Todavía no tengo datos de Claude: hace falta el puente en tu ordenador (portal de Latiddo, "
               "Ajustes → Claude).";
    }
    std::string s = "Claude: sesión al " + std::to_string(c->session) + " %";
    const std::string session_reset = SessionReset(*c, mono);
    if (!session_reset.empty()) {
        s += " (se reinicia en " + session_reset + ")";
    }
    s += " y semanal al " + std::to_string(c->week) + " %";
    if (!c->week_reset.empty()) {
        s += " (se reinicia el " + c->week_reset + ")";
    }
    s += ".";
    if (c->fable >= 0) {
        s += " Fable al " + std::to_string(c->fable) + " %.";
    }
    const int64_t age = mono - c->received;
    if (age < 60) {
        s += " Dato de ahora mismo.";
    } else if (Live(*c, mono)) {
        s += " Dato de " + Ago(*c, mono) + ".";
    } else {
        s += " Ojo: el último dato es de " + Ago(*c, mono) + ", puede que ya no sea así.";
    }
    return s;
}

std::string WeekdayTime(time_t t) {
    t = (t + 30) / 60 * 60;  // the bridge sends whole seconds left: 01:59:59 is 02:00
    const struct tm l = Local(t);
    char buf[24];
    snprintf(buf, sizeof(buf), "%s %02d:%02d", kDays[l.tm_wday], l.tm_hour, l.tm_min);
    return buf;
}

std::string SpanishLabel(const std::string& english) {
    if (english.size() < 9) {
        return "";
    }
    std::string day;
    for (size_t i = 0; i < 3; i++) {
        day.push_back(static_cast<char>(tolower(static_cast<unsigned char>(english[i]))));
    }
    int h = 0, m = 0;
    char rest = 0;
    if (sscanf(english.c_str() + 3, " %d:%d%c", &h, &m, &rest) != 2 || h < 0 || h > 23 || m < 0 || m > 59) {
        return "";
    }
    for (int i = 0; i < 7; i++) {
        if (day == kEnglishDays[i]) {
            char buf[24];
            snprintf(buf, sizeof(buf), "%s %02d:%02d", kDays[i], h, m);
            return buf;
        }
    }
    return "";
}

// ---------------------------------------------------------------- weather

std::string OpenMeteoUrl(double lat, double lon) {
    char buf[320];
    snprintf(buf, sizeof(buf),
             "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
             "&current=temperature_2m,apparent_temperature,relative_humidity_2m,weather_code,is_day"
             "&daily=temperature_2m_max&timezone=auto&forecast_days=1",
             lat, lon);
    return buf;
}

bool ParseOpenMeteo(const std::string& json, Weather* out) {
    latiddo_json::Value root;
    if (!latiddo_json::Parse(json, &root)) {
        return false;
    }
    const latiddo_json::Value* cur = root.Get("current");
    if (cur == nullptr) {
        return false;
    }
    Weather w;
    double code = 0, v = 0;
    if (!cur->Number("temperature_2m", &w.temp) || !cur->Number("weather_code", &code)) {
        return false;
    }
    w.code = static_cast<int>(code);
    if (cur->Number("is_day", &v)) {
        w.day = v != 0;
    }
    w.has_feels = cur->Number("apparent_temperature", &w.feels);
    if (cur->Number("relative_humidity_2m", &v)) {
        w.has_humidity = true;
        w.humidity = static_cast<int>(std::lround(v));
    }
    // timezone=auto: the zone of the coordinates (latiddo_clock «Automática»)
    root.String("timezone", &w.timezone);
    if (root.Number("utc_offset_seconds", &v)) {
        w.has_offset = true;
        w.utc_offset = static_cast<int>(v);
    }
    const latiddo_json::Value* daily = root.Get("daily");
    const latiddo_json::Value* max = daily != nullptr ? daily->Get("temperature_2m_max") : nullptr;
    if (max != nullptr && max->IsArray() && !max->array.empty() && max->array[0].IsNumber()) {
        w.has_max = true;
        w.max = max->array[0].number;
    }
    *out = w;
    return true;
}

Icon IconFor(int code, bool day) {
    if (code == 0) return day ? Icon::kSun : Icon::kMoon;
    if (code == 1 || code == 2) return day ? Icon::kPartlyDay : Icon::kPartlyNight;
    if (code == 45 || code == 48) return Icon::kFog;
    if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) return Icon::kRain;
    if ((code >= 71 && code <= 77) || code == 85 || code == 86) return Icon::kSnow;
    if (code >= 95 && code <= 99) return Icon::kThunder;
    return Icon::kCloud;
}

const char* Word(int code) {
    switch (code) {
        case 0: return "despejado";
        case 1: return "poco nuboso";
        case 2: return "nubes y claros";
        case 3: return "nublado";
        case 45: case 48: return "niebla";
        case 51: case 53: case 55: return "llovizna";
        case 56: case 57: return "llovizna helada";
        case 61: case 63: return "lluvia";
        case 65: return "lluvia fuerte";
        case 66: case 67: return "lluvia helada";
        case 71: case 73: case 77: return "nieve";
        case 75: return "nevada fuerte";
        case 80: case 81: return "chubascos";
        case 82: return "chubascos fuertes";
        case 85: case 86: return "chubascos de nieve";
        case 95: return "tormenta";
        case 96: case 99: return "tormenta con granizo";
        default: return "variable";
    }
}

const char* ShortWord(int code) {
    switch (IconFor(code, true)) {
        case Icon::kSun: case Icon::kMoon: return "Despejado";
        case Icon::kFog: return "Niebla";
        case Icon::kRain: return "Lluvia";
        case Icon::kSnow: return "Nieve";
        case Icon::kThunder: return "Tormenta";
        default: return "Nubes";
    }
}

std::string Degrees(double t) {
    const long v = std::lround(t);  // an integer: -0.4 gives "0°", never "-0°"
    return std::to_string(v) + "°";
}

std::string Detail(const Weather& w) {
    std::string s = Word(w.code);
    if (w.has_max) {
        s += " · máx " + Degrees(w.max);
    }
    if (w.has_humidity) {
        s += " · humedad " + std::to_string(w.humidity) + " %";
    }
    return s;
}

std::string Sentence(const std::string& city, const Weather& w, int64_t age_s) {
    std::string s = city + ": " + Degrees(w.temp) + ", " + Word(w.code);
    if (w.has_feels) {
        s += " (sensación " + Degrees(w.feels) + ")";
    }
    s += ".";
    if (w.has_max || w.has_humidity) {
        std::string more;
        if (w.has_max) more = "Máx " + Degrees(w.max);
        if (w.has_humidity) {
            more += std::string(more.empty() ? "Humedad " : ", humedad ") + std::to_string(w.humidity) + " %";
        }
        s += " " + more + ".";
    }
    if (age_s >= 3600) {
        s += " (dato de hace " + std::to_string(age_s / 3600) + " h)";
    }
    return s;
}

// ---------------------------------------------------------------- dates

std::string Clock(time_t t) {
    const struct tm l = Local(t);
    char buf[8];
    snprintf(buf, sizeof(buf), "%02d:%02d", l.tm_hour, l.tm_min);
    return buf;
}

std::string LongDate(time_t t) {
    const struct tm l = Local(t);
    char buf[40];
    snprintf(buf, sizeof(buf), "%s %02d/%02d/%04d", kLongDays[l.tm_wday], l.tm_mday, l.tm_mon + 1,
             l.tm_year + 1900);
    return buf;
}

std::string NumericDate(time_t t) {
    const struct tm l = Local(t);
    char buf[40];  // room for any int, so the compiler sees no truncation
    snprintf(buf, sizeof(buf), "%02d/%02d/%04d", l.tm_mday, l.tm_mon + 1, l.tm_year + 1900);
    return buf;
}

std::string ShortDay(time_t t) {
    return kDays[Local(t).tm_wday];
}

std::string DayWord(time_t at, time_t now) {
    const int d = DayDiff(now, at);
    if (d == 0) return "hoy";
    if (d == 1) return "mañana";
    const struct tm l = Local(at);
    char buf[24];
    snprintf(buf, sizeof(buf), "%s %d/%d", kDays[l.tm_wday], l.tm_mday, l.tm_mon + 1);
    return buf;
}

}  // namespace latiddo_info_data
