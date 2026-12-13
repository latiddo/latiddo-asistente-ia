#include "latiddo_text.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <vector>

namespace latiddo_text {

namespace {

// ---------------------------------------------------------------- words

struct Tok {
    std::string orig;   // as written, punctuation around it removed
    std::string norm;   // Normalize(orig)
    bool used = false;  // taken by a time, a day, a command word...
};
using Toks = std::vector<Tok>;

bool In(const std::string& w, std::initializer_list<const char*> list) {
    for (const char* x : list) {
        if (w == x) {
            return true;
        }
    }
    return false;
}

bool Starts(const std::string& w, const char* prefix) {
    return w.compare(0, strlen(prefix), prefix) == 0;
}

void TrimUtf8(std::string& w, const char* p) {
    const size_t n = strlen(p);
    while (w.size() >= n && w.compare(0, n, p) == 0) {
        w.erase(0, n);
    }
    while (w.size() >= n && w.compare(w.size() - n, n, p) == 0) {
        w.erase(w.size() - n);
    }
}

Toks Tokenize(const std::string& input) {
    Toks out;
    std::string cur;
    auto flush = [&]() {
        // punctuation around the word (not inside: 14:00, 14.30)
        static const std::string kTrim = ",;!?\"'()[]{}.:";
        size_t b = 0, e = cur.size();
        while (b < e && kTrim.find(cur[b]) != std::string::npos) b++;
        while (e > b && kTrim.find(cur[e - 1]) != std::string::npos) e--;
        std::string w = cur.substr(b, e - b);
        for (const char* p : {"\xC2\xBF", "\xC2\xA1", "\xC2\xAB", "\xC2\xBB", "\xE2\x80\x9C",
                              "\xE2\x80\x9D", "\xE2\x80\x9E"}) {  // ¿ ¡ « » “ ” „
            TrimUtf8(w, p);
        }
        if (!w.empty()) {
            out.push_back({w, Normalize(w), false});
        }
        cur.clear();
    };
    for (char c : input) {
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == ',' || c == ';') {
            flush();
        } else {
            cur += c;
        }
    }
    flush();
    return out;
}

bool Has(const Toks& t, std::initializer_list<const char*> list) {
    for (const auto& k : t) {
        if (In(k.norm, list)) {
            return true;
        }
    }
    return false;
}

bool HasPrefix(const Toks& t, const char* prefix) {
    for (const auto& k : t) {
        if (Starts(k.norm, prefix)) {
            return true;
        }
    }
    return false;
}

bool HasPair(const Toks& t, const char* a, const char* b) {
    for (size_t i = 0; i + 1 < t.size(); i++) {
        if (t[i].norm == a && t[i + 1].norm == b) {
            return true;
        }
    }
    return false;
}

void Use(Toks& t, std::initializer_list<const char*> list) {
    for (auto& k : t) {
        if (In(k.norm, list)) {
            k.used = true;
        }
    }
}

void UsePrefix(Toks& t, const char* prefix) {
    for (auto& k : t) {
        if (Starts(k.norm, prefix)) {
            k.used = true;
        }
    }
}

std::string Joined(const Toks& t) {
    std::string s;
    for (const auto& k : t) {
        if (!s.empty()) {
            s += ' ';
        }
        s += k.norm;
    }
    return s;
}

// "25", "40%", "una", "veinte"... (0..999); false for anything else
bool Num(const std::string& w, int* n) {
    std::string d = w;
    if (!d.empty() && d.back() == '%') {
        d.pop_back();
    }
    bool digits = !d.empty() && d.size() <= 3;
    for (char c : d) {
        if (!isdigit(static_cast<unsigned char>(c))) {
            digits = false;
        }
    }
    if (digits) {
        *n = atoi(d.c_str());
        return true;
    }
    static const struct {
        const char* w;
        int n;
    } kWords[] = {{"un", 1},          {"una", 1},        {"uno", 1},          {"dos", 2},
                  {"tres", 3},        {"cuatro", 4},     {"cinco", 5},        {"seis", 6},
                  {"siete", 7},       {"ocho", 8},       {"nueve", 9},        {"diez", 10},
                  {"once", 11},       {"doce", 12},      {"trece", 13},       {"catorce", 14},
                  {"quince", 15},     {"veinte", 20},    {"veinticinco", 25}, {"treinta", 30},
                  {"cuarenta", 40},   {"cincuenta", 50}, {"sesenta", 60},     {"noventa", 90},
                  {"cien", 100}};
    for (const auto& x : kWords) {
        if (w == x.w) {
            *n = x.n;
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------- durations

// Unit word -> seconds per unit, 0 when it is not a unit
int Unit(const std::string& w) {
    if (In(w, {"s", "seg", "segs", "segundo", "segundos"})) return 1;
    if (In(w, {"m", "min", "mins", "minuto", "minutos"})) return 60;
    if (In(w, {"h", "hr", "hrs", "hora", "horas"})) return 3600;
    return 0;
}

// A duration starting at token i: "10 min", "10min", "2h", "media hora", "una hora y media",
// "un cuarto de hora", "hora y media". Seconds and the number of tokens, or 0.
int DurationAt(const Toks& t, size_t i, size_t* len) {
    auto norm = [&](size_t k) -> const std::string& {
        static const std::string kEmpty;
        return k < t.size() ? t[k].norm : kEmpty;
    };
    if (norm(i) == "media" && norm(i + 1) == "hora") {
        *len = 2;
        return 1800;
    }
    if (In(norm(i), {"un", "1"}) && norm(i + 1) == "cuarto" && norm(i + 2) == "de" &&
        norm(i + 3) == "hora") {
        *len = 4;
        return 900;
    }
    if (norm(i) == "hora" && norm(i + 1) == "y" && norm(i + 2) == "media") {
        *len = 3;
        return 5400;
    }
    int n = 0;
    int unit = 0;
    size_t used = 0;
    if (Num(norm(i), &n) && (unit = Unit(norm(i + 1))) != 0) {
        used = 2;
    } else {
        // "10min", "2h", "30s", "1h30"
        const std::string& w = norm(i);
        size_t k = 0;
        while (k < w.size() && isdigit(static_cast<unsigned char>(w[k]))) k++;
        if (k == 0 || k > 3 || k == w.size()) {
            return 0;
        }
        n = atoi(w.substr(0, k).c_str());
        std::string rest = w.substr(k);
        int extra = 0;
        if (rest.size() > 1 && rest[0] == 'h' && isdigit(static_cast<unsigned char>(rest[1]))) {
            extra = atoi(rest.c_str() + 1) * 60;  // 1h30
            rest = "h";
        }
        unit = Unit(rest);
        if (unit == 0) {
            return 0;
        }
        *len = 1;
        return n * unit + extra;
    }
    int seconds = n * unit;
    // "una hora y media", "2 horas y media", "1 hora y 20 minutos"
    if (unit == 3600 && norm(i + used) == "y") {
        int m = 0;
        if (norm(i + used + 1) == "media") {
            seconds += 1800;
            used += 2;
        } else if (Num(norm(i + used + 1), &m) && Unit(norm(i + used + 2)) == 60) {
            seconds += m * 60;
            used += 3;
        }
    }
    *len = used;
    return seconds;
}

// The first duration in the sentence (not used yet); marks it used. 0 when none.
int FindDuration(Toks& t) {
    for (size_t i = 0; i < t.size(); i++) {
        if (t[i].used) {
            continue;
        }
        size_t len = 0;
        const int s = DurationAt(t, i, &len);
        if (s > 0) {
            for (size_t k = i; k < i + len; k++) {
                t[k].used = true;
            }
            return s;
        }
    }
    return 0;
}

// "en 20 minutos", "dentro de 2 horas", "en media hora": seconds from now, 0 when none
int FindRelative(Toks& t) {
    for (size_t i = 0; i < t.size(); i++) {
        size_t start = 0;
        if (t[i].norm == "en") {
            start = i + 1;
        } else if (t[i].norm == "dentro" && i + 1 < t.size() && t[i + 1].norm == "de") {
            start = i + 2;
        } else {
            continue;
        }
        size_t len = 0;
        const int s = DurationAt(t, start, &len);
        if (s > 0) {
            for (size_t k = i; k < start + len; k++) {
                t[k].used = true;
            }
            return s;
        }
    }
    return 0;
}

// In a reminder, also "a 3 min" and a duration right after the reminder word ("recordatorio
// 3 min", "recordatorio a 3 min"): seconds from now, 0 when none
int FindRelativeLoose(Toks& t) {
    size_t len = 0;
    for (size_t i = 0; i + 1 < t.size(); i++) {
        if (!t[i].used && t[i].norm == "a") {
            const int s = DurationAt(t, i + 1, &len);
            if (s > 0) {
                for (size_t k = i; k < i + 1 + len; k++) {
                    t[k].used = true;
                }
                return s;
            }
        }
    }
    for (size_t i = 0; i < t.size(); i++) {
        if (t[i].used) {
            continue;
        }
        const int s = DurationAt(t, i, &len);  // only the first word not used yet
        if (s > 0) {
            for (size_t k = i; k < i + len; k++) {
                t[k].used = true;
            }
            return s;
        }
        break;
    }
    return 0;
}

// ---------------------------------------------------------------- times and days

// "14:00", "14.30", "14h", "14h30", "1400", "930", "14", "una", "dos"... (hour, minute)
bool Clock(const std::string& w, bool bare_ok, int* h, int* m) {
    int a = 0, b = 0;
    char sep = 0;
    int used = 0;
    if (sscanf(w.c_str(), "%d%c%d%n", &a, &sep, &b, &used) == 3 &&
        used == static_cast<int>(w.size()) && (sep == ':' || sep == '.' || sep == 'h')) {
        if (a >= 0 && a <= 24 && b >= 0 && b < 60) {
            *h = a % 24;
            *m = b;
            return true;
        }
        return false;
    }
    if (w.size() >= 2 && w.back() == 'h') {  // 14h
        const std::string d = w.substr(0, w.size() - 1);
        int n = 0;
        if (Num(d, &n) && n <= 24) {
            *h = n % 24;
            *m = 0;
            return true;
        }
        return false;
    }
    if (!bare_ok) {
        return false;
    }
    bool digits = !w.empty();
    for (char c : w) {
        if (!isdigit(static_cast<unsigned char>(c))) digits = false;
    }
    if (digits && (w.size() == 3 || w.size() == 4)) {  // 930, 1400
        const int v = atoi(w.c_str());
        a = v / 100;
        b = v % 100;
        if (a <= 24 && b < 60) {
            *h = a % 24;
            *m = b;
            return true;
        }
        return false;
    }
    int n = 0;
    if (Num(w, &n) && n <= 24) {
        *h = n % 24;
        *m = 0;
        return true;
    }
    return false;
}

// The clock word already has its minutes: "14:30", "14.30", "14h30", "1430", "930"
bool MinutesGiven(const std::string& w) {
    if (w.empty() || !isdigit(static_cast<unsigned char>(w[0]))) {
        return false;  // "ocho", "una": a word has no minutes
    }
    if (w.find_first_of(":.") != std::string::npos) {
        return true;
    }
    const size_t h = w.find('h');
    if (h != std::string::npos && h + 1 < w.size()) {
        return true;
    }
    bool digits = !w.empty();
    for (char c : w) {
        if (!isdigit(static_cast<unsigned char>(c))) digits = false;
    }
    return digits && w.size() >= 3;
}

enum class Period { kNone, kMorning, kAfternoon, kNight, kEarly };

struct TimeOfDay {
    bool found = false;
    int hour = 0;
    int minute = 0;
    Period period = Period::kNone;
};

Period PeriodWord(const std::string& w) {
    if (w == "manana") return Period::kMorning;
    if (w == "tarde") return Period::kAfternoon;
    if (w == "noche") return Period::kNight;
    if (w == "madrugada") return Period::kEarly;
    return Period::kNone;
}

// After the clock at token i (exclusive): "y media", "y cuarto", "y 10", "menos cuarto",
// "en punto", "h" / "horas", "de la tarde", "pm"
void ClockTail(Toks& t, size_t i, TimeOfDay* tod, bool minutes_given) {
    auto norm = [&](size_t k) -> std::string { return k < t.size() ? t[k].norm : ""; };
    int n = 0;
    if (!minutes_given && norm(i) == "y" &&
        (norm(i + 1) == "media" || norm(i + 1) == "cuarto" ||
         (Num(norm(i + 1), &n) && n < 60 && Unit(norm(i + 2)) != 3600))) {
        tod->minute = norm(i + 1) == "media" ? 30 : norm(i + 1) == "cuarto" ? 15 : n;
        t[i].used = t[i + 1].used = true;
        i += 2;
        if (Unit(norm(i)) == 60) {  // "y 10 minutos"
            t[i++].used = true;
        }
    } else if (!minutes_given && norm(i) == "menos" &&
               (norm(i + 1) == "cuarto" || (Num(norm(i + 1), &n) && n < 60))) {
        const int before = norm(i + 1) == "cuarto" ? 15 : n;
        tod->hour = (tod->hour + 23) % 24;
        tod->minute = 60 - before;
        t[i].used = t[i + 1].used = true;
        i += 2;
    }
    if (norm(i) == "en" && norm(i + 1) == "punto") {
        t[i].used = t[i + 1].used = true;
        i += 2;
    }
    if (In(norm(i), {"h", "hora", "horas", "hrs"})) {
        t[i++].used = true;
    }
    if (In(norm(i), {"pm", "p.m"})) {
        tod->period = Period::kAfternoon;
        t[i].used = true;
        return;
    }
    if (In(norm(i), {"am", "a.m"})) {
        tod->period = Period::kMorning;
        t[i].used = true;
        return;
    }
    if (In(norm(i), {"de", "por"}) && norm(i + 1) == "la" &&
        PeriodWord(norm(i + 2)) != Period::kNone) {
        tod->period = PeriodWord(norm(i + 2));
        t[i].used = t[i + 1].used = t[i + 2].used = true;
    }
}

// The time of day: "a las 14:00", "a las 2 de la tarde", "a la una y media", "las 9",
// "14:30" anywhere, "a mediodía", "a medianoche"
TimeOfDay FindTime(Toks& t) {
    TimeOfDay tod;
    auto norm = [&](size_t k) -> std::string { return k < t.size() ? t[k].norm : ""; };
    for (size_t i = 0; i < t.size(); i++) {
        if (t[i].used) {
            continue;
        }
        if (In(norm(i), {"mediodia", "medianoche"})) {
            tod.found = true;
            tod.hour = norm(i) == "mediodia" ? 12 : 0;
            tod.minute = 0;
            t[i].used = true;
            if (i > 0 && In(norm(i - 1), {"a", "al"})) {
                t[i - 1].used = true;
            }
            return tod;
        }
        size_t at = i;
        bool bare_ok = false;
        if (In(norm(i), {"a", "sobre", "hacia", "para", "de", "desde"}) &&
            In(norm(i + 1), {"las", "la"})) {
            at = i + 2;
            bare_ok = true;
        } else if (In(norm(i), {"las", "la"})) {
            at = i + 1;
            bare_ok = true;
        }
        int h = 0, m = 0;
        if (at < t.size() && !t[at].used && Clock(norm(at), bare_ok, &h, &m)) {
            // "la una" yes; "la 25" (a day?) no: only hours up to 24
            const bool minutes_given = MinutesGiven(norm(at));
            // A bare number followed by a duration unit is not a time ("las 2 horas")
            if (bare_ok && Unit(norm(at + 1)) != 0 && Unit(norm(at + 1)) != 3600) {
                continue;
            }
            tod.found = true;
            tod.hour = h;
            tod.minute = m;
            for (size_t k = i; k <= at; k++) {
                t[k].used = true;
            }
            ClockTail(t, at + 1, &tod, minutes_given);
            return tod;
        }
    }
    return tod;
}

const char* const kWeekdays[] = {"domingo", "lunes", "martes", "miercoles", "jueves", "viernes",
                                 "sabado"};
const char* const kMonthNames[] = {"enero", "febrero", "marzo", "abril", "mayo", "junio", "julio",
                                   "agosto", "septiembre", "octubre", "noviembre", "diciembre"};

struct Day {
    enum Kind { kNone, kOffset, kWeekday, kDate } kind = kNone;
    int value = 0;      // days ahead / weekday 0-6 (Sunday 0) / day of the month
    int month = -1;     // kDate: 0-11, -1 when not said
    Period period = Period::kNone;  // "esta tarde", "esta noche"
};

Day FindDay(Toks& t) {
    Day d;
    auto norm = [&](size_t k) -> std::string { return k < t.size() ? t[k].norm : ""; };
    for (size_t i = 0; i < t.size(); i++) {
        if (t[i].used) {
            continue;
        }
        const std::string w = norm(i);
        if (w == "pasado" && norm(i + 1) == "manana") {
            d.kind = Day::kOffset;
            d.value = 2;
            t[i].used = t[i + 1].used = true;
            return d;
        }
        if (w == "manana" && !(i > 0 && norm(i - 1) == "la")) {
            d.kind = Day::kOffset;
            d.value = 1;
            t[i].used = true;
            return d;
        }
        if (w == "hoy") {
            d.kind = Day::kOffset;
            d.value = 0;
            t[i].used = true;
            return d;
        }
        if (w == "esta" && In(norm(i + 1), {"tarde", "noche", "manana"})) {
            d.kind = Day::kOffset;
            d.value = 0;
            d.period = PeriodWord(norm(i + 1));
            t[i].used = t[i + 1].used = true;
            return d;
        }
        for (int wd = 0; wd < 7; wd++) {
            if (w == kWeekdays[wd]) {
                d.kind = Day::kWeekday;
                d.value = wd;
                t[i].used = true;
                for (size_t k = i; k-- > 0 && k + 3 > i;) {  // "el", "este", "el proximo"
                    if (In(norm(k), {"el", "este", "proximo", "que", "viene"})) {
                        t[k].used = true;
                    } else {
                        break;
                    }
                }
                if (norm(i + 1) == "que" && norm(i + 2) == "viene") {
                    t[i + 1].used = t[i + 2].used = true;
                }
                return d;
            }
        }
        int n = 0;
        if (In(w, {"el", "dia"}) && Num(norm(i + 1), &n) && n >= 1 && n <= 31 &&
            Unit(norm(i + 2)) == 0 && !In(norm(i + 2), {"de"}) ) {
            d.kind = Day::kDate;
            d.value = n;
            t[i].used = t[i + 1].used = true;
            return d;
        }
        if (In(w, {"el", "dia"}) && Num(norm(i + 1), &n) && n >= 1 && n <= 31 &&
            norm(i + 2) == "de") {
            for (int mo = 0; mo < 12; mo++) {
                if (norm(i + 3) == kMonthNames[mo]) {
                    d.kind = Day::kDate;
                    d.value = n;
                    d.month = mo;
                    t[i].used = t[i + 1].used = t[i + 2].used = t[i + 3].used = true;
                    return d;
                }
            }
            // "el 25 de" + something else: still a date ("el 25 de comprar..." is rare)
            d.kind = Day::kDate;
            d.value = n;
            t[i].used = t[i + 1].used = true;
            return d;
        }
    }
    return d;
}

std::string Format(time_t t) {
    struct tm tm;
    localtime_r(&t, &tm);
    char buf[24];
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &tm);
    return buf;
}

time_t At(const struct tm& base, int day_offset, int hour, int minute) {
    struct tm x = {};
    x.tm_year = base.tm_year;
    x.tm_mon = base.tm_mon;
    x.tm_mday = base.tm_mday + day_offset;
    x.tm_hour = hour;
    x.tm_min = minute;
    x.tm_isdst = -1;
    return mktime(&x);
}

// Day + time of day -> "YYYY-MM-DD HH:MM" (always in the future: a time already gone today
// is tomorrow; a past day of the month is next month)
std::string Resolve(const Day& day, TimeOfDay tod, time_t now, bool pm_guess = true) {
    struct tm today;
    localtime_r(&now, &today);
    Period period = tod.period != Period::kNone ? tod.period : day.period;
    int h = tod.hour;
    if (period == Period::kAfternoon && h < 12) h += 12;
    if (period == Period::kNight && h >= 5 && h < 12) h += 12;
    if (period == Period::kNight && h == 12) h = 0;
    if (period == Period::kMorning && h == 12) h = 0;
    const int m = tod.minute;
    switch (day.kind) {
        case Day::kOffset:
            return Format(At(today, day.value, h, m));
        case Day::kWeekday: {
            int ahead = (day.value - today.tm_wday + 7) % 7;
            if (ahead == 0 && At(today, 0, h, m) <= now) {
                ahead = 7;
            }
            return Format(At(today, ahead, h, m));
        }
        case Day::kDate: {
            struct tm x = {};
            x.tm_year = today.tm_year;
            x.tm_mon = day.month >= 0 ? day.month : today.tm_mon;
            x.tm_mday = day.value;
            x.tm_hour = h;
            x.tm_min = m;
            x.tm_isdst = -1;
            time_t t = mktime(&x);
            if (t <= now) {  // gone: next month (or next year when the month was said)
                x = {};
                x.tm_year = today.tm_year + (day.month >= 0 ? 1 : 0);
                x.tm_mon = day.month >= 0 ? day.month : today.tm_mon + 1;
                x.tm_mday = day.value;
                x.tm_hour = h;
                x.tm_min = m;
                x.tm_isdst = -1;
                t = mktime(&x);
            }
            return Format(t);
        }
        default:
            break;
    }
    // No day: today, or tomorrow when it is gone. "a las 5" at 14:00 without "de la mañana"
    // is 17:00 (the next 5 o'clock), not tomorrow at 05:00; not for an alarm (pm_guess false):
    // "alarma a las 7" is 07:00.
    if (At(today, 0, h, m) > now) {
        return Format(At(today, 0, h, m));
    }
    if (pm_guess && period == Period::kNone && h >= 1 && h <= 11 && At(today, 0, h + 12, m) > now) {
        return Format(At(today, 0, h + 12, m));
    }
    return Format(At(today, 1, h, m));
}

// "YYYY-MM-DD HH:MM" for "now + seconds", at least one minute ahead
std::string AfterSeconds(time_t now, int seconds) {
    time_t t = now + seconds;
    if (t % 60 >= 30) {
        t += 60;
    }
    t -= t % 60;
    if (t <= now) {
        t += 60;
    }
    return Format(t);
}

// ---------------------------------------------------------------- texts

// The words not used, as written, without the filler words around them
std::string Rest(const Toks& t, std::initializer_list<const char*> lead_extra = {}) {
    std::vector<const Tok*> w;
    for (const auto& k : t) {
        if (!k.used) {
            w.push_back(&k);
        }
    }
    auto lead = [&](const std::string& n) {
        return In(n, {"que", "de", "a", "para", "el", "la", "los", "las", "un", "una", "me", "lo",
                      "hay", "tengo", "por", "favor", "porfa", "y", "pon", "ponme", "crea", "creame",
                      "anade", "nuevo", "nueva", "con", "del", "al", "e", "o", "tienes", "debo",
                      "acuerdate", "recuerda", "recuerdame", "recordar", "recordatorio", "avisame",
                      "avisa", "sobre", "favor", "hola", "holi", "buenas", "hey", "oye"}) ||
               In(n, lead_extra);
    };
    auto trail = [&](const std::string& n) {
        return In(n, {"a", "de", "el", "la", "las", "los", "y", "para", "que", "por", "favor",
                      "porfa", "e", "o", "del", "al", "con", "en"});  // "en": "recordatorio en" (0.6.6)
    };
    size_t b = 0, e = w.size();
    while (b < e && lead(w[b]->norm)) b++;
    while (e > b && trail(w[e - 1]->norm)) e--;
    std::string s;
    for (size_t k = b; k < e; k++) {
        if (!s.empty()) {
            s += ' ';
        }
        s += w[k]->orig;
    }
    return s;
}

const char* const kFocusWords[] = {"focus", "foco", "pomodoro", "concentrate", "concentrarme",
                                   "concentracion", "concentrar", "concentrarse"};
bool IsFocusWord(const std::string& w) {
    for (const char* f : kFocusWords) {
        if (w == f) return true;
    }
    return false;
}

bool HasFocusWord(const Toks& t) {
    for (const auto& k : t) {
        if (IsFocusWord(k.norm)) return true;
    }
    return false;
}

// A sentence that stops something. "para" alone is ambiguous ("temporizador de 1 hora para el
// horno", "focus 25 para estudiar"): it only counts when no number or duration follows.
bool HasAnyNumber(const Toks& t) {
    for (const auto& k : t) {
        if (!k.norm.empty() && isdigit(static_cast<unsigned char>(k.norm[0]))) return true;
        size_t len = 0;
        if (DurationAt(t, static_cast<size_t>(&k - &t[0]), &len) > 0) return true;
    }
    return false;
}

bool StopIntent(const Toks& t) {
    if (Has(t, {"quita", "quitar", "quitalo", "termina", "terminar", "apaga", "apagar", "acaba",
                "acabar", "deten", "detener", "stop", "cancela", "cancelar", "fin", "sal",
                "salir", "salte", "desactiva", "desactivar", "borra", "borrar", "elimina",
                "eliminar", "anula", "anular"})) {
        return true;
    }
    return Has(t, {"para", "parar", "paralo"}) && !HasAnyNumber(t);
}

bool HasDeleteVerb(const Toks& t) {
    return Has(t, {"borra", "borrar", "borralo", "elimina", "eliminar", "eliminalo", "quita",
                   "quitar", "quitalo", "cancela", "cancelar", "cancelalo", "anula", "anular"});
}

// ---------------------------------------------------------------- intents

Intent Reminder(Toks& t, time_t now, bool alarm, Pending* pending) {
    Intent in;
    in.kind = Kind::kReminder;
    in.alarm = alarm;
    UsePrefix(t, "recuerd");
    UsePrefix(t, "recordatorio");
    UsePrefix(t, "avisame");
    Use(t, {"recordar", "acuerdame", "avisa", "olvides", "olvidar"});
    if (alarm) {
        Use(t, {"alarma", "despiertame", "despierta", "despertador", "despertar", "levantame"});
    }
    int rel = FindRelative(t);
    if (rel == 0) {
        rel = FindRelativeLoose(t);  // "recordatorio a 3 min", "recordatorio 3 min"
    }
    std::string at;
    if (rel > 0) {
        at = AfterSeconds(now, rel);
    } else {
        Day day = FindDay(t);
        TimeOfDay tod = FindTime(t);
        if (tod.found) {
            at = Resolve(day, tod, now, !alarm);
        }
    }
    std::string text = Rest(t);
    if (alarm && text.empty()) {
        text = "Alarma";
    }
    if (text.empty()) {
        in.need = Need::kText;
        if (pending != nullptr) {
            *pending = {Need::kText, "", at, now};
        }
        return in;
    }
    if (at.empty()) {
        in.need = Need::kTime;
        in.text = text;
        if (pending != nullptr) {
            *pending = {Need::kTime, text, "", now};
        }
        return in;
    }
    in.text = text;
    in.at = at;
    return in;
}

Intent Classify(Toks& t, time_t now, Pending* pending) {
    Intent in;
    const std::string s = Joined(t);
    if (t.empty()) {
        in.kind = Kind::kEmpty;
        return in;
    }

    // Claude usage: "claude", "¿cuánto claude me queda?" (not a reminder or a timer about Claude)
    if (Has(t, {"claude"}) && !HasPrefix(t, "recuerd") && !HasPrefix(t, "avisame") &&
        !HasPrefix(t, "recordatorio") && !HasPrefix(t, "temporizador") && !Has(t, {"alarma"})) {
        in.kind = Kind::kClaude;
        return in;
    }

    // Habits (0.6.6): "nuevo hábito beber agua", "crea un hábito" (the name, or "" to ask it);
    // "¿qué hábitos me quedan?", "mis hábitos", "¿cómo voy con los hábitos?". Before the weather
    // and "¿cuánto queda?" ("¿cuántos hábitos me quedan?"); not in a reminder.
    if (HasPrefix(t, "habito") && !HasPrefix(t, "recuerd") && !HasPrefix(t, "avisame") &&
        !Has(t, {"recordatorio", "alarma"})) {
        if (Has(t, {"nuevo", "nueva", "crea", "crear", "creame", "anade", "anadir", "anademe", "agrega",
                    "agregar", "apunta", "otro"})) {
            in.kind = Kind::kHabitAdd;
            UsePrefix(t, "habito");
            Use(t, {"nuevo", "nueva", "crea", "crear", "creame", "anade", "anadir", "anademe", "agrega",
                    "agregar", "apunta", "otro", "llamado", "llamada", "se", "llama"});
            in.text = Rest(t);
            return in;
        }
        in.kind = Kind::kHabitsLeft;
        return in;
    }

    // «Juega» (0.6.7, the portal's key): "juega", "a jugar", "¿jugamos?", "entretente", "haz algo".
    // Not in a reminder or a timer ("recuérdame jugar al pádel a las 18"), nor with a time.
    if ((Has(t, {"juega", "jugar", "juguemos", "jugamos", "entretente"}) || HasPair(t, "haz", "algo")) &&
        !HasPrefix(t, "recuerd") && !HasPrefix(t, "avisame") && !HasPrefix(t, "temporizador") &&
        !Has(t, {"recordatorio", "alarma"})) {
        Toks copy = t;
        if (FindRelative(copy) == 0 && !FindTime(copy).found) {
            in.kind = Kind::kPlay;
            return in;
        }
    }

    // Focus off: "para el focus", "quita el pomodoro"
    if (HasFocusWord(t) && StopIntent(t)) {
        in.kind = Kind::kFocusStop;
        return in;
    }

    // Silence mode: "silencio", "silencio 30 min", "quita el silencio", "modo no molestar"
    if (HasPrefix(t, "silencio") || HasPair(t, "no", "molestar")) {
        if (Has(t, {"quita", "quitar", "quitalo", "desactiva", "desactivar", "sin", "apaga",
                    "apagar", "fuera", "acaba", "termina", "para", "cancela", "off"})) {
            in.kind = Kind::kSilenceOff;
            return in;
        }
        in.kind = Kind::kSilenceOn;
        in.minutes = FindDuration(t) / 60;
        return in;
    }

    // Volume
    const bool up = Has(t, {"sube", "subir", "subelo", "aumenta", "aumentar"}) ||
                    HasPair(t, "mas", "alto") || HasPair(t, "mas", "fuerte") ||
                    HasPair(t, "mas", "volumen");
    const bool down = Has(t, {"baja", "bajar", "bajalo", "reduce", "reducir"}) ||
                      HasPair(t, "mas", "bajo") || HasPair(t, "mas", "flojo") ||
                      HasPair(t, "menos", "volumen");
    if (Has(t, {"volumen"}) || up || down) {
        for (const auto& k : t) {
            int n = 0;
            if (Num(k.norm, &n) && k.norm != "un" && k.norm != "una" && n <= 100 &&
                isdigit(static_cast<unsigned char>(k.norm[0]))) {
                in.kind = Kind::kVolumeSet;
                in.value = n;
                return in;
            }
        }
        if (up) {
            in.kind = Kind::kVolumeUp;
            return in;
        }
        if (down) {
            in.kind = Kind::kVolumeDown;
            return in;
        }
    }

    // "calla": an alert, or the robot talking
    if (Has(t, {"calla", "callate", "callar", "callad", "shh", "shhh", "chist", "chis"}) ||
        HasPair(t, "deja", "de") || HasPair(t, "para", "de")) {
        if (Has(t, {"calla", "callate", "callar", "callad", "shh", "shhh", "chist", "chis",
                    "hablar", "sonar", "pitar"})) {
            in.kind = Kind::kQuiet;
            return in;
        }
    }

    // Timers off
    if (HasPrefix(t, "temporizador") || Has(t, {"timer", "cuenta"})) {
        if (StopIntent(t)) {
            in.kind = Kind::kTimerCancel;
            return in;
        }
    }

    // Delete a reminder: "borra el de la comida", "borra el recordatorio de las 14:00"
    if (HasDeleteVerb(t)) {
        in.kind = Kind::kDeleteReminder;
        Use(t, {"borra", "borrar", "borralo", "elimina", "eliminar", "eliminalo", "quita",
                "quitar", "quitalo", "cancela", "cancelar", "cancelalo", "anula", "anular",
                "alarma"});
        UsePrefix(t, "recordatorio");
        TimeOfDay tod = FindTime(t);
        if (tod.found) {
            in.hour = tod.hour;
            in.minute = tod.minute;
            if (tod.period == Period::kAfternoon && in.hour < 12) in.hour += 12;
        }
        in.text = Rest(t, {"mi", "ese", "este", "esa"});
        return in;
    }

    // Battery: "batería", "¿cuánta batería te queda?", "¿cómo vas de pila?", "¿estás cargando?".
    // Before "¿cuánto queda?" (Focus and timers). Not in a reminder or a timer ("recuérdame
    // comprar pilas", "avísame en 20 min de la batería") nor with a time.
    if ((HasPrefix(t, "bateria") || Has(t, {"pila", "pilas", "cargando"})) &&
        !HasPrefix(t, "recuerd") && !HasPrefix(t, "avisame") && !HasPrefix(t, "temporizador") &&
        !Has(t, {"recordar", "recordatorio", "acuerdame", "alarma"})) {
        Toks copy = t;
        if (FindRelative(copy) == 0 && !FindTime(copy).found) {
            in.kind = Kind::kBattery;
            return in;
        }
    }

    // Weather: "¿qué tiempo hace?", "el tiempo", "¿va a llover?", "temperatura", "¿hace frío?".
    // Before "¿cuánto (tiempo) queda?"; never in a reminder, an alarm or a timer ("recuérdame
    // coger el paraguas si llueve", "temporizador de 10 min para la lluvia").
    {
        const bool asks_time_left = Has(t, {"queda", "quedan", "falta", "faltan", "lleva", "cuanto", "cuanta"});
        const bool weather = (Has(t, {"tiempo"}) && (Has(t, {"que", "hace", "hara", "hoy"}) || s == "tiempo" ||
                                                      s == "el tiempo") && !asks_time_left) ||
                             Has(t, {"temperatura", "clima", "llueve", "llover", "lloviendo", "lluvia",
                                     "grados", "paraguas"}) ||
                             (Has(t, {"hace"}) && Has(t, {"frio", "calor", "sol", "viento"}));
        if (weather && !HasPrefix(t, "recuerd") && !HasPrefix(t, "avisame") && !HasPrefix(t, "temporizador") &&
            !Has(t, {"recordar", "recordatorio", "acuerdame", "alarma", "despiertame", "pon", "ponme"})) {
            in.kind = Kind::kWeather;
            return in;
        }
    }

    // Questions
    if (Has(t, {"cuanto", "cuanta"}) &&
        Has(t, {"queda", "quedan", "falta", "faltan", "lleva"})) {
        in.kind = Kind::kTimeLeft;
        return in;
    }
    const bool reminder_word = HasPrefix(t, "recuerd") || HasPrefix(t, "avisame");
    if (!reminder_word && Has(t, {"hoy"}) &&
        (s == "hoy" || Has(t, {"que", "agenda", "resumen", "plan", "planes"}))) {
        in.kind = Kind::kToday;
        return in;
    }
    if (!reminder_word && (s == "agenda" || s == "resumen")) {
        in.kind = Kind::kToday;
        return in;
    }
    // "recordatorio" alone asks «¿Cuándo y qué te recuerdo?» (0.6.6); "recordatorios" lists them
    if (!reminder_word && HasPrefix(t, "recordatorio") && s != "recordatorio" &&
        (t.size() == 1 || Has(t, {"que", "mis", "lista", "listar", "ver", "dime", "cuales",
                                  "tengo", "hay", "muestra", "ensename", "todos"}))) {
        TimeOfDay probe;
        Toks copy = t;
        probe = FindTime(copy);
        if (!probe.found) {
            in.kind = Kind::kListReminders;
            return in;
        }
    }
    if (Has(t, {"que"}) && Has(t, {"pendiente", "pendientes"})) {
        in.kind = Kind::kListReminders;
        return in;
    }

    // Focus start: "focus", "focus 50", "focus 25 con 5 de descanso", "concéntrate 1 minuto"
    if (HasFocusWord(t) || HasPair(t, "a", "trabajar")) {
        in.kind = Kind::kFocusStart;
        for (auto& k : t) {
            if (IsFocusWord(k.norm)) k.used = true;
        }
        // The break: "con 5 de descanso", "5 de descanso", "descanso de 5", "25/5"
        for (size_t i = 0; i < t.size(); i++) {
            int n = 0;
            if (t[i].norm == "descanso" || t[i].norm == "pausa") {
                t[i].used = true;
                if (i >= 2 && t[i - 1].norm == "de" && Num(t[i - 2].norm, &n)) {
                    in.break_minutes = n;
                    t[i - 1].used = t[i - 2].used = true;
                } else if (i + 2 < t.size() && t[i + 1].norm == "de") {
                    size_t len = 0;
                    const int sec = DurationAt(t, i + 2, &len);
                    if (sec > 0) {
                        in.break_minutes = sec / 60;
                        for (size_t k = i + 1; k < i + 2 + len; k++) t[k].used = true;
                    } else if (Num(t[i + 2].norm, &n)) {
                        in.break_minutes = n;
                        t[i + 1].used = t[i + 2].used = true;
                    }
                }
            }
            int a = 0, b = 0;
            if (sscanf(t[i].norm.c_str(), "%d/%d", &a, &b) == 2 && a > 0 && b > 0) {
                in.minutes = a;
                in.break_minutes = b;
                t[i].used = true;
            }
        }
        if (in.minutes == 0) {
            const int sec = FindDuration(t);
            if (sec > 0) {
                in.minutes = (sec + 59) / 60;
            } else {
                for (auto& k : t) {
                    int n = 0;
                    if (!k.used && Num(k.norm, &n) && isdigit(static_cast<unsigned char>(k.norm[0]))) {
                        in.minutes = n;
                        k.used = true;
                        break;
                    }
                }
            }
        }
        return in;
    }
    if (Has(t, {"descanso", "descansar", "pausa"})) {
        in.kind = Kind::kFocusBreak;
        return in;
    }
    if (HasPair(t, "otro", "bloque") || HasPair(t, "siguiente", "bloque") ||
        Has(t, {"seguimos"})) {
        in.kind = Kind::kFocusBlock;
        return in;
    }

    // Alarm: "alarma a las 7", "despiértame a las 7"
    if (Has(t, {"alarma", "despiertame", "despertador", "levantame"})) {
        Use(t, {"pon", "ponme", "una", "un", "me"});
        return Reminder(t, now, true, pending);
    }

    // Timer: "temporizador 10 min", "pon 5 minutos", "avísame en 10 minutos"
    const bool timer_word = HasPrefix(t, "temporizador") || Has(t, {"timer", "cronometro"}) ||
                            HasPair(t, "cuenta", "atras");
    if (timer_word || ((Has(t, {"pon", "ponme"}) || HasPrefix(t, "avisame")) && !reminder_word) ||
        (HasPrefix(t, "avisame") && !HasPrefix(t, "recuerd"))) {
        Toks copy = t;
        UsePrefix(copy, "temporizador");
        Use(copy, {"timer", "cronometro", "cuenta", "atras", "pon", "ponme", "un", "una", "de",
                   "avisame", "avisa", "me", "en", "dentro"});
        UsePrefix(copy, "avisame");
        const int sec = FindDuration(copy);
        const std::string label = Rest(copy, {"para"});
        if (timer_word || (sec > 0 && label.empty())) {
            in.kind = Kind::kTimer;
            in.seconds = sec;
            in.text = label;
            return in;
        }
    }

    // Reminder: a reminder word, or a time / day / "en 20 minutos" and some text
    if (reminder_word || Has(t, {"recordar", "recordatorio", "acuerdame", "avisa"})) {
        return Reminder(t, now, false, pending);
    }
    {
        Toks copy = t;
        const bool rel = FindRelative(copy) > 0;
        const bool time = FindTime(copy).found;
        const bool day = FindDay(copy).kind != Day::kNone;
        if ((rel || time || day) && !Rest(copy).empty() && (rel || time)) {
            return Reminder(t, now, false, pending);
        }
    }

    // Only a greeting: "hola", "buenas tardes", "¿qué tal estás?" (not "hola, pon un focus")
    {
        bool greeting = HasPair(t, "que", "tal") || HasPair(t, "como", "estas") ||
                        HasPair(t, "como", "esta") || HasPair(t, "como", "va");
        bool only = true;
        for (const auto& k : t) {
            if (In(k.norm, {"hola", "holi", "holaa", "buenas", "buenos", "buen", "hey", "ey", "saludos",
                            "hello", "hi"})) {
                greeting = true;
            } else if (!In(k.norm, {"dias", "dia", "tardes", "noches", "que", "tal", "como", "estas",
                                    "esta", "va", "todo", "bien", "y", "tu", "latido", "latiddo",
                                    "robot", "amigo", "guapo", "por", "ahi"})) {
                only = false;
            }
        }
        if (greeting && only) {
            in.kind = Kind::kGreeting;
            return in;
        }
    }

    in.kind = Kind::kUnknown;
    return in;
}

}  // namespace

namespace {

// "a las 14:19", "mañana a las 9:00", "el 25/11 a las 9:00" for "YYYY-MM-DD HH:MM"
std::string WhenWords(const std::string& at, time_t now) {
    int y = 0, mo = 0, d = 0, h = 0, mi = 0;
    if (sscanf(at.c_str(), "%d-%d-%d %d:%d", &y, &mo, &d, &h, &mi) != 5) {
        return at;
    }
    char clock[8];
    snprintf(clock, sizeof(clock), "%d:%02d", h, mi);
    struct tm today = {};
    localtime_r(&now, &today);
    struct tm tomorrow_tm = today;
    tomorrow_tm.tm_mday += 1;
    tomorrow_tm.tm_hour = 12;
    const time_t tomorrow_t = mktime(&tomorrow_tm);
    struct tm tomorrow = {};
    localtime_r(&tomorrow_t, &tomorrow);
    if (y == today.tm_year + 1900 && mo == today.tm_mon + 1 && d == today.tm_mday) {
        return std::string("a las ") + clock;
    }
    if (y == tomorrow.tm_year + 1900 && mo == tomorrow.tm_mon + 1 && d == tomorrow.tm_mday) {
        return std::string("mañana a las ") + clock;
    }
    char day[16];
    snprintf(day, sizeof(day), "%d/%d", d, mo);
    return std::string("el ") + day + " a las " + clock;
}

}  // namespace

std::string AskText(const std::string& at, time_t now) {
    return "¿Qué te recuerdo " + WhenWords(at, now) + "?";
}

std::string ConfirmText(const std::string& at, const std::string& text, time_t now) {
    return "Vale, " + WhenWords(at, now) + " te recuerdo «" + text + "»";
}

bool AskTextExpired(const Pending& p, time_t now) {
    return p.need == Need::kText && !p.at.empty() && now - p.since >= kAskTextSeconds;
}

std::string Normalize(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); i++) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == 0xC3 && i + 1 < s.size()) {
            const unsigned char d = static_cast<unsigned char>(s[i + 1]);
            const char* map = nullptr;
            switch (d) {
                case 0xA1: case 0x81: map = "a"; break;  // á Á
                case 0xA9: case 0x89: map = "e"; break;  // é É
                case 0xAD: case 0x8D: map = "i"; break;  // í Í
                case 0xB3: case 0x93: map = "o"; break;  // ó Ó
                case 0xBA: case 0x9A: case 0xBC: case 0x9C: map = "u"; break;  // ú Ú ü Ü
                case 0xB1: case 0x91: map = "n"; break;  // ñ Ñ
                default: break;
            }
            if (map != nullptr) {
                out += map;
                i++;
                continue;
            }
        }
        out += static_cast<char>(tolower(c));
    }
    return out;
}

