// Unit tests of latiddo_habits_rules (habits: kinds, notices, today, the streak, names, storage), on the PC:
//   g++ -std=c++20 -Wall -Wextra -I.. habits_test.cc ../latiddo_habits_rules.cc ../latiddo_json.cc -o habits_test
#include <cstdio>
#include <string>
#include <vector>

#include "latiddo_habits_rules.h"

using namespace latiddo_habits_rules;

namespace {

int checks = 0;
int failures = 0;

void Check(const char* what, bool ok) {
    checks++;
    if (!ok) failures++;
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

Habit H(int id, const char* name, int days, const char* time) {
    Habit h;
    h.id = id;
    h.name = name;
    h.days = days;
    ParseTime(time, &h.minute);
    h.until = h.minute;
    return h;
}

// An amount with its notices spread from `from` to `until` (the `every` argument is ignored: what
// repeats is the amount)
Habit Amount(int id, const char* name, int goal, const char* unit, const char* from, int every, const char* until) {
    (void)every;
    Habit h = H(id, name, kAllDays, from);
    h.kind = Kind::kAmount;
    h.goal = goal;
    h.unit = unit;
    h.remind = Remind::kSpread;
    ParseTime(until, &h.until);
    return h;
}

Habit Spread(int id, const char* name, int goal, const char* from, const char* until) {
    return Amount(id, name, goal, "vasos", from, 0, until);
}

Habit Timer(int id, const char* name, int minutes, const char* time) {
    Habit h = H(id, name, kAllDays, time);
    h.kind = Kind::kTimer;
    h.goal = minutes;
    return h;
}

}  // namespace

int main() {
    // ---- days
    const int mon = DayNumber(2026, 11, 23);  // Monday 23-11-2026
    Check("23-11-2026 is a Monday", Weekday(mon) == 0);
    Check("22-11-2026 is a Sunday", Weekday(mon - 1) == 6);
    Check("1970-01-01 is day 0, a Thursday", DayNumber(1970, 1, 1) == 0 && Weekday(0) == 3);
    {
        int y, m, d;
        DateOf(DayNumber(2028, 2, 29), &y, &m, &d);
        Check("DateOf(DayNumber) round trip on a leap day", y == 2028 && m == 2 && d == 29);
    }
    int minute = -1;
    Check("ParseTime 21:05", ParseTime("21:05", &minute) && minute == 21 * 60 + 5);
    Check("ParseTime refuses 24:00, 9:60, text", !ParseTime("24:00", &minute) && !ParseTime("9:60", &minute) &&
                                                     !ParseTime("nueve", &minute) && !ParseTime("9:00x", &minute));
    Check("TimeText", TimeText(9 * 60 + 5) == "09:05");
    Check("DaysText every day / weekdays / weekend / list", DaysText(kAllDays) == "todos los días" &&
                                                                DaysText(0x1F) == "de lunes a viernes" &&
                                                                DaysText(0x60) == "sábados y domingos" &&
                                                                DaysText(1 | 4 | 16) == "lun, mié y vie");
    int days = 0;
    Check("ParseDays todos los días", ParseDays("todos los días", &days) && days == kAllDays);
    Check("ParseDays laborables", ParseDays("los laborables", &days) && days == 0x1F);
    Check("ParseDays fin de semana", ParseDays("el fin de semana", &days) && days == 0x60);
    Check("ParseDays lunes, miércoles y viernes", ParseDays("lunes, miércoles y viernes", &days) && days == (1 | 4 | 16));
    Check("ParseDays sábado", ParseDays("sábado", &days) && days == 32);
    Check("ParseDays nothing", !ParseDays("nunca jamás", &days));

    // ---- kinds, notices and texts
    const Habit water = Amount(2, "Beber agua", 8, "vasos", "09:00", 2, "21:00");
    const Habit read = Timer(3, "Leer", 20, "22:00");
    const Habit meditate = H(1, "Meditar", kAllDays, "08:00");
    Check("8 glasses spread from 09:00 to 21:00: 8 notices", Times(water).size() == 8 && Times(water).front() == 9 * 60 &&
                                                                Times(water).back() == 19 * 60 + 30);
    Check("one notice", Times(meditate) == std::vector<int>{8 * 60});
    Check("ScheduleText", ScheduleText(water) == "8 avisos de 09:00 a 21:00, uno cada 1 h 30" &&
                              ScheduleText(meditate) == "a las 08:00");
    Check("GoalText", GoalText(water) == "8 vasos" && GoalText(read) == "20 min" && GoalText(meditate).empty());
    {
        const Habit sp = Spread(9, "Beber agua", 8, "09:00", "21:00");
        const std::vector<int> t = Times(sp);
        Check("spread: 8 glasses from 09:00 to 21:00, one every 1 h 30 (09:00 ... 19:30)",
              t.size() == 8 && t.front() == 9 * 60 && t[1] == 10 * 60 + 30 && t.back() == 19 * 60 + 30);
        Check("spread: the texts", SpreadText(sp) == "1 h 30" &&
                                       ScheduleText(sp) == "8 avisos de 09:00 a 21:00, uno cada 1 h 30");
        Habit sp3 = Spread(9, "Fruta", 3, "10:00", "19:00");
        Check("spread: 3 from 10:00 to 19:00, one every 3 h", SpreadText(sp3) == "3 h" && Times(sp3).back() == 16 * 60);
        Habit none = H(9, "Leer", kAllDays, "22:00");
        none.remind = Remind::kNone;
        std::string error;
        Check("no notice: no times, «sin aviso»", Validate(&none, &error) && Times(none).empty() &&
                                                    ScheduleText(none) == "sin aviso");
        Habit wrong = H(9, "Meditar", kAllDays, "08:00");
        wrong.remind = Remind::kSpread;
        Check("spread is only for an amount", Validate(&wrong, &error) && wrong.remind == Remind::kOnce);
        // spread notices ring only while the amount is behind
        std::vector<Habit> one = {sp};
        State st;
        Roll(one, DayNumber(2026, 11, 23), &st);
        Check("spread: the first notice at 09:00", Due(one, st, 8 * 60 + 59, 9 * 60) == std::vector<int>{9});
        Add(one, &st, 9, 3);  // 3 glasses by 10:30
        Check("spread: ahead (3 by the 2nd notice): no notice at 10:30", Due(one, st, 10 * 60 + 29, 10 * 60 + 30).empty());
        Check("spread: the 4th notice (13:30) rings again (3 done)", Due(one, st, 13 * 60 + 29, 13 * 60 + 30) == std::vector<int>{9});
        // a no-notice habit still counts for the day
        std::vector<Habit> two = {sp, none};
        Check("a habit with no notice is still due today", DueCount(two, st.day) == 2);
    }

    // ---- «En 15 min» (0.6.13): back at the soonest of +15, the next notice and the end, never later
    {
        // A real-use test: 3 glasses from 12:52 to 13:02 = notices at 12:52, 12:55, 12:58
        const Habit w3 = Spread(9, "Agua", 3, "12:52", "13:02");
        std::vector<Habit> one = {w3};
        State st;
        Roll(one, DayNumber(2026, 11, 26), &st);
        int at = 0;
        Check("snooze: the 3 notices at 12:52, 12:55, 12:58", Times(w3) == std::vector<int>({772, 775, 778}));
        Add(one, &st, 9, 1);  // notice 1: one click
        Check("snooze at 12:55 (1/3): into the next notice, 12:58",
              SnoozeTo(w3, st, 775, 15, &at) == Snooze::kNext && at == 778);
        Check("snooze: the 12:58 notice still rings (1/3)", Due(one, st, 777, 778) == std::vector<int>{9});
        Check("snooze at 12:58: at the end, 13:02, not 13:13", SnoozeTo(w3, st, 778, 15, &at) == Snooze::kAt && at == 782);
        Check("snooze at 13:02 (the end): no more today", SnoozeTo(w3, st, 782, 15, &at) == Snooze::kNone);
        Check("snooze after the end (a notice shown late): no more today", SnoozeTo(w3, st, 790, 15, &at) == Snooze::kNone);
        Check("no notice after the end of the window", Due(one, st, 778, 24 * 60 - 1).empty());
        // ahead of the amount: the next notice that would ring is skipped over
        Add(one, &st, 9, 1);  // 2/3: the 12:58 notice (the 3rd) still rings, 2 <= 2
        Check("snooze at 12:55 with 2/3: still into 12:58", SnoozeTo(w3, st, 775, 15, &at) == Snooze::kNext && at == 778);

        // 8 glasses from 09:00 to 21:00 (one every 1 h 30): +15 min as before
        const Habit w8 = Spread(8, "Agua", 8, "09:00", "21:00");
        std::vector<Habit> eight = {w8};
        State s8;
        Roll(eight, DayNumber(2026, 11, 26), &s8);
        Check("snooze at 09:00 (8 glasses, 1 h 30 apart): back at 09:15",
              SnoozeTo(w8, s8, 540, 15, &at) == Snooze::kAt && at == 555);
        Check("snooze at 10:20 (a late notice): into the 10:30 one",
              SnoozeTo(w8, s8, 620, 15, &at) == Snooze::kNext && at == 630);
        Check("snooze at 10:15 exactly 15 min before the next: into it (one notice)",
              SnoozeTo(w8, s8, 615, 15, &at) == Snooze::kNext && at == 630);
        Check("snooze at 19:30 (the last): back at 19:45", SnoozeTo(w8, s8, 1170, 15, &at) == Snooze::kAt && at == 1185);
        Check("snooze at 20:50: at 21:00, the end", SnoozeTo(w8, s8, 1250, 15, &at) == Snooze::kAt && at == 1260);
        Add(eight, &s8, 8, 3);  // 3 by 10:00: the 10:30 notice (the 2nd) does not ring, the 12:00 one does not either
        Check("snooze at 10:20 with 3 done: the next that rings is 13:30, so back at 10:35",
              SnoozeTo(w8, s8, 620, 15, &at) == Snooze::kAt && at == 635);

        // one time: +15 min, never past 23:59
        const Habit med = H(1, "Meditar", kAllDays, "08:00");
        State s1;
        std::vector<Habit> m = {med};
        Roll(m, DayNumber(2026, 11, 26), &s1);
        Check("one time: snooze at 08:00, back at 08:15", SnoozeTo(med, s1, 480, 15, &at) == Snooze::kAt && at == 495);
        Check("one time: snooze at 23:50, back at 23:59", SnoozeTo(med, s1, 1430, 15, &at) == Snooze::kAt && at == 1439);
        Check("one time: snooze at 23:59, no more today", SnoozeTo(med, s1, 1439, 15, &at) == Snooze::kNone);
    }

    std::vector<Habit> hs = {meditate, water, read};
    State s;
    Roll(hs, mon, &s);
    Check("first day: nothing done, no streak", s.day == mon && s.progress.empty() && s.streak == 0);
    Check("Due at 08:00: Meditar", Due(hs, s, 7 * 60 + 59, 8 * 60) == std::vector<int>{1});
    Check("Due at 10:30: the water again (none done)", Due(hs, s, 10 * 60 + 29, 10 * 60 + 30) == std::vector<int>{2});
    Check("Due in (10:30, 11:59]: none", Due(hs, s, 10 * 60 + 30, 11 * 60 + 59).empty());
    Check("an amount: +1 three times", Add(hs, &s, 2, 1) && Add(hs, &s, 2, 1) && Add(hs, &s, 2, 1) &&
                                           ProgressText(water, s) == "3/8" && !IsDone(water, s));
    Check("an amount: clamped to the goal", Add(hs, &s, 2, 20) && ProgressText(water, s) == "8/8" && IsDone(water, s) &&
                                                !Add(hs, &s, 2, 1));
    Check("a complete amount rings no more", Due(hs, s, 13 * 60 + 29, 13 * 60 + 30).empty());
    Check("an amount: -1", Add(hs, &s, 2, -1) && ProgressText(water, s) == "7/8");
    Check("yes / no: marked", Mark(hs, &s, 1, true) && IsDone(meditate, s) && !Mark(hs, &s, 1, true));
    Check("unknown id: nothing", !Add(hs, &s, 9, 1) && !Mark(hs, &s, 9, true));
    Check("LeftText: 2 left", LeftText(hs, s) == "Te quedan 2");
    Add(hs, &s, 2, 1);
    Check("LeftText: 1 left", LeftText(hs, s) == "Te queda 1" && s.streak == 0);
    Check("a duration: done when its countdown ends", Add(hs, &s, 3, 1) && IsDone(read, s));
    Check("all complete: streak 1, ¡Todo hecho!", s.streak == 1 && s.counted && LeftText(hs, s) == "¡Todo hecho!");
    Check("next pending when all are done: none", NextPending(hs, s, 0) == nullptr);
    Add(hs, &s, 2, -1);
    Check("an amount back under its goal: today does not count", s.streak == 0 && !s.counted);
    Add(hs, &s, 2, 1);

    // ---- the streak over the days (only that day's habits, each with its goal)
    {
        std::vector<Habit> w = {H(1, "Leer", kAllDays, "22:00"), H(2, "Meditar", kAllDays, "08:00"),
                                H(3, "Gimnasio", 1 | 4 | 16, "19:00")};  // Mon, Wed, Fri
        State t;
        Roll(w, mon, &t);
        Mark(w, &t, 1, true);
        Mark(w, &t, 2, true);
        Mark(w, &t, 3, true);
        Check("Monday complete: streak 1", t.streak == 1);
        Roll(w, mon + 1, &t);
        Mark(w, &t, 1, true);
        Mark(w, &t, 2, true);
        Check("Tuesday complete with 2 (Gimnasio is not due): streak 2", t.streak == 2);
        Roll(w, mon + 2, &t);
        Mark(w, &t, 1, true);
        Mark(w, &t, 2, true);
        Check("Wednesday 2 of 3: streak still 2", t.streak == 2 && !t.counted);
        Roll(w, mon + 3, &t);
        Check("Wednesday ended incomplete: streak 0", t.streak == 0);

        std::vector<Habit> week = {H(1, "Correr", 0x1F, "07:00")};  // Monday to Friday
        State r;
        const int fri = mon + 4;
        Roll(week, fri, &r);
        Mark(week, &r, 1, true);
        Roll(week, fri + 3, &r);
        Check("the weekend (nothing due) does not break it", r.streak == 1);
        Roll(week, fri + 5, &r);
        Check("a skipped day with a habit due breaks it", r.streak == 0);
        r.streak = 3;
        Roll(week, fri, &r);
        Check("the clock going back: today again, streak kept", r.day == fri && r.streak == 3 && r.progress.empty());
    }
    {
        // An amount half done at midnight breaks the streak
        std::vector<Habit> a = {Amount(1, "Agua", 8, "vasos", "09:00", 2, "21:00")};
        State st;
        Roll(a, mon, &st);
        Add(a, &st, 1, 8);
        Check("8 of 8: streak 1", st.streak == 1);
        Roll(a, mon + 1, &st);
        Add(a, &st, 1, 5);
        Roll(a, mon + 2, &st);
        Check("5 of 8 yesterday: streak 0", st.streak == 0);
        // a goal lowered under what was done: clamped and complete
        Add(a, &st, 1, 6);
        a[0].goal = 4;
        Forget(a, &st, 1);
        Check("the goal lowered under the amount: complete", ProgressText(a[0], st) == "4/4" && st.counted);
    }

    // ---- checks
    {
        Habit v = Amount(5, "  Beber   agua ", 8, " vasos ", "09:00", 2, "21:00");
        std::string error;
        Check("Validate cleans the name and the unit", Validate(&v, &error) && v.name == "Beber agua" && v.unit == "vasos");
        Habit every = H(8, "Estirar", kAllDays, "10:00");
        every.remind = Remind::kEvery;
        every.every_h = 2;
        ParseTime("20:00", &every.until);
        Check("«cada X horas» (0.6.1) on a yes / no: one notice at its first time",
              Validate(&every, &error) && every.remind == Remind::kOnce && Times(every) == std::vector<int>{10 * 60} &&
                  every.every_h == 0);
        Habit bad = v;
        bad.goal = 0;
        Check("Validate refuses an amount of 0", !Validate(&bad, &error) && !error.empty());
        bad = v;
        bad.until = 8 * 60;
        Check("Validate refuses an end before the start", !Validate(&bad, &error));
        bad = v;
        bad.days = 0;
        Check("Validate refuses no day", !Validate(&bad, &error));
        Habit t = Timer(6, "Leer", 300, "22:00");
        Check("Validate refuses a duration over 240 min", !Validate(&t, &error));
        Habit c = H(7, "Meditar", kAllDays, "08:00");
        c.goal = 9;
        c.unit = "x";
        Check("Validate: yes / no has goal 1 and no unit", Validate(&c, &error) && c.goal == 1 && c.unit.empty());
    }

    // ---- names
    std::string name, error;
    Check("CleanName trims and collapses", CleanName("  beber   agua \n", &name, &error) && name == "beber agua");
    Check("CleanName refuses empty", !CleanName("   ", &name, &error) && !error.empty());
    Check("CleanName refuses too long", !CleanName(std::string(kMaxName + 1, 'a'), &name, &error));
    Check("Normalize: accents and case", Normalize("Meditación  ÑU, ¡Ya!") == "meditacion nu ya");
    std::vector<Habit> m = {H(1, "Meditar", kAllDays, "08:00"), H(2, "Leer", kAllDays, "22:00"),
                            H(3, "Leer la Biblia", kAllDays, "07:00"), H(4, "Beber agua", kAllDays, "10:00"),
                            H(5, "Estiramientos", kAllDays, "21:00")};
    Check("Match exact", Match(m, "leer") == 2);
    Check("Match the longest name inside the sentence", Match(m, "ya he hecho leer la biblia") == 3);
    Check("Match a name inside the sentence", Match(m, "ya he hecho meditar") == 1);
    Check("Match a word stem (meditación ~ meditar)", Match(m, "ya he hecho la meditación") == 1);
    Check("Match a word stem (estirado ~ estiramientos)", Match(m, "ya he estirado") == 5);
    Check("Match a participle (bebido agua ~ beber agua)", Match(m, "ya he bebido agua") == 4);
    Check("Match part of a name (agua)", Match(m, "el agua") == 4);
    Check("Match nothing", Match(m, "ya he sacado al perro") == 0);
    Check("Match empty", Match(m, "") == 0);
    std::vector<Habit> two = {H(1, "Leer novela", kAllDays, "08:00"), H(2, "Leer prensa", kAllDays, "09:00")};
    Check("Match ambiguous: -1", Match(two, "ya he hecho leer") == -1);
    Check("Match one of two by its other word", Match(two, "ya he leído la prensa") == 2);
    std::vector<Habit> one = {Timer(1, "Leer", 20, "22:00")};
    Check("Match an irregular participle (leído ~ leer)", Match(one, "ya he leído") == 1);

    // ---- by voice: «crea un hábito de beber agua, 8 vasos al día, de 9 a 21»
    {
        VoiceArgs v;
        v.name = "Beber agua";
        v.goal = 8;
        v.unit = "vasos";
        v.time = "09:00";
        v.until = "21:00";
        Habit got;
        std::string ask;
        Check("voice: 8 vasos de 9 a 21 -> an amount spread from 09:00 to 21:00",
              FromVoice(v, &got, &ask) && got.kind == Kind::kAmount && got.remind == Remind::kSpread &&
                  got.minute == 9 * 60 && got.until == 21 * 60 && got.goal == 8 &&
                  ScheduleText(got) == "8 avisos de 09:00 a 21:00, uno cada 1 h 30");
        v.kind = "cantidad";
        v.time = "9";
        v.until = "21 h";
        Check("voice: loose hours (9, 21 h)", FromVoice(v, &got, &ask) && got.minute == 540 && got.until == 1260);
        v.time = "de 9 a 21";
        v.until = "";
        Check("voice: the range inside time", FromVoice(v, &got, &ask) && got.minute == 540 && got.until == 1260);
        v.kind = "si_no";  // the model said yes / no, but there is a unit: an amount
        v.time = "09:00";
        v.until = "21:00";
        Check("voice: a unit makes it an amount", FromVoice(v, &got, &ask) && got.kind == Kind::kAmount &&
                                                       got.remind == Remind::kSpread);
        VoiceArgs half = v;
        half.until = "";
        Check("voice: no end of the range: ask", !FromVoice(half, &got, &ask) && ask.find("entre qué horas") != std::string::npos);
        VoiceArgs once = v;
        once.remind = "a una hora";
        once.until = "";
        Check("voice: «a una hora»: one notice", FromVoice(once, &got, &ask) && got.remind == Remind::kOnce && got.minute == 540);
        VoiceArgs none;
        none.name = "Beber agua";
        none.goal = 8;
        none.unit = "vasos";
        none.remind = "sin aviso";
        Check("voice: «sin aviso»: no time needed", FromVoice(none, &got, &ask) && got.remind == Remind::kNone);
        VoiceArgs med;
        med.name = "Meditar";
        Check("voice: yes / no without a time: ask", !FromVoice(med, &got, &ask) && ask.find("hora del aviso") != std::string::npos);
        med.time = "8:30";
        Check("voice: yes / no at 8:30", FromVoice(med, &got, &ask) && got.kind == Kind::kCheck && got.minute == 510);
        VoiceArgs read;
        read.name = "Leer";
        read.kind = "duracion";
        read.time = "22:00";
        Check("voice: a duration without minutes: ask", !FromVoice(read, &got, &ask) && ask.find("minutos") != std::string::npos);
        int from = 0, until = 0;
        Check("ParseRange: «entre las 9 y las 21:30»", ParseRange("entre las 9 y las 21:30", &from, &until) &&
                                                          from == 540 && until == 21 * 60 + 30);
        Check("ParseRange refuses an end before the start", !ParseRange("de 21 a 9", &from, &until));
    }

    // ---- texts
    {
        std::vector<Habit> t = {H(1, "Meditar", kAllDays, "08:00"), Amount(2, "Beber agua", 8, "vasos", "09:00", 2, "21:00"),
                                H(3, "Correr", 1, "19:00")};
        State st;
        Roll(t, mon + 1, &st);  // Tuesday: Meditar and the water
        Add(t, &st, 2, 3);
        Check("TodaySentence: two left, the amount with its progress, no streak yet",
              TodaySentence(t, st, 9 * 60) ==
                  "Hoy te quedan 2 hábitos de 2: Meditar a las 08:00 y Beber agua (3 de 8), y aún no llevas racha.");
        Mark(t, &st, 1, true);
        st.streak = 4;
        Check("TodaySentence: one left, with the streak",
              TodaySentence(t, st, 9 * 60) == "Hoy te queda 1 hábito de 2: Beber agua (3 de 8), y llevas una racha de 4 días.");
        Add(t, &st, 2, 5);
        Check("TodaySentence: all done", TodaySentence(t, st, 23 * 60) ==
                                             "Ya has hecho todos los hábitos de hoy (2 de 2), y llevas una racha de 5 días.");
        std::vector<Habit> sat = {H(1, "Correr", 1, "19:00")};
        State s2;
        Roll(sat, mon + 1, &s2);
        s2.streak = 1;
        Check("TodaySentence: nothing today, the streak still said",
              TodaySentence(sat, s2, 0) == "Hoy no te toca ningún hábito, y llevas una racha de 1 día." &&
                                                  LeftText(sat, s2).empty());
        Check("StreakText", StreakText(1) == "1 día" && StreakText(7) == "7 días");
    }

    // ---- «hoy no»
    {
        std::vector<Habit> t = {H(1, "Meditar", kAllDays, "08:00"), Amount(2, "Beber agua", 8, "vasos", "09:00", 2, "21:00")};
        State st;
        Roll(t, mon, &st);
        st.streak = 6;  // six complete days before today
        Check("Skip: a pending habit", Skip(t, &st, 1, true) && Skipped(st, 1) && !Skip(t, &st, 1, true));
        Check("Skip: no more notices for it today", Due(t, st, 0, 24 * 60 - 1) == std::vector<int>({2}));
        Check("Skip: the streak shown is 0 at once, the days before are kept until tomorrow",
              Streak(st) == 0 && st.streak == 6);
        Add(t, &st, 2, 8);
        Check("Skip: the day is not complete with a «hoy no»", !st.counted && LeftText(t, st) == "Hoy no: 1");
        Check("TodaySentence with a «hoy no»",
              TodaySentence(t, st, 22 * 60) ==
                  "Hoy no te queda ninguno por hacer (hechos 1 de 2). Hoy no: Meditar, y hoy la racha vuelve a 0.");
        const std::string j = Serialize(t, st, 3);
        std::vector<Habit> b;
        State st2;
        int next = 0;
        Check("Skip: saved and read back", Deserialize(j, &b, &st2, &next) && st2 == st && Skipped(st2, 1));
        Check("Skip: marking it done takes the «hoy no» away and completes the day",
              Mark(t, &st, 1, true) && !Skipped(st, 1) && st.counted && Streak(st) == 7);
        Check("Skip: not a habit already done", !Skip(t, &st, 1, true));
        Roll(t, mon + 1, &st);
        Check("Skip: a new day starts without «hoy no»", st.skipped.empty());
        Skip(t, &st, 2, true);
        Roll(t, mon + 2, &st);
        Check("Skip: the day that passed with a «hoy no» breaks the streak", st.streak == 0);
        Skip(t, &st, 1, true);
        Check("Skip off", Skip(t, &st, 1, false) && !Skipped(st, 1) && LeftText(t, st) == "Te quedan 2");
    }

    // ---- storage
    {
        std::vector<Habit> a = {H(3, "Leer \"novela\"", 0x1F, "22:15"), Amount(7, "Agua\\", 8, "vasos", "09:00", 2, "21:00"),
                                Timer(8, "Leer", 20, "22:00"), Spread(9, "Fruta", 3, "10:00", "19:00")};
        State st;
        st.day = mon;
        st.progress = {{7, 3}, {3, 1}};
        st.streak = 12;
        st.counted = false;
        const std::string j = Serialize(a, st, 10);
        std::vector<Habit> b;
        State st2;
        int next = 0;
        Check("Deserialize(Serialize) round trip", Deserialize(j, &b, &st2, &next) && b == a && st2 == st && next == 10);
        Check("Deserialize the 0.6.1 format: an amount every 2 h is spread over the same times",
              Deserialize("{\"h\":[[2,\"Agua\",127,540,1,8,\"vasos\",2,1260]]}", &b, &st2, &next) &&
                  b.size() == 1 && b[0].remind == Remind::kSpread && b[0].minute == 540 && b[0].until == 1260);
        Check("Deserialize the 0.6.1 format: a yes / no every 2 h has one notice at its first time",
              Deserialize("{\"h\":[[3,\"Estirar\",127,600,0,1,\"\",2,1200]]}", &b, &st2, &next) &&
                  b.size() == 1 && b[0].remind == Remind::kOnce && b[0].minute == 600);
        Check("Deserialize the 0.6.0 format", Deserialize("{\"n\":1,\"h\":[[5,\"x\",127,60]],\"d\":3,\"x\":[5]}", &b, &st2, &next) &&
                                                  next == 6 && b.size() == 1 && b[0].kind == Kind::kCheck &&
                                                  b[0].until == 60 && Amount(st2, 5) == 1);
        Check("Deserialize drops bad entries", Deserialize("{\"h\":[[0,\"x\",1,1],[2,\"\",1,1],[3,\"ok\",1,2000],[4,\"b\",1,5]]}",
                                                           &b, &st2, &next) && b.size() == 1 && b[0].id == 4);
        Check("Deserialize refuses junk", !Deserialize("no", &b, &st2, &next));
    }

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
