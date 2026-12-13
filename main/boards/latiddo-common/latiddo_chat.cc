#include "latiddo_chat.h"

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <deque>
#include <variant>

#include <esp_log.h>
#include <esp_timer.h>

#include "application.h"
#include "latiddo_buttons.h"
#include "latiddo_clock.h"
#include "latiddo_conversation.h"
#include "latiddo_flight.h"
#include "latiddo_focus.h"
#include "latiddo_focus_rules.h"
#include "latiddo_habits.h"
#include "latiddo_infos.h"
#include "latiddo_power.h"
#include "latiddo_reminders.h"
#include "latiddo_silence.h"
#include "latiddo_text.h"
#include "latiddo_textchat.h"
#include "latiddo_textchat_rules.h"

#define TAG "LatiddoChat"

namespace latiddo_chat {

namespace {

using latiddo_text::Kind;
using latiddo_text::Need;

constexpr const char* kOk = "\xE2\x9C\x93 ";  // "✓ "
constexpr const char* kHint =
    "Por escrito entiendo, por ejemplo: «recuérdame llamar a mamá a las 18:00», «temporizador "
    "10 min», «focus 25», «silencio 30 min», «volumen 40» o «qué tengo hoy».";

std::deque<Message> history;
latiddo_text::Pending pending;
void Remember(bool mine, const std::string& text);
bool ai_last = false;  // 0.6.29: the last answer in the history came from the AI

std::string asked_text_at;            // "¿Qué te recuerdo a las HH:MM?" was asked for this time
esp_timer_handle_t ask_timer = nullptr;

// Main task (Application::Schedule): the question for the text had no answer in 2 min
void AskTimeout() {
    const time_t now = time(nullptr);
    if (asked_text_at.empty() || !latiddo_text::AskTextExpired(pending, now) || pending.at != asked_text_at) {
        return;
    }
    const std::string at = pending.at;
    pending = latiddo_text::Pending{};
    asked_text_at.clear();
    const auto r = latiddo_reminders::Add(latiddo_text::kDefaultReminderText, at, true);
    const std::string reply = r.has_value()
        ? latiddo_text::ConfirmText(at, latiddo_text::kDefaultReminderText, now) + " (no me dijiste qué)"
        : "No pude guardar el recordatorio sin texto.";
    ESP_LOGI(TAG, "No answer for the reminder text: %s", reply.c_str());
    Remember(false, reply);
}

// The reminders' error messages are written for the voice model (formats, "pregúntale al
// usuario", the current time): the portal shows its own words instead
std::string ReminderError(const std::string& tool) {
    if (tool.find("ya ha pasado") != std::string::npos) {
        return "Esa hora ya ha pasado. Dime otra, por ejemplo «a las 18:00» o «mañana a las 9».";
    }
    if (tool.find("recordatorios guardados") != std::string::npos) {
        return tool;  // "Ya hay 20 recordatorios guardados. Borra alguno antes de añadir otro."
    }
    if (tool.find("un año vista") != std::string::npos) {
        return "Como mucho se puede poner un recordatorio a un año vista.";
    }
    return "No he podido guardar ese recordatorio. Prueba, por ejemplo, con «recuérdame llamar a mamá a las 18:00».";
}

void ArmAskTimer() {
    if (ask_timer == nullptr) {
        esp_timer_create_args_t args = {};
        args.callback = [](void*) { Application::GetInstance().Schedule([]() { AskTimeout(); }); };
        args.name = "latiddo_ask";
        args.dispatch_method = ESP_TIMER_TASK;
        if (esp_timer_create(&args, &ask_timer) != ESP_OK) {
            ask_timer = nullptr;
            return;
        }
    }
    esp_timer_stop(ask_timer);
    esp_timer_start_once(ask_timer, static_cast<uint64_t>(latiddo_text::kAskTextSeconds + 1) * 1000000);
}
// "¿De cuánto tiempo?" / "¿De cuántos minutos?" / "¿Qué hábito?" (0.6.6): the next sentence
// answers it ("10 min", "25", "beber agua"), within latiddo_text::kPendingSeconds
enum class Asked { kNone, kTimer, kFocus, kHabit };
Asked asked = Asked::kNone;
time_t asked_since = 0;

std::vector<uint32_t> delete_choices;  // "¿Cuál borro?": the reminder ids offered
int64_t delete_since = 0;

const char* const kDays[] = {"dom", "lun", "mar", "mié", "jue", "vie", "sáb"};
const char* const kMonths[] = {"ene", "feb", "mar", "abr", "may", "jun",
                               "jul", "ago", "sep", "oct", "nov", "dic"};

void Remember(bool mine, const std::string& text) {
    history.push_back({mine, text, static_cast<int64_t>(time(nullptr))});
    while (history.size() > static_cast<size_t>(kHistory)) {
        history.pop_front();
    }
}

std::string Clock(time_t t) {
    struct tm tm;
    localtime_r(&t, &tm);
    char buf[8];
    strftime(buf, sizeof(buf), "%H:%M", &tm);
    return buf;
}

int DayDiff(time_t t, time_t now) {
    struct tm a, b;
    localtime_r(&t, &a);
    localtime_r(&now, &b);
    a.tm_hour = b.tm_hour = 12;
    a.tm_min = b.tm_min = a.tm_sec = b.tm_sec = 0;
    a.tm_isdst = b.tm_isdst = -1;
    const double d = difftime(mktime(&a), mktime(&b)) / 86400.0;
    return static_cast<int>(d + (d >= 0 ? 0.5 : -0.5));
}

// "hoy 14:00", "mañana 09:00", "vie 27 nov 10:00"
std::string When(time_t t) {
    const time_t now = time(nullptr);
    const int days = DayDiff(t, now);
    struct tm tm;
    localtime_r(&t, &tm);
    std::string day = days == 0 ? "hoy" : days == 1 ? "mañana"
                                                    : std::string(kDays[tm.tm_wday]) + " " +
                                                          std::to_string(tm.tm_mday) + " " +
                                                          kMonths[tm.tm_mon];
    return day + " " + Clock(t);
}

// "30 s", "10 min", "1 h 30 min"
std::string Duration(int seconds) {
    if (seconds < 60) {
        return std::to_string(seconds) + " s";
    }
    const int minutes = (seconds + 30) / 60;
    if (minutes < 60) {
        return std::to_string(minutes) + " min";
    }
    const int h = minutes / 60, m = minutes % 60;
    return std::to_string(h) + " h" + (m ? " " + std::to_string(m) + " min" : "");
}

// The message of a tool result; `ok` tells whether it worked
std::string Text(const ToolResult& r, bool* ok) {
    *ok = r.has_value();
    if (!r.has_value()) {
        return r.error();
    }
    const auto* s = std::get_if<std::string>(&r.value());
    return s != nullptr ? *s : "Hecho.";
}

std::string NoDot(std::string s) {
    while (!s.empty() && (s.back() == '.' || s.back() == ' ')) {
        s.pop_back();
    }
    return s;
}

std::string ReminderLine(const latiddo_reminders::ReminderInfo& r) {
    return "• " + When(static_cast<time_t>(r.at)) + " · " + r.text;
}

std::string FocusLine() {
    const latiddo_focus::View v = latiddo_focus::GetView();
    if (v.phase == latiddo_focus::Phase::kOff) {
        return "";
    }
    if (!v.prompt.empty()) {
        return "• " + v.title + ": " + v.prompt;
    }
    int64_t left = (v.end_us - esp_timer_get_time()) / 1000000;
    if (left < 0) left = 0;
    return "• " + v.title + ": quedan " + Duration(static_cast<int>(left));
}

std::string TimerLines() {
    std::string out;
    for (const auto& t : latiddo_reminders::Timers()) {
        out += "\n• Temporizador" + (t.label.empty() ? "" : " (" + t.label + ")") + ": " +
               (t.due ? std::string("ya ha sonado") : "quedan " + Duration(static_cast<int>(t.left)));
    }
    return out;
}

Reply DeleteChosen(uint32_t id) {
    delete_choices.clear();
    bool ok = false;
    const std::string msg = Text(latiddo_reminders::Delete(static_cast<int>(id)), &ok);
    return {ok ? kOk + NoDot(msg) : msg, "delete", ""};
}

Reply Delete(const latiddo_text::Intent& in) {
    const std::string want = latiddo_text::Normalize(in.text);
    std::vector<latiddo_reminders::ReminderInfo> found;
    for (const auto& r : latiddo_reminders::Reminders()) {
        const time_t t = static_cast<time_t>(r.at);
        struct tm tm;
        localtime_r(&t, &tm);
        if (in.hour >= 0 && (tm.tm_hour != in.hour || tm.tm_min != in.minute)) {
            continue;
        }
        if (!want.empty()) {
            const std::string have = latiddo_text::Normalize(r.text);
            if (have.find(want) == std::string::npos && want.find(have) == std::string::npos) {
                continue;
            }
        }
        found.push_back(r);
    }
    if (in.hour < 0 && want.empty()) {
        found = latiddo_reminders::Reminders();
    }
    if (found.empty()) {
        return {"No encuentro ningún recordatorio así. Escribe «qué recordatorios tengo» para "
                "verlos.",
                "delete", ""};
    }
    if (found.size() == 1) {
        return DeleteChosen(found[0].id);
    }
    std::string text = "Hay varios. ¿Cuál borro? Escribe el número:";
    delete_choices.clear();
    for (size_t i = 0; i < found.size() && i < 9; i++) {
        delete_choices.push_back(found[i].id);
        text += "\n" + std::to_string(i + 1) + ") " + When(static_cast<time_t>(found[i].at)) +
                " · " + found[i].text;
    }
    delete_since = time(nullptr);
    return {text, "delete", "cual"};
}

// "beber agua" -> "Beber agua" (ASCII and the Spanish accented capitals)
std::string Capital(std::string s) {
    while (!s.empty() && (s.back() == '.' || s.back() == ' ' || s.back() == ':')) {
        s.pop_back();
    }
    size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == ':')) {
        b++;
    }
    s = s.substr(b);
    if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') {
        s[0] = static_cast<char>(s[0] - 'a' + 'A');
    } else if (s.size() >= 2 && static_cast<unsigned char>(s[0]) == 0xC3) {
        const unsigned char c = static_cast<unsigned char>(s[1]);
        if (c >= 0xA0 && c <= 0xBE && c != 0xB7) {
            s[1] = static_cast<char>(c - 0x20);  // á é í ó ú ñ ü -> Á É Í Ó Ú Ñ Ü
        }
    }
    return s;
}