ChatEnd EndOfChat(const std::string& input) {
    // lower case without accents, only letters, digits and «/», single spaces; the polite words out
    const std::string n = Normalize(input);
    std::vector<std::string> words;
    std::string w;
    auto flush = [&]() {
        static const char* const kPolite[] = {"gracias", "muchas", "vale", "ok", "bueno", "pues", "ya", "por",
                                              "hoy", "favor", "venga", "y"};
        bool polite = false;
        for (const char* p : kPolite) polite = polite || w == p;
        if (!w.empty() && !polite) words.push_back(w);
        w.clear();
    };
    for (char c : n) {
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '/') {
            w += c;
        } else {
            flush();
        }
    }
    flush();
    std::string s;
    for (const auto& x : words) s += (s.empty() ? "" : " ") + x;
    if (s.empty()) return ChatEnd::kNone;
    for (const char* c : {"/borrar", "/nuevo", "borra la conversacion", "borrar la conversacion",
                          "borra conversacion", "borrar conversacion", "borra el chat", "borrar el chat",
                          "borrar chat", "empezar de cero", "empieza de cero", "empecemos de cero",
                          "empezamos de cero", "nueva conversacion"}) {
        if (s == c) return ChatEnd::kClear;
    }
    for (const char* c : {"/fin", "adios", "hasta luego", "hasta manana", "hasta pronto", "chao", "chau",
                          "nada mas", "eso es todo", "es todo", "terminar", "termina", "terminamos",
                          "fin", "cierra la conversacion", "cerrar la conversacion", "cierra el chat",
                          "terminar la conversacion", "termina la conversacion"}) {
        if (s == c) return ChatEnd::kEnd;
    }
    return ChatEnd::kNone;
}

