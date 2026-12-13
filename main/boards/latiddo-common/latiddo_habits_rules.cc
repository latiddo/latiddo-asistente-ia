#include "latiddo_habits_rules.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstdio>

#include "latiddo_json.h"

namespace latiddo_habits_rules {

namespace {

// Howard Hinnant's days_from_civil / civil_from_days
int DaysFromCivil(int y, int m, int d) {
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const int yoe = y - era * 400;
    const int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

const Habit* Find(const std::vector<Habit>& habits, int id) {
    for (const auto& h : habits) {
        if (h.id == id) {
            return &h;
        }
    }
    return nullptr;
}

void SetAmount(State* s, int id, int amount) {
    for (auto& p : s->progress) {
        if (p.first == id) {
            p.second = amount;
            if (amount <= 0) {
                s->progress.erase(std::remove_if(s->progress.begin(), s->progress.end(),
                                                 [id](const std::pair<int, int>& x) { return x.first == id; }),
                                  s->progress.end());
            }
            return;
        }
    }
    if (amount > 0) {
        s->progress.push_back({id, amount});
    }
}

// «Hoy no» off; true when it was on
bool Unskip(State* s, int id) {
    const auto it = std::find(s->skipped.begin(), s->skipped.end(), id);
    if (it == s->skipped.end()) {
        return false;
    }
    s->skipped.erase(it);
    return true;
}

bool Complete(const std::vector<Habit>& habits, const State& s, int day) {
    const int due = DueCount(habits, day);
    return due > 0 && DoneCount(habits, s) == due;
}

std::vector<std::string> Words(const std::string& normalized) {
    std::vector<std::string> out;
    std::string w;
    for (char c : normalized + " ") {
        if (c == ' ') {
            if (!w.empty()) {
                out.push_back(w);
            }
            w.clear();
        } else {
            w += c;
        }
    }
    return out;
}

bool Filler(const std::string& w) {
    static const char* const kWords[] = {
        "ya", "he", "hecho", "hecha", "hice", "acabo", "acabado", "terminado", "termine", "hago",
        "la", "el", "los", "las", "lo", "de", "del", "mi", "mis", "tu", "un", "una", "unos", "que",
        "y", "a", "al", "por", "para", "con", "en", "hoy", "habito", "habitos", "marca", "marcar",
        "como", "esta", "este", "eso", "esto", "listo", "lista", "me", "se", "ha", "hemos",
        "hacer", "completado", "completo", "cumplido", "otro", "otra", "mas"};
    for (const char* k : kWords) {
        if (w == k) {
            return true;
        }
    }
    return false;
}

std::string Stem(const std::string& w) {
    return w.size() > 5 ? w.substr(0, 5) : w;
}

// Spanish verb forms share their first 3-4 letters with the noun or infinitive of the habit
// ("bebido" ~ "beber", "leído" ~ "leer"): a softer comparison for the third step of Match
std::string Infinitive(const std::string& w) {
    // irregular participles that share no root with their verb
    static const char* const kPairs[][2] = {{"leido", "leer"},       {"visto", "ver"},  {"escrito", "escribir"},
                                            {"puesto", "poner"},     {"dicho", "decir"}, {"vuelto", "volver"},
                                            {"corrido", "correr"}};
    for (const auto& p : kPairs) {
        if (w == p[0]) {
            return p[1];
        }
    }
    return w;
}

bool SameRoot(const std::string& said, const std::string& name_word) {
    const std::string a = Infinitive(said);
    if (Stem(a) == Stem(name_word)) {
        return true;
    }
    // the first 3 letters of two words of 4 or more ("bebido" ~ "beber")
    return a.size() >= 4 && name_word.size() >= 4 && a.compare(0, 3, name_word, 0, 3) == 0;
}

void Escape(const std::string& in, std::string* out) {
    for (char c : in) {
        if (c == '"' || c == '\\') {
            *out += '\\';
            *out += c;
        } else if (static_cast<unsigned char>(c) < 0x20) {
            *out += ' ';
        } else {
            *out += c;
        }
    }
}

std::string Join(const std::vector<std::string>& parts) {
    std::string s;
    for (size_t i = 0; i < parts.size(); i++) {
        if (i > 0) {
            s += i + 1 == parts.size() ? " y " : ", ";
        }
        s += parts[i];
    }
    return s;
}

}  // namespace

// ---------------------------------------------------------------- days and times

int DayNumber(int year, int month, int mday) {
    return DaysFromCivil(year, month, mday);
}

void DateOf(int day, int* year, int* month, int* mday) {
    int z = day + 719468;
    const int era = (z >= 0 ? z : z - 146096) / 146097;
    const int doe = z - era * 146097;
    const int yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int y = yoe + era * 400;
    const int doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const int mp = (5 * doy + 2) / 153;
    const int d = doy - (153 * mp + 2) / 5 + 1;
    const int m = mp + (mp < 10 ? 3 : -9);
    *year = y + (m <= 2);
    *month = m;
    *mday = d;
}

int Weekday(int day) {
    // 1970-01-01 was a Thursday (3 with Monday = 0)
    return ((day % 7) + 7 + 3) % 7;
}

bool On(const Habit& h, int day) {
    return (h.days >> Weekday(day)) & 1;
}

bool ParseTime(const std::string& text, int* minute) {
    int h = 0, m = 0;
    char extra = 0;
    if (std::sscanf(text.c_str(), "%d:%d%c", &h, &m, &extra) != 2 || h < 0 || h > 23 || m < 0 || m > 59) {
        return false;
    }
    *minute = h * 60 + m;
    return true;
}

std::string TimeText(int minute) {
    char buf[8];
    std::snprintf(buf, sizeof(buf), "%02d:%02d", (minute / 60) % 24, minute % 60);
    return buf;
}

std::string DaysText(int days) {
    days &= kAllDays;
    if (days == kAllDays) {
        return "todos los días";
    }
    if (days == 0x1F) {
        return "de lunes a viernes";
    }
    if (days == 0x60) {
        return "sábados y domingos";
    }
    static const char* const kNames[] = {"lun", "mar", "mié", "jue", "vie", "sáb", "dom"};
    std::vector<std::string> parts;
    for (int k = 0; k < 7; k++) {
        if ((days >> k) & 1) {
            parts.push_back(kNames[k]);
        }
    }
    return parts.empty() ? "ningún día" : Join(parts);
}

bool ParseDays(const std::string& text, int* days) {
    const std::string t = " " + Normalize(text) + " ";
    if (t.find(" todos ") != std::string::npos || t.find(" diario") != std::string::npos ||
        t.find(" cada dia ") != std::string::npos || t == "  ") {
        *days = kAllDays;
        return true;
    }
    if (t.find("laborable") != std::string::npos || t.find("entre semana") != std::string::npos ||
        t.find("lunes a viernes") != std::string::npos) {
        *days = 0x1F;
        return true;
    }
    if (t.find("fin de semana") != std::string::npos || t.find("fines de semana") != std::string::npos) {
        *days = 0x60;
        return true;
    }
    static const char* const kStems[] = {"lun", "mar", "mie", "jue", "vie", "sab", "dom"};
    int mask = 0;
    for (const auto& w : Words(Normalize(text))) {
        for (int k = 0; k < 7; k++) {
            if (w.compare(0, 3, kStems[k]) == 0 && !(k == 1 && w.compare(0, 4, "marz") == 0)) {
                mask |= 1 << k;
            }
        }
    }
    if (mask == 0) {
        return false;
    }
    *days = mask;
    return true;
}

namespace {

// Spread: the minutes between two notices (the window divided by the goal)
int SpreadStep(const Habit& h) {
    const int n = h.goal > 0 ? h.goal : 1;
    return (h.until - h.minute) / n;
}

}  // namespace

std::vector<int> Times(const Habit& h) {
    std::vector<int> out;
    switch (h.remind) {
        case Remind::kNone:
            break;
        case Remind::kSpread: {
            const int n = h.goal > 0 ? h.goal : 1;
            for (int i = 0; i < n; i++) {
                out.push_back(h.minute + (h.until - h.minute) * i / n);
            }
            break;
        }
        default:
            out.push_back(h.minute);
            break;
    }
    return out;
}

std::string SpreadText(const Habit& h) {
    const int step = SpreadStep(h);
    const int hours = step / 60, minutes = step % 60;
    if (hours == 0) {
        return std::to_string(minutes) + " min";
    }
    if (minutes == 0) {
        return std::to_string(hours) + " h";
    }
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%d h %02d", hours, minutes);
    return buf;
}

std::string ScheduleText(const Habit& h) {
    switch (h.remind) {
        case Remind::kNone:
            return "sin aviso";
        case Remind::kSpread:
            return std::to_string(h.goal > 0 ? h.goal : 1) + (h.goal == 1 ? " aviso" : " avisos") + " de " +
                   TimeText(h.minute) + " a " + TimeText(h.until) +
                   (h.goal > 1 ? ", uno cada " + SpreadText(h) : std::string());
        default:
            return "a las " + TimeText(h.minute);
    }
}

std::string GoalText(const Habit& h) {
    switch (h.kind) {
        case Kind::kAmount:
            return std::to_string(h.goal) + (h.unit.empty() ? std::string(h.goal == 1 ? " vez" : " veces") : " " + h.unit);
        case Kind::kTimer:
            return std::to_string(h.goal) + " min";
        default:
            return "";
    }
}

// ---------------------------------------------------------------- today and the streak

int Goal(const Habit& h) {
    return h.kind == Kind::kAmount ? (h.goal > 0 ? h.goal : 1) : 1;
}

int Amount(const State& s, int id) {
    for (const auto& p : s.progress) {
        if (p.first == id) {
            return p.second;
        }
    }
    return 0;
}

bool IsDone(const Habit& h, const State& s) {
    return Amount(s, h.id) >= Goal(h);
}

bool Skipped(const State& s, int id) {
    return std::find(s.skipped.begin(), s.skipped.end(), id) != s.skipped.end();
}

int SkippedCount(const std::vector<Habit>& habits, const State& s) {
    int n = 0;
    for (const auto& h : habits) {
        n += On(h, s.day) && !IsDone(h, s) && Skipped(s, h.id) ? 1 : 0;
    }
    return n;
}

int Streak(const State& s) {
    return s.skipped.empty() ? s.streak : 0;
}

std::string ProgressText(const Habit& h, const State& s) {
    if (h.kind != Kind::kAmount) {
        return "";
    }
    return std::to_string(std::min(Amount(s, h.id), Goal(h))) + "/" + std::to_string(Goal(h));
}

std::vector<const Habit*> Today(const std::vector<Habit>& habits, int day) {
    std::vector<const Habit*> out;
    for (const auto& h : habits) {
        if (On(h, day)) {
            out.push_back(&h);
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const Habit* a, const Habit* b) { return a->minute < b->minute; });
    return out;
}

int DueCount(const std::vector<Habit>& habits, int day) {
    int n = 0;
    for (const auto& h : habits) {
        n += On(h, day) ? 1 : 0;
    }
    return n;
}

int DoneCount(const std::vector<Habit>& habits, const State& s) {
    int n = 0;
    for (const auto& h : habits) {
        n += On(h, s.day) && IsDone(h, s) ? 1 : 0;
    }
    return n;
}

void Roll(const std::vector<Habit>& habits, int today, State* s) {
    if (s->day == today) {
        return;
    }
    if (s->day < 0 || today < s->day) {
        // first day ever, or the clock went back: start today, the streak as it was
        s->day = today;
        s->progress.clear();
        s->counted = false;
        s->skipped.clear();
        return;
    }
    bool broken = !s->counted && DueCount(habits, s->day) > 0;
    const int gap = today - s->day - 1;
    if (!broken && gap > 0) {
        if (gap >= kMaxGapDays) {
            broken = !habits.empty();
        } else {
            for (int d = s->day + 1; d < today && !broken; d++) {
                broken = DueCount(habits, d) > 0;
            }
        }
    }
    if (broken) {
        s->streak = 0;
    }
    s->day = today;
    s->progress.clear();
    s->counted = false;
    s->skipped.clear();
}

void Recount(const std::vector<Habit>& habits, State* s) {
    const bool full = Complete(habits, *s, s->day);
    if (full && !s->counted) {
        s->streak++;
        s->counted = true;
    } else if (!full && s->counted) {
        s->streak = s->streak > 0 ? s->streak - 1 : 0;
        s->counted = false;
    }
}

bool Add(const std::vector<Habit>& habits, State* s, int id, int amount) {
    const Habit* h = Find(habits, id);
    if (h == nullptr || amount == 0) {
        return false;
    }
    const int before = Amount(*s, id);
    int after;
    if (h->kind == Kind::kAmount) {
        after = std::clamp(before + amount, 0, Goal(*h));
    } else {
        after = amount > 0 ? 1 : 0;
    }
    if (after > before) {
        Unskip(s, id);  // done after all: no «hoy no»
    }
    if (after == before) {
        return false;
    }
    SetAmount(s, id, after);
    Recount(habits, s);
    return true;
}

bool Mark(const std::vector<Habit>& habits, State* s, int id, bool done) {
    const Habit* h = Find(habits, id);
    if (h == nullptr) {
        return false;
    }
    const int before = Amount(*s, id);
    const int after = done ? Goal(*h) : 0;
    if (done) {
        Unskip(s, id);
    }
    if (after == before) {
        return false;
    }
    SetAmount(s, id, after);
    Recount(habits, s);
    return true;
}

bool Skip(const std::vector<Habit>& habits, State* s, int id, bool on) {
    const Habit* h = Find(habits, id);
    if (h == nullptr) {
        return false;
    }
    if (!on) {
        return Unskip(s, id);
    }
    if (!On(*h, s->day) || IsDone(*h, *s) || Skipped(*s, id)) {
        return false;
    }
    s->skipped.push_back(id);
    Recount(habits, s);
    return true;
}

void Forget(const std::vector<Habit>& habits, State* s, int id) {
    const Habit* h = Find(habits, id);
    if (h == nullptr) {
        SetAmount(s, id, 0);
        Unskip(s, id);
    } else if (Amount(*s, id) > Goal(*h)) {
        SetAmount(s, id, Goal(*h));
    }
    Recount(habits, s);
}

std::vector<int> Due(const std::vector<Habit>& habits, const State& s, int from_minute, int to_minute) {
    std::vector<std::pair<int, int>> hits;  // (time, id)
    for (const Habit* h : Today(habits, s.day)) {
        if (IsDone(*h, s) || Skipped(s, h->id)) {
            continue;
        }
        const std::vector<int> times = Times(*h);
        for (size_t i = 0; i < times.size(); i++) {
            const int t = times[i];
            if (t > from_minute && t <= to_minute) {
                // spread: the i-th notice (from 0) only while fewer than i + 1 are done
                if (h->remind == Remind::kSpread && Amount(s, h->id) > static_cast<int>(i)) {
                    break;
                }
                hits.push_back({t, h->id});
                break;
            }
        }
    }
    std::stable_sort(hits.begin(), hits.end());
    std::vector<int> out;
    for (const auto& x : hits) {
        out.push_back(x.second);
    }
    return out;
}

const Habit* NextPending(const std::vector<Habit>& habits, const State& s, int minute) {
    const Habit* first = nullptr;
    const Habit* best = nullptr;
    int best_time = 24 * 60;
    for (const Habit* h : Today(habits, s.day)) {
        if (IsDone(*h, s) || Skipped(s, h->id)) {
            continue;
        }
        if (first == nullptr) {
            first = h;
        }
        for (int t : Times(*h)) {
            if (t >= minute && t < best_time) {
                best = h;
                best_time = t;
                break;
            }
        }
    }
    return best != nullptr ? best : first;
}

Snooze SnoozeTo(const Habit& h, const State& s, int minute, int snooze_minutes, int* at) {
    const int end = h.remind == Remind::kSpread ? h.until : 24 * 60 - 1;
    // the next notice of its own that would ring (spread: the i-th only while fewer than i + 1 are done)
    const std::vector<int> times = Times(h);
    int next = -1;
    for (size_t i = 0; i < times.size(); i++) {
        if (times[i] > minute &&
            (h.remind != Remind::kSpread || Amount(s, h.id) <= static_cast<int>(i))) {
            next = times[i];
            break;
        }
    }
    const int later = minute + snooze_minutes;
    if (next >= 0 && next <= later && next <= end) {
        *at = next;
        return Snooze::kNext;
    }
    if (minute >= end) {
        *at = -1;
        return Snooze::kNone;
    }
    *at = later < end ? later : end;
    return Snooze::kAt;
}

// ---------------------------------------------------------------- checks and names

bool Validate(Habit* h, std::string* error) {
    std::string clean;
    if (!CleanName(h->name, &clean, error)) {
        return false;
    }
    h->name = clean;
    h->days &= kAllDays;
    if (h->days == 0) {
        *error = "Elige al menos un día";
        return false;
    }
    if (h->minute < 0 || h->minute >= 24 * 60) {
        *error = "La hora del aviso no es válida";
        return false;
    }
    switch (h->kind) {
        case Kind::kAmount: {
            if (h->goal < 1 || h->goal > kMaxAmount) {
                *error = "La cantidad tiene que ir de 1 a " + std::to_string(kMaxAmount);
                return false;
            }
            std::string unit, unit_error;
            if (!h->unit.empty() && CleanName(h->unit, &unit, &unit_error)) {
                h->unit = unit.size() > kMaxUnit ? unit.substr(0, kMaxUnit) : unit;
            } else {
                h->unit.clear();
            }
            break;
        }
        case Kind::kTimer:
            if (h->goal < 1 || h->goal > kMaxTimerMinutes) {
                *error = "La duración tiene que ir de 1 a " + std::to_string(kMaxTimerMinutes) + " min";
                return false;
            }
            h->unit.clear();
            break;
        default:
            h->kind = Kind::kCheck;
            h->goal = 1;
            h->unit.clear();
            break;
    }
    if (h->remind == Remind::kEvery) {
        // «cada X horas» is gone (0.6.2): what repeats is an amount, spread over the same times; a
        // yes / no or a duration keeps one notice, at its first time
        h->remind = h->kind == Kind::kAmount && h->until > h->minute ? Remind::kSpread : Remind::kOnce;
    }
    if (h->remind == Remind::kSpread && h->kind != Kind::kAmount) {
        h->remind = Remind::kOnce;  // spreading is for an amount
    }
    h->every_h = 0;
    switch (h->remind) {
        case Remind::kSpread:
            if (h->until <= h->minute || h->until >= 24 * 60) {
                *error = "La hora final tiene que ser después de la primera";
                return false;
            }
            break;
        case Remind::kNone:
            h->until = h->minute;
            break;
        default:
            h->remind = Remind::kOnce;
            h->until = h->minute;
            break;
    }
    return true;
}

bool CleanName(const std::string& in, std::string* out, std::string* error) {
    std::string s;
    bool space = false;
    for (char c : in) {
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            space = !s.empty();
            continue;
        }
        if (static_cast<unsigned char>(c) < 0x20) {
            continue;
        }
        if (space) {
            s += ' ';
            space = false;
        }
        s += c;
    }
    if (s.empty()) {
        *error = "Falta el nombre del hábito";
        return false;
    }
    if (s.size() > kMaxName) {
        *error = "El nombre es demasiado largo (" + std::to_string(kMaxName) + " caracteres como mucho)";
        return false;
    }
    *out = s;
    return true;
}

std::string Normalize(const std::string& text) {
    std::string out;
    auto put = [&out](char c) {
        if (c == ' ') {
            if (!out.empty() && out.back() != ' ') {
                out += ' ';
            }
        } else {
            out += c;
        }
    };
    for (size_t i = 0; i < text.size(); i++) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c < 0x80) {
            put(std::isalnum(c) ? static_cast<char>(std::tolower(c)) : ' ');
            continue;
        }
        if (c == 0xC3 && i + 1 < text.size()) {
            const unsigned char d = static_cast<unsigned char>(text[++i]) | 0x20;  // lower case
            const char plain = d == 0xA1 || d == 0xA0 || d == 0xA4 ? 'a'
                             : d == 0xA9 || d == 0xA8 || d == 0xAB ? 'e'
                             : d == 0xAD || d == 0xAC || d == 0xAF ? 'i'
                             : d == 0xB3 || d == 0xB2 || d == 0xB6 ? 'o'
                             : d == 0xBA || d == 0xB9 || d == 0xBC ? 'u'
                             : d == 0xB1                           ? 'n'
                             : d == 0xA7                           ? 'c'
                                                                   : ' ';
            put(plain);
            continue;
        }
        // any other multi-byte character: a separator
        while (i + 1 < text.size() && (static_cast<unsigned char>(text[i + 1]) & 0xC0) == 0x80) {
            i++;
        }
        put(' ');
    }
    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

