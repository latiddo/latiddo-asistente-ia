#include "latiddo_alarm_rules.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "latiddo_habits_rules.h"

namespace latiddo_alarm_rules {

namespace habits = latiddo_habits_rules;

namespace {

std::string Trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\n' || s[a] == '\r')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\n' || s[b - 1] == '\r')) b--;
    return s.substr(a, b - a);
}

void Sort(std::vector<Alarm>* alarms) {
    std::sort(alarms->begin(), alarms->end(), [](const Alarm& a, const Alarm& b) { return a.minute < b.minute; });
}

int Find(const std::vector<Alarm>& alarms, int minute) {
    for (size_t i = 0; i < alarms.size(); i++) {
        if (alarms[i].minute == minute) return static_cast<int>(i);
    }
    return -1;
}

std::string One(const Alarm& a) {
    return habits::TimeText(a.minute) + " " + habits::DaysText(a.days);
}

bool ParseTime(const std::string& text, int* minute) {
    const std::string t = Trim(text);
    return !t.empty() && habits::ParseLooseTime(t, minute);
}

constexpr const char* kTimeHelp = "No entiendo la hora: dámela como HH:MM, por ejemplo 07:00 o 19:30.";

}  // namespace

bool Set(std::vector<Alarm>* alarms, const std::string& time, const std::string& days, std::string* answer) {
    int minute = 0;
    if (!ParseTime(time, &minute)) {
        *answer = kTimeHelp;
        return false;
    }
    int mask = kAllDays;
    if (!Trim(days).empty() && !habits::ParseDays(days, &mask)) {
        *answer = "No entiendo los días: di «todos los días», «de lunes a viernes», «sábados y domingos» o los "
                  "días («lunes y miércoles»).";
        return false;
    }
    const std::string when = habits::TimeText(minute);
    const int i = Find(*alarms, minute);
    if (i >= 0) {
        Alarm& a = (*alarms)[i];
        if (a.days == mask) {
            *answer = "Ya tenías la alarma de las " + when + ", " + habits::DaysText(mask) + ".";
            return true;  // nothing changes, but nothing is wrong
        }
        a.days = mask;
        *answer = "La alarma de las " + when + " suena ahora " + habits::DaysText(mask) + ".";
        return true;
    }
    if (static_cast<int>(alarms->size()) >= kMaxAlarms) {
        *answer = "Ya hay " + std::to_string(kMaxAlarms) + " alarmas, el máximo: quita una antes.";
        return false;
    }
    Alarm a;
    a.minute = minute;
    a.days = mask;
    alarms->push_back(a);
    Sort(alarms);
    *answer = "Alarma puesta a las " + when + ", " + habits::DaysText(mask) + ".";
    return true;
}

bool Delete(std::vector<Alarm>* alarms, const std::string& time, std::string* answer) {
    if (alarms->empty()) {
        *answer = "No hay ninguna alarma.";
        return false;
    }
    const std::string norm = habits::Normalize(time);
    if (norm.find("todas") != std::string::npos || norm.find("todo") != std::string::npos) {
        const size_t n = alarms->size();
        alarms->clear();
        *answer = n == 1 ? "Quitada la única alarma." : "Quitadas las " + std::to_string(n) + " alarmas.";
        return true;
    }
    int minute = 0;
    if (!ParseTime(time, &minute)) {
        *answer = kTimeHelp;
        return false;
    }
    const int i = Find(*alarms, minute);
    if (i < 0) {
        *answer = "No hay ninguna alarma a las " + habits::TimeText(minute) + ". " + ListText(*alarms);
        return false;
    }
    alarms->erase(alarms->begin() + i);
    *answer = "Quitada la alarma de las " + habits::TimeText(minute) + ".";
    return true;
}

std::string ListText(const std::vector<Alarm>& alarms) {
    if (alarms.empty()) return "";
    std::string out = alarms.size() == 1 ? "Alarma: " : "Alarmas: ";
    for (size_t i = 0; i < alarms.size(); i++) {
        out += (i ? "; " : "") + One(alarms[i]);
    }
    return out + ".";
}

int Due(const std::vector<Alarm>& alarms, int day, int minute) {
    const int bit = 1 << habits::Weekday(day);
    for (size_t i = 0; i < alarms.size(); i++) {
        const Alarm& a = alarms[i];
        if ((a.days & bit) && a.rang_day != day && minute >= a.minute && minute <= a.minute + kLateMinutes) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int Volume(int64_t ringing_ms) {
    if (ringing_ms <= 0) return kStartVolume;
    const int64_t ramp = static_cast<int64_t>(kRampSeconds) * 1000;
    if (ringing_ms >= ramp) return kEndVolume;
    return kStartVolume + static_cast<int>((kEndVolume - kStartVolume) * ringing_ms / ramp);
}

std::string Serialize(const std::vector<Alarm>& alarms) {
    std::string out;
    for (const auto& a : alarms) {
        out += (out.empty() ? "" : ",") + std::to_string(a.minute) + ":" + std::to_string(a.days & kAllDays);
    }
    return out;
}

bool Deserialize(const std::string& text, std::vector<Alarm>* out) {
    std::vector<Alarm> alarms;
    if (!text.empty() && text.back() == ',') {
        return false;
    }
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find(',', at);
        if (end == std::string::npos) end = text.size();
        const std::string part = text.substr(at, end - at);
        int minute = -1, days = -1, used = 0;
        if (std::sscanf(part.c_str(), "%d:%d%n", &minute, &days, &used) != 2 || used != static_cast<int>(part.size()) ||
            minute < 0 || minute >= 24 * 60 || days <= 0 || days > kAllDays || Find(alarms, minute) >= 0 ||
            static_cast<int>(alarms.size()) >= kMaxAlarms) {
            return false;
        }
        Alarm a;
        a.minute = minute;
        a.days = days;
        alarms.push_back(a);
        at = end + 1;
    }
    Sort(&alarms);
    *out = alarms;
    return true;
}

std::string RingTitle() {
    return "Alarma";
}

std::string RingMessage(int minute) {
    return habits::TimeText(minute) + "\nClic: " + std::to_string(kSnoozeMinutes) + " min más · Doble: parar";
}

std::string SnoozedText(int minute) {
    return "Alarma: otra vez a las " + habits::TimeText(minute % (24 * 60));
}

std::string MissedMessage(int minute) {
    return "Alarma de las " + habits::TimeText(minute) + " sin parar";
}

}  // namespace latiddo_alarm_rules