bool CompleteOrder(const Intent& in) {
    switch (in.kind) {
        case Kind::kReminder: return in.need == Need::kNone && !in.at.empty();
        case Kind::kTimer: return in.seconds > 0;
        case Kind::kFocusStart: return in.minutes > 0;
        case Kind::kDeleteReminder: return !in.text.empty() || in.hour >= 0;
        case Kind::kHabitAdd: return !in.text.empty();
        case Kind::kTimerCancel:
        case Kind::kFocusStop:
        case Kind::kFocusBreak:
        case Kind::kFocusBlock:
        case Kind::kQuiet:
        case Kind::kSilenceOn:
        case Kind::kSilenceOff:
        case Kind::kVolumeUp:
        case Kind::kVolumeDown:
        case Kind::kVolumeSet:
        case Kind::kListReminders:
        case Kind::kToday:
        case Kind::kTimeLeft:
        case Kind::kBattery:
        case Kind::kWeather:
        case Kind::kClaude:
        case Kind::kHabitsLeft:
        case Kind::kPlay:
            return true;
        default:  // kEmpty, kUnknown, kGreeting, kCancelQuestion
            return false;
    }
}

bool IsCancel(const std::string& input) {
    const Toks t = Tokenize(input);
    if (t.empty()) {
        return false;
    }
    bool key = false;
    for (const auto& k : t) {
        if (In(k.norm, {"nada", "dejalo", "deja", "dejalo", "no", "cancela", "cancelar", "cancelalo",
                        "olvidalo", "olvida", "olvidate", "luego", "despues", "ninguno", "ninguna", "igual",
                        "nah", "nop", "paso", "otro", "otra", "tarde"})) {
            key = true;
        } else if (!In(k.norm, {"por", "ahora", "de", "momento", "mejor", "gracias", "ya", "da", "lo", "mas",
                                "en", "dia", "vez", "ok", "vale", "eso", "esto", "pues", "bueno",
                                "y", "e", "que", "asi", "nada"})) {
            return false;
        }
    }
    return key;
}

