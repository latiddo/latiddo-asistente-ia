// Unit tests of latiddo_alarm_rules (the alarms, 0.6.27: setting and deleting them by voice, when they ring,
// the crescendo, what is saved and every text), on the PC:
//   g++ -std=c++20 -Wall -Wextra -I.. alarm_test.cc ../latiddo_alarm_rules.cc ../latiddo_habits_rules.cc ../latiddo_json.cc -o alarm_test
#include <cstdio>
#include <string>

#include "latiddo_alarm_rules.h"
#include "latiddo_habits_rules.h"

using namespace latiddo_alarm_rules;

namespace {

int checks = 0;
int failures = 0;

void Check(const char* what, bool ok) {
    checks++;
    if (!ok) failures++;
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

void Same(const char* what, const std::string& got, const std::string& want) {
    const bool ok = got == want;
    Check(what, ok);
    if (!ok) printf("      got  «%s»\n      want «%s»\n", got.c_str(), want.c_str());
}

bool Has(const std::string& s, const std::string& part) {
    return s.find(part) != std::string::npos;
}

std::string SetText(std::vector<Alarm>* alarms, const std::string& time, const std::string& days) {
    std::string answer;
    const bool ok = Set(alarms, time, days, &answer);
    return (ok ? "" : "NO: ") + answer;
}

std::string DeleteText(std::vector<Alarm>* alarms, const std::string& time) {
    std::string answer;
    const bool ok = Delete(alarms, time, &answer);
    return (ok ? "" : "NO: ") + answer;
}

}  // namespace

int main() {
    namespace habits = latiddo_habits_rules;

    printf("-- setting them\n");
    std::vector<Alarm> a;
    Same("every day (nothing said)", SetText(&a, "07:00", ""), "Alarma puesta a las 07:00, todos los días.");
    Same("weekdays", SetText(&a, "6:30", "de lunes a viernes"), "Alarma puesta a las 06:30, de lunes a viernes.");
    Same("«todos los días»", SetText(&a, "22:15", "todos los días"), "Alarma puesta a las 22:15, todos los días.");
    Check("kept by time", a.size() == 3 && a[0].minute == 390 && a[1].minute == 420 && a[2].minute == 1335);
    Same("the same time: its days change", SetText(&a, "7:00", "sábados y domingos"),
         "La alarma de las 07:00 suena ahora sábados y domingos.");
    Check("still three", a.size() == 3 && a[1].days == 0x60);
    Same("the same again: nothing changes", SetText(&a, "07:00", "fin de semana"),
         "Ya tenías la alarma de las 07:00, sábados y domingos.");
    Same("some days", SetText(&a, "8", "lunes y miércoles"), "Alarma puesta a las 08:00, lun y mié.");
    Check("a bad time", Has(SetText(&a, "las siete", ""), "NO: No entiendo la hora") && Has(SetText(&a, "25:00", ""), "NO:") &&
                            Has(SetText(&a, "", ""), "NO:") && Has(SetText(&a, "7:75", ""), "NO:"));
    Check("bad days", Has(SetText(&a, "9:00", "a veces"), "NO: No entiendo los días"));
    for (int h = 10; h < 14; h++) SetText(&a, std::to_string(h) + ":00", "");
    Check("eight at most", a.size() == 8);
    Same("the ninth: no", SetText(&a, "15:00", ""), "NO: Ya hay 8 alarmas, el máximo: quita una antes.");
    Same("but changing one still works", SetText(&a, "10:00", "laborables"), "La alarma de las 10:00 suena ahora de lunes a viernes.");

    printf("\n-- the list (self.timer.list)\n");
    std::vector<Alarm> two;
    SetText(&two, "07:00", "");
    SetText(&two, "06:30", "laborables");
    Same("two", ListText(two), "Alarmas: 06:30 de lunes a viernes; 07:00 todos los días.");
    std::vector<Alarm> one(two.begin() + 1, two.end());
    Same("one", ListText(one), "Alarma: 07:00 todos los días.");
    Same("none", ListText({}), "");

    printf("\n-- deleting them\n");
    Same("by its time", DeleteText(&two, "7:00"), "Quitada la alarma de las 07:00.");
    Same("one that is not there", DeleteText(&two, "08:00"),
         "NO: No hay ninguna alarma a las 08:00. Alarma: 06:30 de lunes a viernes.");
    Check("a bad time", Has(DeleteText(&two, "pronto"), "NO: No entiendo la hora"));
    Same("the last one", DeleteText(&two, "6:30"), "Quitada la alarma de las 06:30.");
    Same("none left", DeleteText(&two, "6:30"), "NO: No hay ninguna alarma.");
    Same("all of them", DeleteText(&a, "todas"), "Quitadas las 8 alarmas.");
    Check("gone", a.empty());
    std::vector<Alarm> single;
    SetText(&single, "7:00", "");
    Same("all: only one", DeleteText(&single, "todas"), "Quitada la única alarma.");

    printf("\n-- when they ring\n");
    {
        const int thu = habits::DayNumber(2026, 12, 10);  // a Thursday
        const int sat = habits::DayNumber(2026, 12, 12);
        Check("the days are right", habits::Weekday(thu) == 3 && habits::Weekday(sat) == 5);
        std::vector<Alarm> r;
        SetText(&r, "07:00", "laborables");
        SetText(&r, "09:30", "fin de semana");
        Check("at its minute", Due(r, thu, 420) == 0);
        Check("not before", Due(r, thu, 419) == -1);
        Check("a little late (busy, no clock yet)", Due(r, thu, 420 + kLateMinutes) == 0);
        Check("too late", Due(r, thu, 420 + kLateMinutes + 1) == -1);
        Check("not on its days", Due(r, sat, 420) == -1 && Due(r, thu, 570) == -1);
        Check("the weekend one", Due(r, sat, 570) == 1);
        r[0].rang_day = thu;
        Check("once a day", Due(r, thu, 421) == -1);
        Check("again the next day", Due(r, thu + 1, 420) == 0);
        std::vector<Alarm> midnight;
        SetText(&midnight, "0:00", "");
        Check("at midnight", Due(midnight, thu, 0) == 0 && Due(midnight, thu, 2) == 0 && Due(midnight, thu, 1439) == -1);
    }

    printf("\n-- the crescendo\n");
    Check("starts soft", Volume(0) == kStartVolume && kStartVolume == 20);
    Check("half way", Volume(30000) == 60);
    Check("full at a minute", Volume(60000) == 100 && Volume(600000) == 100);
    Check("never down", Volume(15000) < Volume(16000) && Volume(-5) == 20);
    Check("a beep every 3 s, 15 min untouched, +5 min", kBeepEverySeconds == 3 && kRingMinutes == 15 && kSnoozeMinutes == 5);

    printf("\n-- what is saved\n");
    {
        std::vector<Alarm> s;
        SetText(&s, "07:00", "");
        SetText(&s, "06:30", "laborables");
        s[0].rang_day = 123;
        Same("saved", Serialize(s), "390:31,420:127");
        std::vector<Alarm> back;
        Check("read back", Deserialize("420:127,390:31", &back) && back.size() == 2 && back[0].minute == 390 &&
                               back[0].days == 31 && back[1].minute == 420 && back[0].rang_day == -1);
        Check("nothing saved", Deserialize("", &back) && back.empty());
        Check("junk: refused", !Deserialize("420", &back) && !Deserialize("420:0", &back) && !Deserialize("1440:1", &back) &&
                                   !Deserialize("420:128", &back) && !Deserialize("420:1,420:2", &back) &&
                                   !Deserialize("a:1", &back) && !Deserialize("420:1,", &back) && !Deserialize("-1:1", &back));
        Check("nine: refused", !Deserialize("1:1,2:1,3:1,4:1,5:1,6:1,7:1,8:1,9:1", &back));
    }

    printf("\n-- the screen\n");
    Same("title", RingTitle(), "Alarma");
    Same("ringing", RingMessage(420), "07:00\nClic: 5 min más · Doble: parar");
    Same("snoozed", SnoozedText(425), "Alarma: otra vez a las 07:05");
    Same("snoozed past midnight", SnoozedText(1440 + 2), "Alarma: otra vez a las 00:02");
    Same("untouched", MissedMessage(420), "Alarma de las 07:00 sin parar");

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
