// Unit tests of the text interpreter (latiddo_text.cc), on the PC. Standard library only.
//
//   g++ -std=c++20 -I.. text_test.cc ../latiddo_text.cc -o text_test && ./text_test
//
// The clock is fixed at Friday 2026-11-20 12:00 in UTC (TZ=UTC0, so the results do not depend
// on the machine; the robot uses the Spanish rule, the logic is the same).

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>
#include <vector>

#include "latiddo_end_mark.h"
#include "latiddo_focus_rules.h"
#include "latiddo_text.h"

using latiddo_text::Intent;
using latiddo_text::Kind;
using latiddo_text::Need;
using latiddo_text::Pending;

namespace {

const char* KindName(Kind k) {
    switch (k) {
        case Kind::kEmpty: return "empty";
        case Kind::kUnknown: return "unknown";
        case Kind::kReminder: return "reminder";
        case Kind::kTimer: return "timer";
        case Kind::kTimerCancel: return "timer_cancel";
        case Kind::kFocusStart: return "focus_start";
        case Kind::kFocusStop: return "focus_stop";
        case Kind::kFocusBreak: return "focus_break";
        case Kind::kFocusBlock: return "focus_block";
        case Kind::kQuiet: return "quiet";
        case Kind::kSilenceOn: return "silence_on";
        case Kind::kSilenceOff: return "silence_off";
        case Kind::kVolumeUp: return "volume_up";
        case Kind::kVolumeDown: return "volume_down";
        case Kind::kVolumeSet: return "volume_set";
        case Kind::kListReminders: return "list";
        case Kind::kToday: return "today";
        case Kind::kTimeLeft: return "time_left";
        case Kind::kDeleteReminder: return "delete";
        case Kind::kCancelQuestion: return "cancel_question";
        case Kind::kBattery: return "battery";
        case Kind::kWeather: return "weather";
        case Kind::kGreeting: return "greeting";
        case Kind::kClaude: return "claude";
        case Kind::kHabitsLeft: return "habits_left";
        case Kind::kHabitAdd: return "habit_add";
        case Kind::kPlay: return "play";
    }
    return "?";
}

const char* NeedName(Need n) {
    return n == Need::kTime ? "time" : n == Need::kText ? "text" : "none";
}

// What one sentence must give. Fields left at their "unset" value are not checked.
struct Expect {
    Kind kind;
    std::string at = "-";
    std::string text = "-";
    int seconds = -1;
    int minutes = -1;
    int break_minutes = -1;
    int value = -1;
    Need need = Need::kNone;
    int hour = -2;
    int minute = -2;
};

int failures = 0;
int checks = 0;
time_t now = 0;

void Check(Pending* pending, const std::string& input, const Expect& e) {
    checks++;
    const Intent in = latiddo_text::Parse(input, now, pending);
    std::string why;
    if (in.kind != e.kind) why += std::string(" kind=") + KindName(in.kind);
    if (e.at != "-" && in.at != e.at) why += " at=\"" + in.at + "\"";
    if (e.text != "-" && in.text != e.text) why += " text=\"" + in.text + "\"";
    if (e.seconds >= 0 && in.seconds != e.seconds) why += " seconds=" + std::to_string(in.seconds);
    if (e.minutes >= 0 && in.minutes != e.minutes) why += " minutes=" + std::to_string(in.minutes);
    if (e.break_minutes >= 0 && in.break_minutes != e.break_minutes)
        why += " break=" + std::to_string(in.break_minutes);
    if (e.value >= 0 && in.value != e.value) why += " value=" + std::to_string(in.value);
    if (in.need != e.need) why += std::string(" need=") + NeedName(in.need);
    if (e.hour != -2 && in.hour != e.hour) why += " hour=" + std::to_string(in.hour);
    if (e.minute != -2 && in.minute != e.minute) why += " minute=" + std::to_string(in.minute);
    if (why.empty()) {
        printf("ok    %-62s %s\n", ("\"" + input + "\"").c_str(), KindName(in.kind));
    } else {
        failures++;
        printf("FAIL  %-62s expected %s, got%s\n", ("\"" + input + "\"").c_str(), KindName(e.kind),
               why.c_str());
    }
}

void One(const std::string& input, const Expect& e) {
    Pending p;
    Check(&p, input, e);
}

Expect R(const char* at, const char* text) {
    Expect e{Kind::kReminder};
    e.at = at;
    e.text = text;
    return e;
}

}  // namespace

