#ifndef LATIDDO_TEXT_H
#define LATIDDO_TEXT_H

#include <ctime>
#include <string>

// Text interpreter of the Latiddo boards, WITHOUT AI: one Spanish sentence -> one intent
// (reminder, timer, Focus, buttons, questions). Plain C++ (no ESP-IDF), so it is unit-tested on
// the PC (tests/text_test.cc) and reused by every text channel: web portal chat, USB, Desk, MCP.
// It only understands; latiddo_chat runs the intent with the same modules as the voice and the
// buttons and writes the answer.
//
// Dates and times are local (the TZ rule of latiddo_clock); "now" is passed in, so the result
// does not depend on the clock of the machine running the tests.
namespace latiddo_text {

enum class Kind {
    kEmpty,           // nothing written
    kUnknown,         // chat, questions...: "pregúntamelo hablando"
    kReminder,        // text + at, or a question (need)
    kTimer,           // seconds (0: how long was not understood), label
    kTimerCancel,
    kFocusStart,      // minutes, break_minutes (0: the defaults)
    kFocusStop,
    kFocusBreak,      // "descanso": the break now
    kFocusBlock,      // "otro bloque"
    kQuiet,           // "calla": what the main button does with an alert / while talking
    kSilenceOn,       // minutes (0: the default)
    kSilenceOff,
    kVolumeUp,
    kVolumeDown,
    kVolumeSet,       // value 0-100
    kListReminders,
    kToday,
    kTimeLeft,        // Focus and timers
    kDeleteReminder,  // text and / or hour:minute to find it (both empty: ask which)
    kCancelQuestion,  // "nada", "déjalo" while a question waits
    kBattery,         // "¿cuánta batería te queda?", "batería", "¿estás cargando?"
    kWeather,         // "¿qué tiempo hace?", "¿llueve?", "temperatura"
    kGreeting,        // only a greeting: "hola", "buenas tardes", "¿qué tal estás?"
    kClaude,          // "claude", "¿cuánto claude me queda?", "uso de claude"
    kHabitsLeft,      // "¿qué hábitos me quedan?", "mis hábitos" (0.6.6)
    kHabitAdd,        // "nuevo hábito beber agua": text = the name ("" = ask which, 0.6.6)
    kPlay,            // "juega", "a jugar", "entretente": an idle scene at random (0.6.7)
};

enum class Need { kNone, kTime, kText };

// A reminder that waits for its time ("¿A qué hora?") or its text ("¿Qué te recuerdo?"), or both
// ("¿Cuándo y qué te recuerdo?": kText with no `at`; the answer may bring the time, the text or
// both, 0.6.6). Kept
// by the caller between two sentences; Parse() fills and uses it. Older than kPendingSeconds:
// forgotten.
constexpr int kPendingSeconds = 10 * 60;
// "¿Qué te recuerdo a las 14:19?" without an answer for this long: saved as "Recordatorio"
constexpr int kAskTextSeconds = 2 * 60;
constexpr const char* kDefaultReminderText = "Recordatorio";
struct Pending {
    Need need = Need::kNone;
    std::string text;      // known text (need = kTime)
    std::string at;        // known "YYYY-MM-DD HH:MM" (need = kText)
    time_t since = 0;
};

struct Intent {
    Kind kind = Kind::kUnknown;
    Need need = Need::kNone;  // kReminder: missing time or text (then at / text are empty)
    std::string text;         // reminder text, timer label, text to find a reminder by
    std::string at;           // reminder: "YYYY-MM-DD HH:MM", local time
    bool alarm = false;       // reminder from "alarma" / "despiértame"
    int seconds = 0;          // timer
    int minutes = 0;          // Focus block, silence
    int break_minutes = 0;    // Focus break
    int value = 0;            // volume
    int hour = -1;            // kDeleteReminder by time
    int minute = -1;
};

// One sentence at "now" (UTC seconds). `pending` (may be null) is read and updated.
Intent Parse(const std::string& input, time_t now, Pending* pending);

// Lower case, no accents ("Mañana Á" -> "manana a"), for comparing texts
std::string Normalize(const std::string& s);

// The answer to a question of the chat drops it (0.6.8): «nada», «nada por ahora», «déjalo», «no»,
// «no, gracias», «cancela», «olvídalo», «luego», «mejor luego», «ahora no», «en otro momento»: only
// such words, at least one that says no or later. Never the text of a reminder or a habit's name.
bool IsCancel(const std::string& input);

// 0.6.29, the written chat with the AI: a sentence that ends the conversation («adiós», «hasta
// luego», «nada más», «terminar», «/fin») or erases it («borra la conversación», «empezar de cero»,
// «/borrar», «/nuevo»). Only such words (and «gracias», «vale»...); never inside a longer sentence.
enum class ChatEnd { kNone, kEnd, kClear };
ChatEnd EndOfChat(const std::string& input);

// 0.6.29: an order the chat carries out at once, with all it needs (a reminder with its time, a
// timer with its length, «focus 25», «silencio», «qué tengo hoy»...): it stays local also while the
// AI is talking with the user. Not: a greeting, «no / nada / luego», what is not understood, or an
// order that would ask what is missing («recordatorio» alone, «temporizador» alone).
bool CompleteOrder(const Intent& in);

// The chat's words around a reminder whose text is asked ("YYYY-MM-DD HH:MM", local time):
// "¿Qué te recuerdo a las 14:19?" / "... mañana a las 9:00?" / "... el 25/11 a las 9:00?"
std::string AskText(const std::string& at, time_t now);
// "Vale, a las 14:19 te recuerdo «apagar lavadora»" (the same day forms)
std::string ConfirmText(const std::string& at, const std::string& text, time_t now);
// The question for the text has waited kAskTextSeconds: save it as kDefaultReminderText
bool AskTextExpired(const Pending& p, time_t now);

}  // namespace latiddo_text

#endif  // LATIDDO_TEXT_H