int Match(const std::vector<Habit>& habits, const std::string& said) {
    const std::string s = Normalize(said);
    if (s.empty()) {
        return 0;
    }
    // 1. the same name
    for (const auto& h : habits) {
        if (Normalize(h.name) == s) {
            return h.id;
        }
    }
    // 2. the whole name inside what was said (the longest one wins), or what was said, without
    // the filler words, inside a name
    std::string core;
    for (const auto& w : Words(s)) {
        if (!Filler(w)) {
            core += (core.empty() ? "" : " ") + w;
        }
    }
    int best = 0;
    size_t best_len = 0;
    bool tie = false;
    for (const auto& h : habits) {
        const std::string n = Normalize(h.name);
        if (n.empty()) {
            continue;
        }
        const bool fits = (" " + s + " ").find(" " + n + " ") != std::string::npos ||
                          (!core.empty() && (" " + n + " ").find(" " + core + " ") != std::string::npos);
        if (!fits) {
            continue;
        }
        if (n.size() > best_len) {
            best = h.id;
            best_len = n.size();
            tie = false;
        } else if (n.size() == best_len) {
            tie = true;
        }
    }
    if (best != 0) {
        return tie ? -1 : best;
    }
    // 3. words in common ("meditación" ~ "meditar", "bebido agua" ~ "beber agua", "leído" ~ "leer")
    int best_hits = 0;
    best = 0;
    tie = false;
    for (const auto& h : habits) {
        int hits = 0;
        for (const auto& hw : Words(Normalize(h.name))) {
            if (hw.size() < 3 || Filler(hw)) {
                continue;
            }
            for (const auto& sw : Words(s)) {
                if (sw.size() >= 3 && !Filler(sw) && SameRoot(sw, hw)) {
                    hits++;
                    break;
                }
            }
        }
        if (hits > best_hits) {
            best_hits = hits;
            best = h.id;
            tie = false;
        } else if (hits > 0 && hits == best_hits) {
            tie = true;
        }
    }
    if (best == 0) {
        return 0;
    }
    return tie ? -1 : best;
}

