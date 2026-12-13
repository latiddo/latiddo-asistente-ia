// Unit tests of the info screens' data (latiddo_info_data.cc, latiddo_json.cc), on the PC.
// Standard library only. Local time is UTC here (TZ=UTC0, set below):
//
//   g++ -std=c++20 -I.. info_test.cc ../latiddo_info_data.cc ../latiddo_json.cc -o info_test && ./info_test

#include <cstdio>
#include <cstdlib>
#include <string>

#include "latiddo_info_data.h"
#include "latiddo_json.h"

using namespace latiddo_info_data;

namespace {

int checks = 0;
int failures = 0;

void Check(const char* what, const std::string& got, const std::string& want) {
    checks++;
    const bool ok = got == want;
    if (!ok) failures++;
    printf("%s  %-52s \"%s\"%s%s%s\n", ok ? "ok  " : "FAIL", what, got.c_str(), ok ? "" : " (want \"",
           ok ? "" : want.c_str(), ok ? "" : "\")");
}

void Check(const char* what, long got, long want) {
    Check(what, std::to_string(got), std::to_string(want));
}

// Friday 2026-11-20 12:00:00 UTC
constexpr time_t kNow = 1795176000;

}  // namespace

int main() {
#ifdef _WIN32
    _putenv("TZ=UTC0");
    _tzset();
#else
    setenv("TZ", "UTC0", 1);
    tzset();
#endif
    printf("Now: %s, %s\n", LongDate(kNow).c_str(), Clock(kNow).c_str());

    printf("\n-- JSON reader\n");
    {
        latiddo_json::Value v;
        Check("object, nested, escapes, unicode",
              latiddo_json::Parse(R"( {"a": [1, 2.5e1, -3], "b": {"c": "x\"yé😀"}, "d": null, "e": true} )", &v), 1);
        double n = 0;
        Check("number in an array", v.Get("a")->array[1].number == 25 ? 1 : 0, 1);
        std::string s;
        v.Get("b")->String("c", &s);
        Check("string with escapes", s, "x\"yé😀");
        Check("missing key", v.Number("zz", &n) ? 1 : 0, 0);
        Check("bad: trailing comma", latiddo_json::Parse("{\"a\":1,}", &v), 0);
        Check("bad: two values", latiddo_json::Parse("{} {}", &v), 0);
        Check("bad: unclosed string", latiddo_json::Parse("{\"a\":\"x}", &v), 0);
        Check("bad: leading zero", latiddo_json::Parse("[01]", &v), 0);
        std::string deep(40, '[');
        deep += std::string(40, ']');
        Check("bad: too deep", latiddo_json::Parse(deep, &v), 0);
    }

    printf("\n-- bridge versions (latest.json of the release site)\n");
    {
        Check("1.1.0 < 1.2.0", CompareVersions("1.1.0", "1.2.0"), -1);
        Check("1.2.0 = 1.2.0", CompareVersions("1.2.0", "1.2.0"), 0);
        Check("1.10.0 > 1.9.2", CompareVersions("1.10.0", "1.9.2"), 1);
        Check("1.2 = 1.2.0", CompareVersions("1.2", "1.2.0"), 0);
        Check("2.0.0 > 1.99.99", CompareVersions("2.0.0", "1.99.99"), 1);
        std::string v;
        Check("latest.json read", ParseBridgeLatest(R"({"version":"3.17.0","bridge_version":"1.2.0","notes":"x"})", &v) ? v : "x", "1.2.0");
        Check("latest.json without bridge_version", ParseBridgeLatest(R"({"version":"3.17.0"})", &v), 0);
        Check("latest.json not JSON", ParseBridgeLatest("<html>", &v), 0);
        Check("valid version", ValidVersion("1.2.0"), 1);
        Check("not a version", ValidVersion("1.2.0-beta"), 0);
        Check("empty", ValidVersion(""), 0);
    }

    printf("\n-- Claude data (the Pulse bridge's JSON)\n");
    {
        Claude c;
        std::string err;
        // As latiddo_usage_poll.py sends it: 20 % / 35 %, session reset in 1 h 05, week Mon 02:00
        const std::string bridge =
            R"({"sesion": 20, "semanal": 35, "reset_h": 1, "reset_m": 5, "reset_label": "Mon 02:00",)"
            R"( "extra_used": 0, "extra_limit": 0, "extra_label": "", "session_reset_s": 3900,)"
            R"( "weekly_reset_s": 223199, "fable": 0, "bridge_version": "1.4.0"})";
        Check("bridge JSON accepted", ParseClaude(bridge, kNow, 1000, &c, &err), 1);
        Check("session %", c.session, 20);
        Check("week %", c.week, 35);
        Check("fable %", c.fable, 0);
        Check("session reset", SessionReset(c, 1000), "1 h 05");
        Check("session reset 10 min later", SessionReset(c, 1000 + 600), "55 min");
        Check("session reset 30 s before", SessionReset(c, 1000 + 3870), "1 min");
        Check("session reset passed", SessionReset(c, 1000 + 5000), "0 min");
        Check("week reset (weekly_reset_s, 1 s short)", c.week_reset, "lun 02:00");
        Check("live at once", Live(c, 1000) ? 1 : 0, 1);
        Check("live at 10 min", Live(c, 1000 + 600) ? 1 : 0, 1);
        Check("not live at 11 min", Live(c, 1000 + 660) ? 1 : 0, 0);
        Check("ago 12 min", Ago(c, 1000 + 12 * 60 + 30), "hace 12 min");
        Check("ago 3 h", Ago(c, 1000 + 3 * 3600 + 100), "hace 3 h");
        Check("ago 2 d", Ago(c, 1000 + 50 * 3600), "hace 2 d");
        Check("bridge version kept", c.bridge_version, "1.4.0");
        // the voice tool self.claude.usage and the portal chat ("¿cuánto Claude me queda?")
        Check("voice tool: now", ClaudeSentence(&c, 1000 + 30),
              "Claude: sesión al 20 % (se reinicia en 1 h 05) y semanal al 35 % (se reinicia el lun 02:00). "
              "Fable al 0 %. Dato de ahora mismo.");
        Check("voice tool: 3 min old", ClaudeSentence(&c, 1000 + 180),
              "Claude: sesión al 20 % (se reinicia en 1 h 02) y semanal al 35 % (se reinicia el lun 02:00). "
              "Fable al 0 %. Dato de hace 3 min.");
        Check("voice tool: old data", ClaudeSentence(&c, 1000 + 47 * 60).find("Ojo: el último dato es de hace 47 min") !=
                                          std::string::npos, 1);
        Check("voice tool: no data", ClaudeSentence(nullptr, 5),
              "Todavía no tengo datos de Claude: hace falta el puente en tu ordenador (portal de Latiddo, "
              "Ajustes → Claude).");
        Check("session left", SessionLeft(c, 1000 + 900), 3000);
        Check("week left", WeekLeft(c, 1000 + 199), 223000);
        Check("week left, passed: 0", WeekLeft(c, 1000 + 300000), 0);

        Claude d;
        Check("no fable: accepted", ParseClaude(R"({"sesion": 42.4, "semanal": 17})", kNow, 5, &d, &err), 1);
        Check("no fable: -1", d.fable, -1);
        Check("rounded", d.session, 42);
        Check("no reset times: empty", SessionReset(d, 5) + "|" + d.week_reset, "|");
        Check("no reset times: left -1", SessionLeft(d, 5) + WeekLeft(d, 5), -2);
        Check("voice tool: no reset times, no Fable", ClaudeSentence(&d, 5),
              "Claude: sesión al 42 % y semanal al 17 %. Dato de ahora mismo.");
        Check("no bridge_version: empty (bridge before 1.1.0)", d.bridge_version, "");
        Claude f;
        Check("a bad bridge_version is not kept",
              ParseClaude(R"({"sesion":1,"semanal":2,"bridge_version":"1.2<script>"})", kNow, 5, &f, &err) ? f.bridge_version : "x",
              "");
        Claude e;
        Check("clock not set: reset_label",
              ParseClaude(R"({"sesion":1,"semanal":2,"weekly_reset_s":100,"reset_label":"Sat 10:00"})", 0, 5, &e, &err) ? e.week_reset : "x",
              "sáb 10:00");
        Check("reset_h / reset_m without session_reset_s",
              ParseClaude(R"({"sesion":1,"semanal":2,"reset_h":0,"reset_m":45})", kNow, 5, &e, &err) ? SessionReset(e, 5) : "x",
              "45 min");
        Check("missing semanal", ParseClaude(R"({"sesion": 20})", kNow, 5, &e, &err), 0);
        Check("its reason", err, "Faltan «sesion» y «semanal» (números de 0 a 100)");
        Check("over 100", ParseClaude(R"({"sesion": 120, "semanal": 3})", kNow, 5, &e, &err), 0);
        Check("text instead of number", ParseClaude(R"({"sesion": "20", "semanal": 3})", kNow, 5, &e, &err), 0);
        Check("bad fable", ParseClaude(R"({"sesion": 2, "semanal": 3, "fable": "x"})", kNow, 5, &e, &err), 0);
        Check("not JSON", ParseClaude("sesion=20", kNow, 5, &e, &err), 0);
        Check("an array", ParseClaude("[20, 35]", kNow, 5, &e, &err), 0);
    }

    printf("\n-- reset texts\n");
    Check("weekday time, Monday 02:00", WeekdayTime(1795399200), "lun 02:00");

    printf("\n-- weekly reset as a countdown (0.6.14)\n");
    Check("3 days 16 h 20 min: «3d 16h»", Countdown(3 * 86400 + 16 * 3600 + 20 * 60), "3d 16h");
    Check("exactly a day: «1d 0h»", Countdown(86400), "1d 0h");
    Check("under a day: «16h 20m»", Countdown(16 * 3600 + 20 * 60 + 59), "16h 20m");
    Check("exactly an hour: «1h 00m»", Countdown(3600), "1h 00m");
    Check("under an hour: «45m»", Countdown(45 * 60 + 30), "45m");
    Check("30 s: «1m»", Countdown(30), "1m");
    Check("0: «ahora»", Countdown(0), "ahora");
    Check("unknown: empty", Countdown(-1), "");
    {
        Claude w;
        std::string err;
        // this morning's data: Thursday 09:36, the reset Monday 02:00 (318 117 s)
        ParseClaude(R"({"sesion":8,"semanal":21,"weekly_reset_s":318117})", kNow, 100, &w, &err);
        Check("week reset at reception", WeekReset(w, 100), "3d 16h");
        Check("week reset a day and a half later", WeekReset(w, 100 + 129600), "2d 4h");
        Check("week reset 50 min before", WeekReset(w, 100 + 318117 - 3000), "50m");
        Check("week reset passed: «ahora»", WeekReset(w, 100 + 400000), "ahora");
        Claude old;
        ParseClaude(R"({"sesion":8,"semanal":21,"reset_label":"Mon 02:00"})", kNow, 100, &old, &err);
        Check("old bridge (only reset_label): «lun 02:00»", WeekReset(old, 100), "lun 02:00");
        Claude s;
        ParseClaude(R"({"sesion":8,"semanal":21,"session_reset_s":3900})", kNow, 100, &s, &err);
        Check("the session on the screen: «1h 05m» (two digits, as asked)", Countdown(SessionLeft(s, 100)), "1h 05m");
        Check("the session 20 min later: «45m»", Countdown(SessionLeft(s, 100 + 1200)), "45m");
        Check("the voice keeps «1 h 05»", SessionReset(s, 100), "1 h 05");
    }
    Check("weekday time, Saturday 10:00", WeekdayTime(1795255200), "sáb 10:00");
    Check("English label", SpanishLabel("Wed 14:30"), "mié 14:30");
    Check("English label, lower case", SpanishLabel("sun 09:05"), "dom 09:05");
    Check("unknown label", SpanishLabel("Lunes 02:00"), "");
    Check("label with no time", SpanishLabel("Mon"), "");

    printf("\n-- Open-Meteo\n");
    {
        const std::string answer = R"({"latitude":40.42,"longitude":-3.70,"generationtime_ms":0.05,
            "utc_offset_seconds":3600,"timezone":"Europe/Madrid","timezone_abbreviation":"GMT+1","elevation":667.0,
            "current_units":{"time":"iso8601","interval":"seconds","temperature_2m":"°C","apparent_temperature":"°C",
              "relative_humidity_2m":"%","weather_code":"wmo code","is_day":""},
            "current":{"time":"2026-11-20T13:00","interval":900,"temperature_2m":14.4,"apparent_temperature":11.6,
              "relative_humidity_2m":81,"weather_code":3,"is_day":1},
            "daily_units":{"time":"iso8601","temperature_2m_max":"°C"},
            "daily":{"time":["2026-11-20"],"temperature_2m_max":[16.2]}})";
        Weather w;
        Check("answer read", ParseOpenMeteo(answer, &w), 1);
        Check("temperature", Degrees(w.temp), "14°");
        Check("the city's zone", w.timezone, "Europe/Madrid");
        Check("its offset now", w.has_offset && w.utc_offset == 3600, 1);
        Check("feels like", Degrees(w.feels), "12°");
        Check("detail line", Detail(w), "nublado · máx 16° · humedad 81 %");
        Check("icon: overcast", static_cast<long>(IconFor(w.code, w.day)), static_cast<long>(Icon::kCloud));
        Check("chat sentence", Sentence("Madrid", w, 300),
              "Madrid: 14°, nublado (sensación 12°). Máx 16°, humedad 81 %.");
        Check("chat sentence, old data", Sentence("Madrid", w, 7300),
              "Madrid: 14°, nublado (sensación 12°). Máx 16°, humedad 81 %. (dato de hace 2 h)");
        Weather m;
        Check("only the required fields",
              ParseOpenMeteo(R"({"current":{"temperature_2m":-0.4,"weather_code":61,"is_day":0}})", &m), 1);
        Check("no '-0°'", Degrees(m.temp), "0°");
        Check("detail with no max / humidity", Detail(m), "lluvia");
        Check("an error answer", ParseOpenMeteo(R"({"error":true,"reason":"Latitude must be in range"})", &m), 0);
        Check("no temperature", ParseOpenMeteo(R"({"current":{"weather_code":1}})", &m), 0);
        Check("negative", Degrees(-3.6), "-4°");
        Check("icon: clear night", static_cast<long>(IconFor(0, false)), static_cast<long>(Icon::kMoon));
        Check("icon: showers", static_cast<long>(IconFor(81, true)), static_cast<long>(Icon::kRain));
        Check("icon: snow", static_cast<long>(IconFor(73, true)), static_cast<long>(Icon::kSnow));
        Check("icon: storm", static_cast<long>(IconFor(95, true)), static_cast<long>(Icon::kThunder));
        Check("icon: fog", static_cast<long>(IconFor(45, true)), static_cast<long>(Icon::kFog));
        Check("word: partly", Word(2), "nubes y claros");
        Check("short: clear", ShortWord(0), "Despejado");
        Check("short: mainly clear", ShortWord(1), "Nubes");
        Check("short: overcast", ShortWord(3), "Nubes");
        Check("short: fog", ShortWord(48), "Niebla");
        Check("short: drizzle", ShortWord(53), "Lluvia");
        Check("short: freezing rain", ShortWord(67), "Lluvia");
        Check("short: showers", ShortWord(82), "Lluvia");
        Check("short: snow", ShortWord(75), "Nieve");
        Check("short: snow showers", ShortWord(86), "Nieve");
        Check("short: storm with hail", ShortWord(99), "Tormenta");
        Check("short: unknown code", ShortWord(42), "Nubes");
        Check("URL", OpenMeteoUrl(40.4168, -3.7038),
              "https://api.open-meteo.com/v1/forecast?latitude=40.4168&longitude=-3.7038"
              "&current=temperature_2m,apparent_temperature,relative_humidity_2m,weather_code,is_day"
              "&daily=temperature_2m_max&timezone=auto&forecast_days=1");
    }

    printf("\n-- dates\n");
    Check("long date", LongDate(kNow), "viernes 20/11/2026");
    Check("numeric date", NumericDate(kNow - 19 * 86400), "01/11/2026");
    Check("short day", ShortDay(kNow), "vie");
    Check("short day, Wednesday", ShortDay(kNow + 5 * 86400), "mié");
    Check("clock", Clock(kNow + 5 * 60), "12:05");
    Check("today", DayWord(kNow + 3600, kNow), "hoy");
    Check("tomorrow", DayWord(kNow + 20 * 3600, kNow), "mañana");
    Check("next week", DayWord(kNow + 7 * 86400, kNow), "vie 27/11");

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