// «Nuevo hábito <name>»: yes / no, every day, no notice (the rest in the portal's Hábitos)
Reply AddHabit(const std::string& said) {
    latiddo_habits::Habit h;
    h.name = Capital(said);
    h.kind = latiddo_habits::Kind::kCheck;
    h.days = latiddo_habits_rules::kAllDays;
    h.goal = 1;
    h.remind = latiddo_habits_rules::Remind::kNone;
    bool ok = false;
    const std::string msg = Text(latiddo_habits::Save(h), &ok);
    if (!ok) {
        return {msg + ".", "habit_add", ""};
    }
    return {kOk + std::string("Hábito nuevo: ") + h.name +
                ", todos los días, sin aviso. En Hábitos puedes ponerle hora o cantidad.",
            "habit_add", ""};
}


// 0.6.28: to the AI (latiddo_textchat), as if said aloud; its answer joins the history when it comes
Reply ToAi(const std::string& input) {
    std::string refusal;
    const uint32_t id = latiddo_textchat::Start(latiddo_textchat::Channel::kPortal, input, &refusal,
                                                [](const std::string& answer) {
                                                    Remember(false, answer);
                                                    ai_last = true;
                                                });
    if (id == 0) {
        return {refusal, "ai_refused", ""};
    }
    Reply r{"", "ai", ""};
    r.ai = id;
    return r;
}