// ---------------------------------------------------------------- by voice

bool ParseLooseTime(const std::string& text, int* minute) {
    if (ParseTime(text, minute)) {
        return true;
    }
    int h = -1, m = 0;
    size_t i = 0;
    while (i < text.size() && !std::isdigit(static_cast<unsigned char>(text[i]))) {
        i++;
    }
    if (i == text.size()) {
        return false;
    }
    h = std::atoi(text.c_str() + i);
    while (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i]))) {
        i++;
    }
    if (i + 1 < text.size() && (text[i] == ':' || text[i] == '.') && std::isdigit(static_cast<unsigned char>(text[i + 1]))) {
        m = std::atoi(text.c_str() + i + 1);
    }
    if (h < 0 || h > 23 || m < 0 || m > 59) {
        return false;
    }
    *minute = h * 60 + m;
    return true;
}

bool ParseRange(const std::string& text, int* from, int* until) {
    // the first two numbers (with their minutes), whatever joins them: "a", "-", "y", "hasta"
    std::vector<int> times;
    for (size_t i = 0; i < text.size() && times.size() < 2;) {
        if (!std::isdigit(static_cast<unsigned char>(text[i]))) {
            i++;
            continue;
        }
        size_t j = i;
        while (j < text.size() && std::isdigit(static_cast<unsigned char>(text[j]))) {
            j++;
        }
        if (j + 1 < text.size() && (text[j] == ':' || text[j] == '.') && std::isdigit(static_cast<unsigned char>(text[j + 1]))) {
            j++;
            while (j < text.size() && std::isdigit(static_cast<unsigned char>(text[j]))) {
                j++;
            }
        }
        int m = 0;
        if (!ParseLooseTime(text.substr(i, j - i), &m)) {
            return false;
        }
        times.push_back(m);
        i = j;
    }
    if (times.size() != 2 || times[1] <= times[0]) {
        return false;
    }
    *from = times[0];
    *until = times[1];
    return true;
}