int main() {
#ifdef _WIN32
    _putenv("TZ=UTC0");
    _tzset();
#else
    setenv("TZ", "UTC0", 1);
    tzset();
#endif
    struct tm t = {};
    t.tm_year = 2026 - 1900;
    t.tm_mon = 10;  // November
    t.tm_mday = 20;  // Friday
    t.tm_hour = 12;
    t.tm_isdst = 0;
    now = mktime(&t);

    printf("Now: Friday 2026-11-20 12:00\n\n-- reminders\n");
    One("recuérdame comprar comida a las 14:00", R("2026-11-20 14:00", "comprar comida"));
    One("recuerdame a las 1400 comprar comida", R("2026-11-20 14:00", "comprar comida"));
    One("Recuérdame a las 14h comprar comida", R("2026-11-20 14:00", "comprar comida"));
    One("recuérdame comprar comida a las 2 de la tarde", R("2026-11-20 14:00", "comprar comida"));
    One("Recuérdame llamar a mamá a las 2", R("2026-11-20 14:00", "llamar a mamá"));
    One("mañana a las 10 dentista", R("2026-11-21 10:00", "dentista"));
    One("el viernes a las 9 reunión con Ana", R("2026-11-27 09:00", "reunión con Ana"));
    One("el lunes a las 9 reunión", R("2026-11-23 09:00", "reunión"));
    One("el 25 a las 18 cumpleaños de Luis", R("2026-11-25 18:00", "cumpleaños de Luis"));
    One("el 3 a las 10 pagar el alquiler", R("2026-12-03 10:00", "pagar el alquiler"));
    One("en 20 minutos sacar la pizza", R("2026-11-20 12:20", "sacar la pizza"));
    One("recuérdame dentro de 2 horas tender la ropa", R("2026-11-20 14:00", "tender la ropa"));
    One("recuérdame en media hora llamar a Pedro", R("2026-11-20 12:30", "llamar a Pedro"));
    One("recuérdame a las 11 ir al médico", R("2026-11-20 23:00", "ir al médico"));
    One("recuérdame a las 9 de la mañana ir al médico", R("2026-11-21 09:00", "ir al médico"));
    One("a las 20:30 cenar con Marta", R("2026-11-20 20:30", "cenar con Marta"));
    One("recuérdame a las ocho y media de la tarde ver la serie", R("2026-11-20 20:30", "ver la serie"));
    One("recuérdame el 25 de diciembre a las 10 llamar a la abuela",
        R("2026-12-25 10:00", "llamar a la abuela"));
    One("pasado mañana a las 9 recoger el coche", R("2026-11-22 09:00", "recoger el coche"));
    One("esta tarde a las 5 ir al gimnasio", R("2026-11-20 17:00", "ir al gimnasio"));
    One("recuérdame que tengo que llamar al fontanero a las 16:30",
        R("2026-11-20 16:30", "llamar al fontanero"));
    One("Recuérdame a la una y media comer", R("2026-11-20 13:30", "comer"));
    One("avísame en 10 minutos de la pizza", R("2026-11-20 12:10", "pizza"));
    One("recordatorio a 3 min sacar la ropa", R("2026-11-20 12:03", "sacar la ropa"));
    One("recordatorio 10 min llamar a Ana", R("2026-11-20 12:10", "llamar a Ana"));
    One("recuérdame ir a la farmacia a las 19", R("2026-11-20 19:00", "ir a la farmacia"));

    printf("\n-- questions and answers\n");
    {
        Pending p;
        Expect e{Kind::kReminder};
        e.need = Need::kTime;
        e.text = "regar las plantas";
        Check(&p, "recuérdame regar las plantas", e);
        Check(&p, "a las 19:30", R("2026-11-20 19:30", "regar las plantas"));
    }
    {
        // A time without a text: "¿Qué te recuerdo a las HH:MM?", the next sentence is the text
        const char* asks[][2] = {{"recordatorio a 3 min", "2026-11-20 12:03"},
                                 {"recordatorio 3 min", "2026-11-20 12:03"},
                                 {"Recordatorio 3 minutos", "2026-11-20 12:03"},
                                 {"recordatorio en 5 minutos", "2026-11-20 12:05"},
                                 {"recuérdame a las 18", "2026-11-20 18:00"},
                                 {"recuérdame a las 18:00", "2026-11-20 18:00"}};
        for (const auto& a : asks) {
            Pending p;
            Expect e{Kind::kReminder};
            e.need = Need::kText;
            Check(&p, a[0], e);
            checks++;
            const bool ok = p.at == a[1];
            if (!ok) failures++;
            printf("%s  ... the question keeps %s (got %s)\n", ok ? "ok  " : "FAIL", a[1], p.at.c_str());
        }
        Pending p;
        Expect e{Kind::kReminder};
        e.need = Need::kText;
        Check(&p, "recordatorio a 3 min", e);
        Check(&p, "apagar lavadora", R("2026-11-20 12:03", "apagar lavadora"));
        Pending q;
        Check(&q, "recordatorio a 3 min", e);
        Check(&q, "temporizador 5 min", [] { Expect t{Kind::kTimer}; t.seconds = 300; return t; }());
    }
    {
        // The chat's words, and "Recordatorio" after kAskTextSeconds without an answer
        auto same = [](const char* what, const std::string& got, const std::string& want) {
            checks++;
            const bool ok = got == want;
            if (!ok) failures++;
            printf("%s  %s: \"%s\"%s\n", ok ? "ok  " : "FAIL", what, got.c_str(),
                   ok ? "" : (" (want \"" + want + "\")").c_str());
        };
        same("ask, today", latiddo_text::AskText("2026-11-20 14:19", now), "¿Qué te recuerdo a las 14:19?");
        same("ask, tomorrow", latiddo_text::AskText("2026-11-21 09:00", now), "¿Qué te recuerdo mañana a las 9:00?");
        same("ask, another day", latiddo_text::AskText("2026-11-25 18:30", now), "¿Qué te recuerdo el 25/11 a las 18:30?");
        same("confirm", latiddo_text::ConfirmText("2026-11-20 14:19", "apagar lavadora", now),
             "Vale, a las 14:19 te recuerdo «apagar lavadora»");
        Pending p;
        Expect e{Kind::kReminder};
        e.need = Need::kText;
        Check(&p, "recordatorio a 3 min", e);
        checks += 3;
        const bool early = !latiddo_text::AskTextExpired(p, now + 119);
        const bool late = latiddo_text::AskTextExpired(p, now + 120);
        Pending none;
        const bool other = !latiddo_text::AskTextExpired(none, now + 500);
        failures += !early + !late + !other;
        printf("%s  not expired at 1:59\n%s  expired at 2:00 (saved as \"%s\")\n%s  no question: never\n",
               early ? "ok  " : "FAIL", late ? "ok  " : "FAIL", latiddo_text::kDefaultReminderText,
               other ? "ok  " : "FAIL");
    }
    {
        Pending p;
        Expect e{Kind::kReminder};
        e.need = Need::kTime;
        e.text = "regar las plantas";
        Check(&p, "recuérdame regar las plantas", e);
        Check(&p, "3 min", R("2026-11-20 12:03", "regar las plantas"));
    }
    {
        Pending p;
        Expect e{Kind::kReminder};
        e.need = Need::kText;
        Check(&p, "recuérdame", e);
        Expect e2{Kind::kReminder};
        e2.need = Need::kTime;
        e2.text = "llamar al banco";
        Check(&p, "llamar al banco", e2);
        Check(&p, "17", R("2026-11-20 17:00", "llamar al banco"));
    }
    {
        Pending p;
        Expect e{Kind::kReminder};
        e.need = Need::kTime;
        Check(&p, "recuérdame sacar la basura", e);
        Check(&p, "nada", Expect{Kind::kCancelQuestion});
    }
    {
        Pending p;
        Expect e{Kind::kReminder};
        e.need = Need::kTime;
        Check(&p, "recuérdame sacar la basura", e);
        Expect timer{Kind::kTimer};
        timer.seconds = 300;
        Check(&p, "temporizador 5 min", timer);
        Check(&p, "a las 20:00", Expect{Kind::kUnknown});  // the question was forgotten
    }

    printf("\n-- alarms\n");
    {
        Expect a = R("2026-11-21 07:00", "Alarma");
        One("alarma a las 7", a);
        One("despiértame a las 7:30", R("2026-11-21 07:30", "Alarma"));
        One("pon una alarma a las 6 para el gimnasio", R("2026-11-21 06:00", "gimnasio"));
    }

    printf("\n-- timers\n");
    {
        Expect e{Kind::kTimer};
        e.seconds = 600;
        One("temporizador 10 min", e);
        e.seconds = 300;
        One("pon 5 minutos", e);
        e.seconds = 30;
        One("temporizador de 30 segundos", e);
        e.seconds = 3600;
        e.text = "horno";
        One("pon un temporizador de 1 hora para el horno", e);
        Expect a{Kind::kTimer};
        a.seconds = 600;
        One("avísame en 10 minutos", a);
        a.seconds = 5400;
        One("temporizador de hora y media", a);
        One("cancela el temporizador", Expect{Kind::kTimerCancel});
    }

    printf("\n-- focus\n");
    {
        Expect f{Kind::kFocusStart};
        f.minutes = 0;
        f.break_minutes = 0;
        One("focus", f);
        One("pomodoro", f);
        f.minutes = 50;
        One("focus 50", f);
        f.minutes = 25;
        f.break_minutes = 5;
        One("focus 25 con 5 de descanso", f);
        f.minutes = 1;
        f.break_minutes = 0;
        One("concéntrate 1 minuto", f);
        f.minutes = 1;
        f.break_minutes = 1;
        One("modo focus de 1 minuto con 1 de descanso", f);
        f.minutes = 60;
        f.break_minutes = 10;
        One("focus de una hora con descanso de 10", f);
        One("descanso", Expect{Kind::kFocusBreak});
        One("otro bloque", Expect{Kind::kFocusBlock});
        One("para el focus", Expect{Kind::kFocusStop});
    }

    printf("\n-- buttons\n");
    {
        One("calla", Expect{Kind::kQuiet});
        One("Cállate", Expect{Kind::kQuiet});
        Expect s{Kind::kSilenceOn};
        s.minutes = 0;
        One("silencio", s);
        s.minutes = 30;
        One("silencio 30 min", s);
        s.minutes = 120;
        One("silencio 2 horas", s);
        One("quita el silencio", Expect{Kind::kSilenceOff});
        One("sube el volumen", Expect{Kind::kVolumeUp});
        One("baja el volumen", Expect{Kind::kVolumeDown});
        Expect v{Kind::kVolumeSet};
        v.value = 40;
        One("volumen 40", v);
        v.value = 70;
        One("pon el volumen al 70%", v);
    }

    printf("\n-- questions\n");
    {
        One("qué recordatorios tengo", Expect{Kind::kListReminders});
        One("recordatorios", Expect{Kind::kListReminders});
        One("¿Qué tengo hoy?", Expect{Kind::kToday});
        One("¿cuánto me queda?", Expect{Kind::kTimeLeft});
        Expect d{Kind::kDeleteReminder};
        d.text = "comida";
        One("borra el de la comida", d);
        Expect d2{Kind::kDeleteReminder};
        d2.text = "";
        d2.hour = 14;
        d2.minute = 0;
        One("borra el recordatorio de las 14:00", d2);
    }

    printf("\n-- battery\n");
    {
        One("¿cuánta batería te queda?", Expect{Kind::kBattery});
        One("batería", Expect{Kind::kBattery});
        One("Batería?", Expect{Kind::kBattery});
        One("¿cómo vas de pila?", Expect{Kind::kBattery});
        One("nivel de batería", Expect{Kind::kBattery});
        One("¿estás cargando?", Expect{Kind::kBattery});
        Expect r{Kind::kReminder};
        r.text = "comprar pilas";
        r.at = "2026-11-20 18:00";
        One("recuérdame comprar pilas a las 18:00", r);
        Expect r2{Kind::kReminder};
        r2.text = "cargar la batería";
        r2.at = "2026-11-20 13:00";
        One("cargar la batería a las 13:00", r2);
        One("¿cuánto me queda del focus?", Expect{Kind::kTimeLeft});
    }

    printf("\n-- weather\n");
    {
        One("¿qué tiempo hace?", Expect{Kind::kWeather});
        One("Qué tiempo hace hoy", Expect{Kind::kWeather});
        One("el tiempo", Expect{Kind::kWeather});
        One("¿va a llover?", Expect{Kind::kWeather});
        One("¿llueve?", Expect{Kind::kWeather});
        One("¿qué temperatura hace?", Expect{Kind::kWeather});
        One("¿hace frío?", Expect{Kind::kWeather});
        One("¿cuánto tiempo me queda?", Expect{Kind::kTimeLeft});
        Expect r{Kind::kReminder};
        r.text = "coger el paraguas";
        r.at = "2026-11-20 18:00";
        One("recuérdame coger el paraguas a las 18:00", r);
        Expect r2{Kind::kReminder};
        r2.text = "mirar el tiempo";
        r2.at = "2026-11-21 08:00";
        One("recuérdame mirar el tiempo mañana a las 8", r2);
        Expect tm{Kind::kTimer};
        tm.seconds = 600;
        One("temporizador 10 min", tm);
        Expect a{Kind::kReminder};
        a.at = "2026-11-21 07:00";
        One("alarma a las 7 si llueve", a);
    }

    printf("\n-- Focus break when not said (a fifth, 1-15 min)\n");
    {
        const int cases[][2] = {{1, 1}, {4, 1}, {8, 2}, {10, 2}, {12, 2}, {13, 3}, {25, 5}, {45, 9},
                                {50, 10}, {74, 15}, {90, 15}, {180, 15}};
        for (const auto& c : cases) {
            checks++;
            const int got = latiddo_focus_rules::DefaultBreakMinutes(c[0]);
            const bool ok = got == c[1];
            if (!ok) failures++;
            printf("%s  focus %3d min -> break %2d min (want %d)\n", ok ? "ok  " : "FAIL", c[0], got, c[1]);
        }
    }

    printf("\n-- end marks in the answer (never on screen; at the end: farewell)\n");
    {
        struct Case {
            const char* in;
            const char* out;
            bool ended;
        };
        const Case cases[] = {
            {"vale, hasta luegoEND", "vale, hasta luego", true},
            {"¡Hasta luego! END", "¡Hasta luego!", true},
            {"¡Hasta luego!END", "¡Hasta luego!", true},
            {"Hasta mañana.END", "Hasta mañana.", true},
            {"Hasta luego [END]", "Hasta luego", true},
            {"Hasta luego[END]", "Hasta luego", true},
            {"Hasta luego. [end]", "Hasta luego.", true},
            {"Adiós <|im_end|>", "Adiós", true},
            {"Adiós<|im_end|>", "Adiós", true},
            {"Nos vemos **FIN**", "Nos vemos", true},
            {"Nos vemos END.", "Nos vemos", true},
            {"Hasta luego END_OF_TURN", "Hasta luego", true},
            {"aquíEND", "aquí", true},
            {"END", "", true},
            {"[END]", "", true},
            {"Vale END y luego seguimos", "Vale y luego seguimos", false},
            {"Pon el WEEKEND en mayúsculas", "Pon el WEEKEND en mayúsculas", false},
            {"Es una LEGEND", "Es una LEGEND", false},
            {"the end of the story", "the end of the story", false},
            {"Fin de semana con sol", "Fin de semana con sol", false},
            {"Mañana 22 °C, sin lluvia.", "Mañana 22 °C, sin lluvia.", false},
            {"", "", false},
        };
        for (const auto& c : cases) {
            checks++;
            bool ended = false;
            const std::string got = latiddo_end_mark::Strip(c.in, &ended);
            const bool ok = got == c.out && ended == c.ended;
            if (!ok) failures++;
            printf("%s  \"%s\" -> \"%s\"%s (want \"%s\"%s)\n", ok ? "ok  " : "FAIL", c.in, got.c_str(),
                   ended ? ", farewell" : "", c.out, c.ended ? ", farewell" : "");
        }
    }

    printf("\n-- not understood\n");
    One("cuéntame algo de historia", Expect{Kind::kUnknown});

    printf("\n-- Claude usage (the same answer as the voice tool)\n");
    One("claude", Expect{Kind::kClaude});
    One("¿Cuánto Claude me queda?", Expect{Kind::kClaude});
    One("cuanto claude me queda", Expect{Kind::kClaude});
    One("uso de claude", Expect{Kind::kClaude});
    One("recuérdame mirar Claude a las 18:00", R("2026-11-20 18:00", "mirar Claude"));

    printf("\n-- greetings\n");
    One("hola, ¿qué tal estás?", Expect{Kind::kGreeting});
    One("hola", Expect{Kind::kGreeting});
    One("Hola Latido", Expect{Kind::kGreeting});
    One("buenas tardes", Expect{Kind::kGreeting});
    One("¿cómo estás?", Expect{Kind::kGreeting});
    One("buenos días, ¿qué tal?", Expect{Kind::kGreeting});
    One("hola, recuérdame comprar pan a las 18:00", R("2026-11-20 18:00", "comprar pan"));
    One("hola, ¿qué tiempo hace?", Expect{Kind::kWeather});
    One("hola, ¿quién ganó el partido?", Expect{Kind::kUnknown});
    One("cuéntame un chiste", Expect{Kind::kUnknown});
    One("¿quién ganó el partido?", Expect{Kind::kUnknown});
    One("", Expect{Kind::kEmpty});

    printf("\n-- the portal's buttons (0.6.6): sent incomplete, the chat asks\n");
    {
        // «Recordatorio» alone (and «Recordatorio en»): «¿Cuándo y qué te recuerdo?»; the answer
        // brings both, or one and then the other. «Recordatorios» still lists them.
        Expect both{Kind::kReminder};
        both.need = Need::kText;
        Pending p;
        Check(&p, "Recordatorio", both);
        Check(&p, "en 10 min sacar la ropa", R("2026-11-20 12:10", "sacar la ropa"));
        Pending q;
        Check(&q, "Recordatorio en", both);
        Check(&q, "a las 18:00 llamar a mamá", R("2026-11-20 18:00", "llamar a mamá"));
        Pending r;
        Check(&r, "recordatorio", both);
        Check(&r, "en 10 min", both);  // the time: now «¿Qué te recuerdo a las 12:10?»
        checks++;
        if (r.at != "2026-11-20 12:10") failures++;
        printf("%s  ... the question keeps %s\n", r.at == "2026-11-20 12:10" ? "ok  " : "FAIL", r.at.c_str());
        Check(&r, "sacar la ropa", R("2026-11-20 12:10", "sacar la ropa"));
        Pending w;
        Check(&w, "Recordatorio", both);
        Expect time{Kind::kReminder};
        time.need = Need::kTime;
        time.text = "comprar pan";
        Check(&w, "comprar pan", time);
        Check(&w, "a las 19:00", R("2026-11-20 19:00", "comprar pan"));
        One("Recordatorio en 10 min", both);  // the text asked (with its time kept)
        One("recordatorio en 10 min comprar pan", R("2026-11-20 12:10", "comprar pan"));
        One("recuérdame comprar pan en", [] { Expect e{Kind::kReminder}; e.need = Need::kTime; e.text = "comprar pan"; return e; }());
        One("recordatorios", Expect{Kind::kListReminders});
        // «Temporizador»: its seconds 0 (the chat asks «¿De cuánto tiempo?»)
        Expect t{Kind::kTimer};
        t.seconds = 0;
        One("Temporizador", t);
        One("Temporizador de", t);
        // «Focus»: its minutes 0 (the chat asks «¿De cuántos minutos?»)
        Expect f{Kind::kFocusStart};
        f.minutes = 0;
        One("Focus", f);
        One("Focus de", f);
        f.minutes = 25;
        One("focus de 25", f);
        // habits
        One("¿Qué hábitos me quedan?", Expect{Kind::kHabitsLeft});
        One("¿cuántos hábitos me quedan?", Expect{Kind::kHabitsLeft});
        One("mis hábitos", Expect{Kind::kHabitsLeft});
        Expect h{Kind::kHabitAdd};
        h.text = "";
        One("Nuevo hábito", h);
        h.text = "beber agua";
        One("Nuevo hábito beber agua", h);
        h.text = "Leer";
        One("crea un hábito: Leer", h);
        h.text = "meditar";
        One("añade el hábito de meditar", h);
        One("recuérdame mis hábitos a las 21:00", R("2026-11-20 21:00", "mis hábitos"));
        // the questions of the row
        One("¿Va a llover?", Expect{Kind::kWeather});
        One("¿Qué tengo hoy?", Expect{Kind::kToday});
    }

    printf("\n-- cancelling a question with everyday words (0.6.8)\n");
    for (const char* c : {"nada", "Nada por ahora", "déjalo", "Déjalo ya", "no", "No, gracias", "cancela",
                          "olvídalo", "luego", "mejor luego", "ahora no", "en otro momento", "da igual",
                          "más tarde", "nada, gracias"}) {
        checks++;
        const bool ok = latiddo_text::IsCancel(c);
        if (!ok) failures++;
        printf("%s  cancels: \"%s\"\n", ok ? "ok  " : "FAIL", c);
    }
    for (const char* c : {"comprar pan", "no olvides el paraguas", "a las 18:00", "10 min", "nada de azúcar",
                          "leer", "vale", "gracias", "luego llamo a mamá", "por la tarde"}) {
        checks++;
        const bool ok = !latiddo_text::IsCancel(c);
        if (!ok) failures++;
        printf("%s  does not cancel: \"%s\"\n", ok ? "ok  " : "FAIL", c);
    }
    {
        // «Recordatorio» → «nada por ahora»: dropped, never saved as the text
        Expect both{Kind::kReminder};
        both.need = Need::kText;
        Pending p;
        Check(&p, "Recordatorio", both);
        Check(&p, "nada por ahora", Expect{Kind::kCancelQuestion});
        Pending q;
        Check(&q, "recuérdame comprar pan", [] { Expect e{Kind::kReminder}; e.need = Need::kTime; e.text = "comprar pan"; return e; }());
        Check(&q, "luego", Expect{Kind::kCancelQuestion});
    }

    printf("\n-- «Juega» (0.6.7)\n");
    One("Juega", Expect{Kind::kPlay});
    One("¿jugamos?", Expect{Kind::kPlay});
    One("a jugar", Expect{Kind::kPlay});
    One("entretente un rato", Expect{Kind::kPlay});
    One("haz algo", Expect{Kind::kPlay});
    One("recuérdame jugar al pádel a las 18:00", R("2026-11-20 18:00", "jugar al pádel"));

    printf("\n-- the written chat with the AI: ending and erasing the conversation (0.6.29)\n");
    {
        using latiddo_text::ChatEnd;
        auto end = [](const char* c, ChatEnd want) {
            checks++;
            const bool ok = latiddo_text::EndOfChat(c) == want;
            if (!ok) failures++;
            printf("%s  %-7s \"%s\"\n", ok ? "ok  " : "FAIL",
                   want == ChatEnd::kEnd ? "ends" : want == ChatEnd::kClear ? "erases" : "neither", c);
        };
        for (const char* c : {"adiós", "Adiós, gracias", "hasta luego", "Hasta mañana!", "nada más",
                              "gracias, nada más", "eso es todo", "Terminar", "/fin", "/FIN", "fin.",
                              "cierra la conversación", "vale, adiós", "chao"}) {
            end(c, ChatEnd::kEnd);
        }
        for (const char* c : {"/borrar", "/nuevo", "borra la conversación", "Empezar de cero",
                              "empecemos de cero, por favor", "nueva conversación", "borrar chat"}) {
            end(c, ChatEnd::kClear);
        }
        for (const char* c : {"no", "nada", "gracias", "luego", "adiós a la lista de la compra",
                              "dime adiós en inglés", "borra la leche de la lista", "termina el focus",
                              "fin de semana", "hasta luego lucas", "", "  "}) {
            end(c, ChatEnd::kNone);
        }
    }

    printf("\n-- an order complete enough to stay local while the AI talks (0.6.29)\n");
    {
        auto complete = [](const char* c, bool want) {
            checks++;
            Pending p;
            const bool got = latiddo_text::CompleteOrder(latiddo_text::Parse(c, now, &p));
            if (got != want) failures++;
            printf("%s  %-12s \"%s\"\n", got == want ? "ok  " : "FAIL", want ? "local" : "to the AI", c);
        };
        for (const char* c : {"recuérdame llamar a mamá a las 18:00", "temporizador 10 min", "focus 25",
                              "para el focus", "silencio 30 min", "quita el silencio", "sube el volumen",
                              "volumen 40", "qué tengo hoy", "¿qué tiempo hace?", "batería",
                              "nuevo hábito beber agua", "juega"}) {
            complete(c, true);
        }
        for (const char* c : {"no", "nada", "luego", "hola", "leche", "sí, añádelo", "recordatorio",
                              "temporizador", "focus", "nuevo hábito", "¿y mañana?", "cuéntame más"}) {
            complete(c, false);
        }
    }

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