// 0.6.29: the chat waits for the answer to its own question
bool LocalWaiting(time_t now) {
    return (asked != Asked::kNone && now - asked_since <= latiddo_text::kPendingSeconds) ||
           !delete_choices.empty() || !asked_text_at.empty() ||
           (pending.need != latiddo_text::Need::kNone && now - pending.since <= latiddo_text::kPendingSeconds);
}

Reply Run(const std::string& input) {
    const time_t now = time(nullptr);

    // 0.6.29: the conversation with the AI: ended or erased in words; while the AI talks, it answers
    if (latiddo_textchat::Enabled()) {
        const latiddo_text::ChatEnd e = latiddo_text::EndOfChat(input);
        if (e == latiddo_text::ChatEnd::kClear) {
            return {"", "ai_clear", ""};
        }
        if (e == latiddo_text::ChatEnd::kEnd && latiddo_textchat::Open()) {
            return {"", "ai_end", ""};
        }
        if (latiddo_textchat::Open() && ai_last) {
            latiddo_text::Pending probe = pending;  // only a look: the chat's question stays as it is
            const bool order = latiddo_text::CompleteOrder(latiddo_text::Parse(input, now, &probe));
            if (latiddo_textchat_rules::AiAnswers(true, ai_last, LocalWaiting(now), order)) {
                return ToAi(input);
            }
        }
    }

    // "¿De cuánto tiempo?" / "¿De cuántos minutos?" / "¿Qué hábito?" waits (0.6.6)
    latiddo_text::Intent answer;
    bool answered = false;
    if (asked != Asked::kNone) {
        const Asked a = asked;
        asked = Asked::kNone;
        if (now - asked_since <= latiddo_text::kPendingSeconds) {
            const std::string s = latiddo_text::Normalize(input);
            if (latiddo_text::IsCancel(input)) {  // «nada por ahora», «luego»... (0.6.8)
                return {"Vale, lo dejo.", "cancel", ""};
            }
            latiddo_text::Pending none;
            const latiddo_text::Intent other = latiddo_text::Parse(input, now, &none);
            if (a == Asked::kHabit) {
                // the name, unless the sentence is another order
                if (other.kind == Kind::kUnknown && !s.empty()) {
                    return AddHabit(input);
                }
            } else if (other.kind == Kind::kUnknown || other.kind == Kind::kEmpty ||
                       (a == Asked::kTimer && other.kind == Kind::kTimer && other.seconds == 0) ||
                       (a == Asked::kFocus && other.kind == Kind::kFocusStart && other.minutes == 0)) {
                // "10 min", "25", "50 con 10 de descanso": read with the word asked for
                answer = latiddo_text::Parse((a == Asked::kTimer ? "temporizador " : "focus ") + input, now,
                                             nullptr);
                answered = (a == Asked::kTimer && answer.kind == Kind::kTimer && answer.seconds > 0) ||
                           (a == Asked::kFocus && answer.kind == Kind::kFocusStart && answer.minutes > 0);
                if (!answered) {
                    asked = a;  // not understood: the same question again
                    asked_since = now;
                    return {a == Asked::kTimer ? "¿De cuánto tiempo? Por ejemplo: «10 min» o «1 hora»."
                                               : "¿De cuántos minutos? Por ejemplo: «25» o «50 con 10 de descanso».",
                            "ask", a == Asked::kTimer ? "tiempo" : "minutos"};
                }
            }
        }
    }

    // "¿Cuál borro?" waits: a number answers it; anything else forgets it
    if (!delete_choices.empty()) {
        const std::string s = latiddo_text::Normalize(input);
        const int n = atoi(s.c_str());
        if (now - delete_since <= latiddo_text::kPendingSeconds && n >= 1 &&
            n <= static_cast<int>(delete_choices.size()) && std::to_string(n) == s) {
            return DeleteChosen(delete_choices[n - 1]);
        }
        delete_choices.clear();
    }

    const latiddo_text::Intent in = answered ? answer : latiddo_text::Parse(input, now, &pending);
    bool ok = false;
    switch (in.kind) {
        case Kind::kEmpty:
            return {"", "", ""};
        case Kind::kCancelQuestion:
            return {"Vale, lo dejo.", "cancel", ""};
        case Kind::kReminder: {
            if (in.need == Need::kText) {
                if (!pending.at.empty()) {
                    // "recordatorio a 3 min": the text next, or "Recordatorio" after 2 min
                    asked_text_at = pending.at;
                    ArmAskTimer();
                    return {latiddo_text::AskText(pending.at, now), "ask", "texto"};
                }
                // «Recordatorio» alone (0.6.6)
                return {"¿Cuándo y qué te recuerdo? Por ejemplo: «en 10 min sacar la ropa» o «a las 18:00 "
                        "llamar a mamá».",
                        "ask", "texto"};
            }
            if (in.need == Need::kTime) {
                return {"¿A qué hora? Por ejemplo: «a las 18:00» o «mañana a las 9».", "ask", "hora"};
            }
            if (!latiddo_clock::IsValid()) {
                return {"Todavía no sé la hora (sin internet), así que no puedo guardar "
                        "recordatorios. Los temporizadores sí funcionan.",
                        "reminder", ""};
            }
            const bool answer = !asked_text_at.empty() && in.at == asked_text_at;
            asked_text_at.clear();
            const std::string msg = Text(latiddo_reminders::Add(in.text, in.at), &ok);
            if (ok && answer) {
                return {latiddo_text::ConfirmText(in.at, in.text, now), "reminder", ""};
            }
            if (!ok) {
                return {ReminderError(msg), "reminder", ""};  // never the message for the voice model
            }
            return {kOk + NoDot(msg), in.alarm ? "alarm" : "reminder", ""};
        }
        case Kind::kTimer: {
            if (in.seconds <= 0) {
                asked = Asked::kTimer;  // the next sentence answers it (0.6.6)
                asked_since = now;
                return {"¿De cuánto tiempo? Por ejemplo: «10 min» o «1 hora».", "ask", "tiempo"};
            }
            const std::string msg = Text(latiddo_reminders::StartTimer(in.seconds, in.text), &ok);
            if (!ok) {
                return {msg, "timer", ""};
            }
            return {kOk + std::string("Temporizador de ") + Duration(in.seconds) +
                        (in.text.empty() ? "" : " (" + in.text + ")") + ": suena a las " +
                        Clock(now + in.seconds),
                    "timer", ""};
        }
        case Kind::kTimerCancel: {
            const std::string msg = Text(latiddo_reminders::CancelTimer(0), &ok);
            return {ok ? kOk + NoDot(msg) : msg, "timer_cancel", ""};
        }
        case Kind::kFocusStart: {
            if (in.minutes <= 0) {
                // «Focus» alone (0.6.6): asked, as the portal's button «Focus» there starts the 25 min
                asked = Asked::kFocus;
                asked_since = now;
                return {"¿De cuántos minutos? Por ejemplo: «25» o «50 con 10 de descanso».", "ask", "minutos"};
            }
            const int work = in.minutes;
            // Not said: a fifth of the block (1-15 min), as by voice
            const int pause = in.break_minutes > 0 ? in.break_minutes
                                                   : latiddo_focus_rules::DefaultBreakMinutes(work);
            if (work > latiddo_focus::kMaxWorkMinutes || pause > latiddo_focus::kMaxBreakMinutes) {
                return {"El Focus puede durar hasta 180 minutos y el descanso hasta 60.", "focus_start", ""};
            }
            const std::string msg = Text(latiddo_focus::Start(work, pause), &ok);
            if (!ok) {
                return {msg, "focus_start", ""};
            }
            return {kOk + std::string("Focus de ") + std::to_string(work) + " min; luego " +
                        std::to_string(pause) + " de descanso. Termina a las " + Clock(now + work * 60),
                    "focus_start", ""};
        }
        case Kind::kFocusStop: {
            const bool was_on = latiddo_focus::Active();
            Text(latiddo_focus::Off(), &ok);
            return {was_on ? kOk + std::string("Focus terminado") : "No había ningún Focus en marcha.",
                    "focus_stop", ""};
        }
        case Kind::kFocusBreak:
        case Kind::kFocusBlock: {
            const std::string msg =
                Text(latiddo_focus::Next(in.kind == Kind::kFocusBreak ? "descanso" : "bloque"), &ok);
            return {ok ? kOk + NoDot(msg)
                       : std::string("No hay ningún Focus en marcha. Escribe «focus» para empezar uno."),
                    in.kind == Kind::kFocusBreak ? "focus_break" : "focus_block", ""};
        }
        case Kind::kQuiet:
            return {latiddo_buttons::Quiet() ? kOk + std::string("Hecho") : "No había nada que callar.",
                    "dismiss", ""};
        case Kind::kSilenceOn: {
            int minutes = in.minutes > 0 ? in.minutes : latiddo_silence::kDefaultMinutes;
            if (minutes > latiddo_silence::kMaxMinutes) minutes = latiddo_silence::kMaxMinutes;
            latiddo_buttons::Silence(true, minutes);
            return {kOk + std::string("Silencio durante ") + Duration(minutes * 60) +
                        ": sin pitidos hasta las " + Clock(now + minutes * 60),
                    "silence_on", ""};
        }
        case Kind::kSilenceOff:
            latiddo_buttons::Silence(false);
            return {kOk + std::string("Silencio quitado"), "silence_off", ""};
        case Kind::kVolumeUp:
        case Kind::kVolumeDown:
        case Kind::kVolumeSet: {
            const int v = in.kind == Kind::kVolumeSet
                              ? latiddo_buttons::SetVolume(in.value)
                              : latiddo_buttons::Volume(in.kind == Kind::kVolumeUp
                                                            ? latiddo_buttons::kVolumeStep
                                                            : -latiddo_buttons::kVolumeStep);
            return {kOk + std::string("Volumen ") + std::to_string(v) + " %", "volume", ""};
        }
        case Kind::kListReminders: {
            const auto list = latiddo_reminders::Reminders();
            if (list.empty()) {
                return {"No tienes recordatorios guardados.", "list", ""};
            }
            std::string text = list.size() == 1 ? "Tienes 1 recordatorio:"
                                                : "Tienes " + std::to_string(list.size()) + " recordatorios:";
            for (const auto& r : list) {
                text += "\n" + ReminderLine(r);
            }
            return {text, "list", ""};
        }
        case Kind::kToday: {
            std::string lines;
            for (const auto& r : latiddo_reminders::Ringing()) {
                lines += "\n• Sonando: " + r.text;
            }
            for (const auto& r : latiddo_reminders::Reminders()) {
                if (DayDiff(static_cast<time_t>(r.at), now) == 0) {
                    lines += "\n" + ReminderLine(r);
                }
            }
            lines += TimerLines();
            const std::string focus = FocusLine();
            if (!focus.empty()) {
                lines += "\n" + focus;
            }
            return {lines.empty() ? "Hoy no tienes nada pendiente." : "Hoy:" + lines, "today", ""};
        }
        case Kind::kTimeLeft: {
            std::string lines;
            const std::string focus = FocusLine();
            if (!focus.empty()) {
                lines += "\n" + focus;
            }
            lines += TimerLines();
            return {lines.empty() ? "No hay nada en marcha." : lines.substr(1), "time_left", ""};
        }
        case Kind::kDeleteReminder:
            return Delete(in);
        case Kind::kBattery:
            // The level kept by latiddo_power (the board reports it every second)
            return {latiddo_power::BatterySentence(), "battery", ""};
        case Kind::kWeather:
            // The last Open-Meteo data of the city chosen in the portal (latiddo_infos)
            return {latiddo_infos::WeatherSentence(), "weather", ""};
        case Kind::kClaude: {
            // the same answer as the voice tool self.claude.usage (latiddo_claude)
            latiddo_info_data::Claude c;
            const bool has = latiddo_infos::GetClaude(&c);
            return {latiddo_info_data::ClaudeSentence(has ? &c : nullptr, latiddo_infos::MonoSeconds()), "claude", ""};
        }
        case Kind::kHabitsLeft:
            // the same sentence as self.habits.today (0.6.6; with none: how to create them)
            return {Text(latiddo_habits::TodayAnswer(), &ok), "habits", ""};
        case Kind::kHabitAdd:
            if (in.text.empty()) {
                asked = Asked::kHabit;
                asked_since = now;
                return {"¿Qué hábito? Por ejemplo: «beber agua» o «meditar».", "ask", "habito"};
            }
            return AddHabit(in.text);
        case Kind::kPlay:
            // «Juega» (0.6.7): the same as by voice, one of the idle scenes at random
            if (latiddo_flight::Active()) {
                return {"En modo viaje no juego: estoy contigo en el vuelo.", "play", ""};
            }
            if (!latiddo_conversation::RequestPlay()) {
                return {"Con el Focus en marcha no juego. Si quieres, para el Focus y pídemelo otra vez.", "play", ""};
            }
            latiddo_power::WakeUp();  // the dimmed screen first, so it is seen
            // «Reflejos» (0.6.8): only the robot's button plays, never the portal
            return {kOk + std::string("¡A jugar a Reflejos! Mira a Latiddo: cuando se apaguen las cinco luces rojas, pulsa su botón."),
                    "play", ""};
        case Kind::kGreeting:
            if (latiddo_textchat::Enabled()) {
                return ToAi(input);  // 0.6.28: the user's own server: a chat with the AI
            }
            return {"¡Hola! Por escrito puedo ponerte recordatorios, temporizadores o un focus, y "
                    "decirte qué tienes hoy. Prueba con «recordatorio 10 min», «temporizador 5 min» o "
                    "«focus 25». Para charlar, háblame.",
                    "greeting", ""};
        case Kind::kUnknown:
        default:
            if (latiddo_textchat::Enabled()) {
                return ToAi(input);  // 0.6.28: what is not understood here, to the AI
            }
            return {"Eso pregúntamelo hablando 🙂 " + std::string(kHint) + "\n" +
                        latiddo_textchat_rules::kCloudText,
                    "unknown", ""};
    }
}

}  // namespace