bool FromVoice(const VoiceArgs& a, Habit* out, std::string* ask) {
    Habit h;
    h.name = a.name;
    const std::string kind = Normalize(a.kind);
    const std::string remind = Normalize(a.remind);
    if (kind.find("dura") != std::string::npos || kind.find("tiempo") != std::string::npos ||
        kind.find("minut") != std::string::npos) {
        h.kind = Kind::kTimer;
    } else if (kind.find("cant") != std::string::npos || !a.unit.empty() || (a.goal > 1 && kind.empty())) {
        h.kind = Kind::kAmount;
    } else {
        h.kind = Kind::kCheck;
    }
    if (h.kind != Kind::kCheck && a.goal <= 0) {
        *ask = h.kind == Kind::kTimer
                   ? "Falta cuántos minutos dura. Pregúntaselo al usuario y vuelve a llamar."
                   : "Falta la cantidad al día (por ejemplo 8 vasos). Pregúntasela al usuario y vuelve a llamar.";
        return false;
    }
    h.goal = h.kind == Kind::kCheck ? 1 : a.goal;
    h.unit = h.kind == Kind::kAmount ? a.unit : "";
    // the notices: none, spread (an amount, by default), or one time
    if (remind.find("ningun") != std::string::npos || remind.find("sin") != std::string::npos) {
        h.remind = Remind::kNone;
    } else if (h.kind == Kind::kAmount && remind.find("hora") == std::string::npos) {
        h.remind = Remind::kSpread;
    } else {
        h.remind = Remind::kOnce;
    }
    if (h.remind == Remind::kSpread) {
        int from = 0, until = 0;
        const bool range = ParseRange(a.time + " a " + a.until, &from, &until) || ParseRange(a.time, &from, &until);
        if (!range) {
            *ask = "Falta entre qué horas repartir los avisos (por ejemplo de 9:00 a 21:00). Pregúntaselo al usuario "
                   "(o si lo quiere sin aviso) y vuelve a llamar con time y until.";
            return false;
        }
        h.minute = from;
        h.until = until;
    } else if (h.remind == Remind::kOnce) {
        if (!ParseLooseTime(a.time, &h.minute)) {
            *ask = "Falta la hora del aviso. Pregúntale al usuario a qué hora quiere el aviso (o si lo quiere sin "
                   "aviso) y vuelve a llamar.";
            return false;
        }
    }
    if (!a.days.empty() && !ParseDays(a.days, &h.days)) {
        *ask = "No entiendo los días. Pregúntale qué días de la semana.";
        return false;
    }
    std::string error;
    if (!Validate(&h, &error)) {
        *ask = error + ". Pregúntale al usuario y vuelve a llamar.";
        return false;
    }
    *out = h;
    return true;
}