Intent Parse(const std::string& input, time_t now, Pending* pending) {
    Toks t = Tokenize(input);
    if (pending != nullptr && pending->need != Need::kNone &&
        now - pending->since > kPendingSeconds) {
        *pending = Pending{};
    }
    if (pending == nullptr || pending->need == Need::kNone) {
        return Classify(t, now, pending);
    }

    // A question waits: "¿A qué hora?" or "¿Qué te recuerdo?"
    const std::string s = Joined(t);
    Intent in;
    if (IsCancel(input)) {  // «nada», «nada por ahora», «luego»... (0.6.8)
        *pending = Pending{};
        in.kind = Kind::kCancelQuestion;
        return in;
    }
    // Another command instead of the answer: do it and forget the question
    {
        Toks copy = t;
        Pending none;
        Intent other = Classify(copy, now, &none);
        const bool command = other.kind != Kind::kUnknown && other.kind != Kind::kReminder &&
                             other.kind != Kind::kEmpty && other.kind != Kind::kDeleteReminder;
        if (command || (other.kind == Kind::kReminder && other.need == Need::kNone)) {
            *pending = Pending{};
            return other;
        }
    }
    const Pending p = *pending;
    if (p.need == Need::kTime) {
        std::string at;
        int rel = FindRelative(t);
        if (rel == 0) {
            rel = FindRelativeLoose(t);  // "3 min", "a 3 min"
        }
        if (rel > 0) {
            at = AfterSeconds(now, rel);
        } else {
            Day day = FindDay(t);
            TimeOfDay tod = FindTime(t);
            if (!tod.found) {
                // A bare answer: "14", "14:30", "1400", "2 de la tarde"
                for (size_t i = 0; i < t.size() && !tod.found; i++) {
                    int h = 0, m = 0;
                    if (!t[i].used && Clock(t[i].norm, true, &h, &m)) {
                        tod.found = true;
                        tod.hour = h;
                        tod.minute = m;
                        t[i].used = true;
                        ClockTail(t, i + 1, &tod, MinutesGiven(t[i].norm));
                    }
                }
            }
            if (tod.found) {
                at = Resolve(day, tod, now);
            }
        }
        in.kind = Kind::kReminder;
        in.text = p.text;
        if (at.empty()) {
            in.need = Need::kTime;  // ask again
            pending->since = now;
            return in;
        }
        *pending = Pending{};
        in.at = at;
        return in;
    }
    // p.need == kText
    in.kind = Kind::kReminder;
    if (p.at.empty()) {
        // "¿Cuándo y qué te recuerdo?" (0.6.6): the time, the text or both ("en 10 min la ropa")
        std::string at;
        int rel = FindRelative(t);
        if (rel == 0) {
            rel = FindRelativeLoose(t);
        }
        if (rel > 0) {
            at = AfterSeconds(now, rel);
        } else {
            Toks copy = t;  // a day alone ("mañana comprar pan") stays in the text
            Day day = FindDay(copy);
            TimeOfDay tod = FindTime(copy);
            if (tod.found) {
                t = copy;
                at = Resolve(day, tod, now);
            }
        }
        const std::string what = Rest(t);
        if (at.empty() && what.empty()) {
            in.need = Need::kText;
            pending->since = now;
            return in;
        }
        if (what.empty()) {
            *pending = {Need::kText, "", at, now};  // "¿Qué te recuerdo a las 18:00?"
            in.need = Need::kText;
            return in;
        }
        if (at.empty()) {
            *pending = {Need::kTime, what, "", now};
            in.need = Need::kTime;
            in.text = what;
            return in;
        }
        *pending = Pending{};
        in.text = what;
        in.at = at;
        return in;
    }
    std::string text = Rest(t);
    if (text.empty()) {
        in.need = Need::kText;
        pending->since = now;
        return in;
    }
    if (p.at.empty()) {
        // The text came first; now the time
        *pending = {Need::kTime, text, "", now};
        in.need = Need::kTime;
        in.text = text;
        return in;
    }
    *pending = Pending{};
    in.text = text;
    in.at = p.at;
    return in;
}

}  // namespace latiddo_text