Reply Handle(const std::string& text) {
    Reply r = Run(text);
    if (r.action == "ai_clear") {
        // 0.6.29: all gone, also this sentence; the page shows the reply as a notice
        r.text = latiddo_textchat::ClearByUser();
        return r;
    }
    if (r.action == "ai_end") {
        // 0.6.29: «adiós»: the sentence, the reply, then the grey line
        Remember(true, text);
        r.text = latiddo_textchat::EndByUser(true);
        if (r.text != latiddo_textchat_rules::kEndedText) {
            Remember(false, r.text);
        }
        return r;
    }
    if (r.action == "ai" || r.action == "ai_refused") {
        // 0.6.28: for the AI: the words never in the log (latiddo_textchat logs the length)
        ESP_LOGI(TAG, "A message for the AI: %s", r.action == "ai" ? "sent" : "not sent");
        Remember(true, text);
        if (!r.text.empty()) {
            Remember(false, r.text);
        }
        return r;
    }
    if (r.text.empty()) {
        return r;
    }
    ESP_LOGI(TAG, "\"%s\" -> %s: %s", text.c_str(), r.action.c_str(), r.text.c_str());
    Remember(true, text);
    Remember(false, r.text);
    ai_last = false;
    return r;
}

void ConversationOver(const std::string& separator) {
    ai_last = false;
    if (!separator.empty()) {
        history.push_back({false, separator, static_cast<int64_t>(time(nullptr)), true});
        while (history.size() > static_cast<size_t>(kHistory)) {
            history.pop_front();
        }
    }
}

void Clear() {
    history.clear();
    pending = latiddo_text::Pending{};
    asked = Asked::kNone;
    delete_choices.clear();
    asked_text_at.clear();
    ai_last = false;
}

std::vector<Message> History() {
    return std::vector<Message>(history.begin(), history.end());
}

}  // namespace latiddo_chat