// ---------------------------------------------------------------- texts

std::string StreakText(int streak) {
    return std::to_string(streak) + (streak == 1 ? " día" : " días");
}

std::string TodaySentence(const std::vector<Habit>& habits, const State& s, int minute) {
    (void)minute;
    if (habits.empty()) {
        return "No tienes ningún hábito. Se crean en el portal de Latiddo, en la página Hábitos, o pidiéndomelo.";
    }
    const std::vector<const Habit*> today = Today(habits, s.day);
    // the streak always, inside the same sentence, so the voice says it too
    const std::string streak = Streak(s) > 0       ? ", y llevas una racha de " + StreakText(Streak(s)) + "."
                               : !s.skipped.empty() ? ", y hoy la racha vuelve a 0."
                                                    : ", y aún no llevas racha.";
    if (today.empty()) {
        return "Hoy no te toca ningún hábito" + streak;
    }
    std::vector<std::string> left, skipped;
    for (const Habit* h : today) {
        if (IsDone(*h, s)) {
            continue;
        }
        if (Skipped(s, h->id)) {
            skipped.push_back(h->name);
            continue;
        }
        std::string item = h->name;
        if (h->kind == Kind::kAmount) {
            item += " (" + std::to_string(Amount(s, h->id)) + " de " + std::to_string(Goal(*h)) + ")";
        } else if (h->kind == Kind::kTimer) {
            item += " (" + std::to_string(h->goal) + " min)";
        }
        if (h->remind == Remind::kOnce) {
            item += " a las " + TimeText(h->minute);
        }
        left.push_back(item);
    }
    const std::string of = std::to_string(today.size());
    // «hoy no»: said too («Hoy no: Meditar»)
    const std::string no = skipped.empty() ? "" : ". Hoy no: " + Join(skipped);
    if (left.empty() && skipped.empty()) {
        return "Ya has hecho todos los hábitos de hoy (" + of + " de " + of + ")" + streak;
    }
    if (left.empty()) {
        const int done = static_cast<int>(today.size() - skipped.size());
        return "Hoy no te queda ninguno por hacer (hechos " + std::to_string(done) + " de " + of + ")" + no + streak;
    }
    if (left.size() == 1) {
        return "Hoy te queda 1 hábito de " + of + ": " + left[0] + no + streak;
    }
    return "Hoy te quedan " + std::to_string(left.size()) + " hábitos de " + of + ": " + Join(left) + no + streak;
}

std::string LeftText(const std::vector<Habit>& habits, const State& s) {
    const int due = DueCount(habits, s.day);
    if (due == 0) {
        return "";
    }
    const int skipped = SkippedCount(habits, s);
    const int left = due - DoneCount(habits, s) - skipped;
    if (left <= 0) {
        return skipped > 0 ? "Hoy no: " + std::to_string(skipped) : "¡Todo hecho!";
    }
    return left == 1 ? "Te queda 1" : "Te quedan " + std::to_string(left);
}

// ---------------------------------------------------------------- storage

std::string Serialize(const std::vector<Habit>& habits, const State& s, int next_id) {
    std::string out = "{\"n\":" + std::to_string(next_id) + ",\"h\":[";
    for (size_t i = 0; i < habits.size(); i++) {
        const Habit& h = habits[i];
        out += (i > 0 ? ",[" : "[") + std::to_string(h.id) + ",\"";
        Escape(h.name, &out);
        out += "\"," + std::to_string(h.days) + "," + std::to_string(h.minute) + "," +
               std::to_string(static_cast<int>(h.kind)) + "," + std::to_string(h.goal) + ",\"";
        Escape(h.unit, &out);
        out += "\"," + std::to_string(h.every_h) + "," + std::to_string(h.until) + "," +
               std::to_string(static_cast<int>(h.remind)) + "]";
    }
    out += "],\"d\":" + std::to_string(s.day) + ",\"x\":[";
    for (size_t i = 0; i < s.progress.size(); i++) {
        out += (i > 0 ? ",[" : "[") + std::to_string(s.progress[i].first) + "," +
               std::to_string(s.progress[i].second) + "]";
    }
    out += "],\"s\":" + std::to_string(s.streak) + ",\"c\":" + (s.counted ? "1" : "0") + ",\"k\":[";
    for (size_t i = 0; i < s.skipped.size(); i++) {
        out += (i > 0 ? "," : "") + std::to_string(s.skipped[i]);
    }
    out += "]}";
    return out;
}

bool Deserialize(const std::string& json, std::vector<Habit>* habits, State* s, int* next_id) {
    latiddo_json::Value v;
    if (!latiddo_json::Parse(json, &v) || !v.IsObject()) {
        return false;
    }
    std::vector<Habit> hs;
    State st;
    double n = 1;
    v.Number("n", &n);
    const latiddo_json::Value* list = v.Get("h");
    if (list != nullptr && list->IsArray()) {
        for (const auto& item : list->array) {
            if (!item.IsArray() || item.array.size() < 4 || !item.array[0].IsNumber() || !item.array[1].IsString() ||
                !item.array[2].IsNumber() || !item.array[3].IsNumber()) {
                continue;
            }
            Habit h;
            h.id = static_cast<int>(item.array[0].number);
            h.name = item.array[1].string;
            h.days = static_cast<int>(item.array[2].number) & kAllDays;
            h.minute = static_cast<int>(item.array[3].number);
            const auto& a = item.array;
            if (a.size() >= 9 && a[4].IsNumber() && a[5].IsNumber() && a[6].IsString() && a[7].IsNumber() &&
                a[8].IsNumber()) {
                const int kind = static_cast<int>(a[4].number);
                h.kind = kind == 1 ? Kind::kAmount : kind == 2 ? Kind::kTimer : Kind::kCheck;
                h.goal = static_cast<int>(a[5].number);
                h.unit = a[6].string;
                h.every_h = static_cast<int>(a[7].number);
                h.until = static_cast<int>(a[8].number);
                if (a.size() >= 10 && a[9].IsNumber()) {
                    const int r = static_cast<int>(a[9].number);
                    h.remind = r == 1 ? Remind::kEvery : r == 2 ? Remind::kSpread : r == 3 ? Remind::kNone : Remind::kOnce;
                } else {
                    h.remind = h.every_h > 0 ? Remind::kEvery : Remind::kOnce;  // 0.6.1
                }
            } else {
                h.until = h.minute;  // 0.6.0: yes / no, one notice
            }
            std::string error;
            if (h.id <= 0 || static_cast<int>(hs.size()) >= kMaxHabits || !Validate(&h, &error)) {
                continue;
            }
            hs.push_back(h);
        }
    }
    double d = -1, streak = 0, counted = 0;
    v.Number("d", &d);
    v.Number("s", &streak);
    v.Number("c", &counted);
    st.day = static_cast<int>(d);
    st.streak = streak > 0 ? static_cast<int>(streak) : 0;
    st.counted = counted != 0;
    const latiddo_json::Value* done = v.Get("x");
    if (done != nullptr && done->IsArray()) {
        for (const auto& item : done->array) {
            if (item.IsNumber()) {
                // 0.6.0: the ids done (all yes / no then)
                st.progress.push_back({static_cast<int>(item.number), 1});
            } else if (item.IsArray() && item.array.size() >= 2 && item.array[0].IsNumber() &&
                       item.array[1].IsNumber() && item.array[1].number > 0) {
                st.progress.push_back({static_cast<int>(item.array[0].number), static_cast<int>(item.array[1].number)});
            }
        }
    }
    const latiddo_json::Value* skipped = v.Get("k");
    if (skipped != nullptr && skipped->IsArray()) {
        for (const auto& item : skipped->array) {
            if (item.IsNumber()) {
                st.skipped.push_back(static_cast<int>(item.number));
            }
        }
    }
    int next = static_cast<int>(n);
    for (const auto& h : hs) {
        next = std::max(next, h.id + 1);
    }
    *habits = hs;
    *s = st;
    *next_id = next;
    return true;
}

}  // namespace latiddo_habits_rules
