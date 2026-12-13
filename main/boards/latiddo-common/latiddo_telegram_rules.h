#ifndef LATIDDO_TELEGRAM_RULES_H
#define LATIDDO_TELEGRAM_RULES_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "latiddo_shopping_rules.h"
#include "latiddo_websearch_rules.h"

// Telegram (0.6.23, phase 1). Plain C++ (no ESP-IDF): tests/telegram_test.cc. latiddo_telegram keeps the
// bot's token and the allowed IDs (lnvs), asks Telegram for messages (getUpdates, long polling: Latiddo is
// not reachable from the internet) and answers; what it sends, how it reads the answers and every text of
// the bot are here.
// - Private chats only, and only the allowed IDs (up to kMaxIds). Group IDs (negative) can be saved but
//   this version does not answer in groups. Anyone else: no answer at all (only during «Averiguar mi ID»,
//   2 min from the portal, they get their ID).
// - The bot: a fixed keyboard [🛒 Lista] [🔔 Recordatorios] [⚙️ Más], and buttons on the messages
//   (callback_data, kMaxData bytes at most). The shopping list is latiddo_shopping's (the same 40 things,
//   no repeats): a button per thing marks it bought (☐/✅, as the portal), ➕ Añadir, 🧹 Quitar comprados.
//   Reminders: read only. Plain text, no parse_mode: nothing to escape but JSON.
// - Text without a button first: «¿Lo añado a la lista?» with a button. After ➕: the next text is added.
//   Both add to the store of the list the chat saw last (View): [Mercadona] → Mercadona.
// - A message that waited (Latiddo off or without internet; Telegram keeps them 24 h): answered with
//   «(llegó con retraso)».
// - The token is never shown whole (Mask), never logged, never in /api/status.
namespace latiddo_telegram_rules {

namespace shop = latiddo_shopping_rules;
using latiddo_websearch_rules::Failure;
using latiddo_websearch_rules::Request;

constexpr int kMaxIds = 5;
constexpr int kPollSeconds = 25;                          // getUpdates waits this long when there is nothing
constexpr int kPollTimeoutMs = (kPollSeconds + 10) * 1000;
constexpr int kCallTimeoutMs = 10000;                     // sendMessage, editMessageText...
constexpr int kUpdatesLimit = 10;
constexpr int64_t kLateSeconds = 120;                     // older: «(llegó con retraso)»
constexpr int kLearnSeconds = 120;                        // «Averiguar mi ID»
constexpr size_t kMaxLearned = 3;
constexpr int64_t kAddWaitSeconds = 10 * 60;              // after ➕, the next text is added
constexpr size_t kMaxAnswer = 64 * 1024;
constexpr size_t kMaxData = 64;                           // Telegram's callback_data limit
constexpr size_t kMaxLoose = 300;                         // bytes of a text kept for «¿Lo añado?»
constexpr const char* kApi = "https://api.telegram.org/bot";

// The fixed keyboard's buttons
constexpr const char* kButtonList = "🛒 Lista";
constexpr const char* kButtonReminders = "🔔 Recordatorios";
constexpr const char* kButtonMore = "⚙️ Más";

// ---- settings
// A bot token as @BotFather gives it: «123456789:AAE…» (digits, a colon, 30..50 of [A-Za-z0-9_-]). Spaces
// and a leading «bot» (copied from a URL) go. False and a Spanish reason.
bool CleanToken(const std::string& in, std::string* out, std::string* error);
// "••••••••ab12"; "" for none
std::string Mask(const std::string& token);
// «123456789, -1001234567890»: commas, semicolons or spaces between them; duplicates once; up to kMaxIds;
// "" is an empty list. False and a Spanish reason.
bool ParseIds(const std::string& in, std::vector<int64_t>* out, std::string* error);
std::string IdsText(const std::vector<int64_t>& ids);  // "123, -456"
bool HasGroups(const std::vector<int64_t>& ids);
// A private chat (positive ID) of the list: groups are not answered in this version
bool Allowed(const std::vector<int64_t>& ids, int64_t chat_id, const std::string& chat_type);

struct Stored {
    std::string token;
    std::vector<int64_t> ids;
    bool notify_reminders = true;  // the reminders' notices («Avisos» in the portal; used from 0.6.25)
    bool Ready() const { return !token.empty(); }
};
// {"action":"save",("token"),("ids"),("reminders")} | {"action":"forget"}. False (and the reason) when
// nothing is saved.
bool ApplySave(const Stored& now, const std::string& action, const std::string& token, bool has_token,
               const std::string& ids, bool has_ids, bool reminders, bool has_reminders, Stored* next,
               std::string* message);

// ---- the requests: POST https://api.telegram.org/bot<token>/<method>, a JSON body
Request Call(const std::string& token, const std::string& method, const std::string& body);
std::string UpdatesBody(int64_t offset, int timeout_s);
std::string SendBody(int64_t chat_id, const std::string& text, const std::string& markup);  // markup "": none
std::string EditBody(int64_t chat_id, int64_t message_id, const std::string& text, const std::string& markup);
std::string AnswerBody(const std::string& callback_id, const std::string& text);
std::string TypingBody(int64_t chat_id);  // sendChatAction «typing» (0.6.28: while the AI answers)

// ---- the answers
struct Update {
    int64_t update_id = 0;
    bool callback = false;            // a button on a message; else a message
    int64_t chat_id = 0;
    std::string chat_type;            // "private", "group", "supergroup", "channel"
    int64_t from_id = 0;
    std::string first_name;
    std::string username;
    int64_t date = 0;                 // a message's UTC seconds (0 for a button)
    std::string text;                 // a message's text ("" for photos, stickers...)
    int64_t message_id = 0;           // the message, or the one that has the button
    std::string callback_id;
    std::string data;                 // the button's callback_data
    std::string message_text;         // a button: the text of its message (to close an old notice)
};
// getUpdates (status 200): the updates in order. *next: the offset for the next call (the last update_id
// + 1, also for kinds that are skipped); unchanged when there are none. False when it is not an answer.
bool ParseUpdates(const std::string& body, std::vector<Update>* out, int64_t* next);
// getMe: the bot's @username and name
bool ParseMe(const std::string& body, std::string* username, std::string* name);
// sendMessage: the new message's id, 0 when not understood
int64_t ParseMessageId(const std::string& body);
// {"ok":false,"description":"Bad Request: message is not modified"...}: an edit that changed nothing
bool NotModified(const std::string& body);

// ---- a text of an allowed chat
// kChatEnd / kChatClear (0.6.29): /fin, /borrar, /nuevo: the conversation with the AI
enum class Route { kWelcome, kList, kReminders, kMore, kHelp, kAdd, kLoose, kIgnore, kReminderText, kReminderTime,
                   kChatEnd, kChatClear };
// What the next text is for, for kAddWaitSeconds after the button that asked it (a menu button still wins):
// ➕ Añadir (the list), ➕ Nuevo (a reminder's text), «Otra…» (a reminder's time)
enum class Waiting { kNone, kAdd, kReminderText, kReminderTime };
Route RouteText(const std::string& text, Waiting waiting);
inline Route RouteText(const std::string& text, bool waiting_add) {
    return RouteText(text, waiting_add ? Waiting::kAdd : Waiting::kNone);
}

// ---- the buttons on the messages (callback_data)
constexpr int kAll = -1;   // the list's filter: every store
constexpr int kAny = -2;   // only «Cualquier tienda» (things without a store)
// Creating a reminder (0.6.25): the buttons of «¿Cuándo?». kToday18 shows only before 18:00 (D7),
// kTomorrow18 after.
enum class WhenChoice { kNone, kIn10, kIn60, kToday18, kTomorrow18, kTomorrow9, kOther, kCancel };
struct Action {
    enum class Kind {
        kNone, kList, kBought, kClearBought, kAdd, kYes, kNo, kReminders, kStatus, kHelp,
        // 0.6.25, a reminder (`id` and `minute`): ✓ Hecho on a notice («d») or in the list («D»), ⏰ 10 min,
        // 🗑 (asks) and «Sí, borrar»; ➕ Nuevo; a «¿Cuándo?» button (`when`)
        kDone, kDoneInList, kSnooze, kAskDelete, kDelete, kNew, kWhen
    };
    Kind kind = Kind::kNone;
    int filter = kAll;     // kList, kBought, kClearBought, kAdd: kAll, kAny or a store's index in List::stores
    uint32_t id = 0;       // kBought: the thing; the reminder ones: the reminder
    int64_t minute = 0;    // the reminder ones: the UTC minute it was set for (an id is never mistaken)
    WhenChoice when = WhenChoice::kNone;
};
std::string Encode(const Action& a);
bool Decode(const std::string& data, Action* out);

// ---- the messages
struct Message {
    std::string text;
    std::string markup;  // JSON (reply_markup), "" none
};
// The fixed keyboard. It goes on every new message without buttons of its own: Telegram keeps the last
// keyboard sent, and a force_reply (0.6.23 before the fix) took its place until /start.
// `placeholder`: the grey text in the box ("" none).
std::string MainKeyboard(const std::string& placeholder = "");
// The shopping list: stores in the portal's order, «Cualquier tienda» last, a button per thing (to buy
// first, then the bought ones). `filter`: kAll, kAny or a store's index (one no longer there: kAll).
// `before`: what was just done («Añadido a la lista: leche.»), above it.
Message ListMessage(const shop::List& list, int filter, const std::string& before);
int ValidFilter(const shop::List& list, int filter);  // kAll for an index no longer there
// The list a chat saw last, kept by the store's name (the indices move when a store goes). ➕ and
// «¿Lo añado?» add to its store: [Todas] and [Cualquier tienda] to «Cualquier tienda».
struct ListView {
    int filter = kAll;  // kAll, kAny or a store (then `store`)
    std::string store;
};
ListView ViewOf(const shop::List& list, int filter);             // a list just shown with `filter`
int FilterOf(const shop::List& list, const ListView& v);         // its filter now (kAll when the store is gone)
std::string StoreOf(const shop::List& list, const ListView& v);  // where it adds: the store, "" «Cualquier tienda»
Message AskAdd(const std::string& store);                    // after ➕: «¿Qué añado a Mercadona?», the keyboard
// «¿Lo añado a Mercadona?» («a la lista» with store "") [✓ Añadir] [✗ No]
Message AskLoose(const std::string& text, const std::string& store);
std::string LooseKept(const std::string& text);  // what is kept of a loose text (kMaxLoose, UTF-8 safe)

struct LocalTime {
    int year = 0;
    int month = 0;   // 1..12
    int day = 0;
    int hour = 0;
    int minute = 0;
};
// «hoy 18:00», «mañana 9:05», «ayer 22:10», «vie 12 dic 10:00», «12 ene 2027 10:00»
std::string When(const LocalTime& at, const LocalTime& now);
struct ReminderLine {
    LocalTime at;
    std::string text;
    bool ringing = false;  // ended, still on Latiddo's screen
    uint32_t id = 0;
    int64_t at_utc = 0;
};
// 🔔: the ringing ones first, with [✓ Hecho]; the coming ones, each with its [🗑]; [➕ Nuevo] [🔄].
// `before`: what was just done («Borrado el recordatorio de…»), above it.
Message RemindersMessage(const std::vector<ReminderLine>& lines, const LocalTime& now, bool clock_ok,
                         const std::string& before = "");
// 🗑: «¿Borro este recordatorio?» [🗑 Sí, borrar] [No]
Message AskDelete(const ReminderLine& line, const LocalTime& now);

// ---- creating a reminder (0.6.25): ➕ Nuevo → its text → when (buttons, or «Otra…»: a time written)
constexpr int kReminderChars = 60;  // latiddo_reminders::kReminderTextChars
// The text as Latiddo will keep it: lines joined, spaces collapsed, kReminderChars characters (*cut)
std::string ReminderKept(const std::string& text, bool* cut);
Message AskReminderText();  // «¿Qué te recuerdo?», with the fixed keyboard
// «¿Cuándo te recuerdo «…»?» [En 10 min] [En 1 h] / [Hoy 18:00 | Mañana 18:00] [Mañana 9:00] / [Otra…] [✗ Cancelar]
Message AskWhen(const std::string& text, bool cut, const LocalTime& now);
Message AskOtherTime(const std::string& text);  // after «Otra…»: «Escribe la hora: 18:30 o 24/12 18:30»
// A «¿Cuándo?» button: *at "YYYY-MM-DD HH:MM" (Latiddo's own format), or *minutes from now. False and why.
bool ResolveWhen(WhenChoice choice, const LocalTime& now, std::string* at, int* minutes, std::string* error);
// «18:30» (today; tomorrow when it has passed, D8) or «24/12 18:30» (this year; the next one when it has
// passed). Nothing else. False and how to write it.
bool ParseWhen(const std::string& text, const LocalTime& now, std::string* at, std::string* error);
std::string AtText(const LocalTime& t);  // "2026-12-24 18:30"

// ---- reminder notices (0.6.25): sent to every allowed private chat when one rings
enum class CloseHow { kNone, kTelegram, kLatiddo, kSnoozed, kDeleted, kGone };
struct Closed {
    CloseHow how = CloseHow::kNone;
    LocalTime when;          // when it happened
    std::string who;         // kTelegram: who pressed it, with more than one ID (D2); "" else
    LocalTime snooze_at;     // kSnoozed: the new time
};
struct Notice {
    uint32_t id = 0;         // the reminder; 0 with `test`
    int64_t at = 0;          // UTC seconds it was set for
    std::string text;
    bool missed = false;     // it ended while Latiddo was off (D5)
    bool test = false;       // «Enviar aviso de prueba» from the portal (D11)
    int64_t rang = 0;        // UTC seconds it started ringing
    int dropped = 0;         // notices dropped before it (the queue was full): said in it
    Closed closed;           // closed before it could be sent: sent closed, without buttons (D4)
    std::vector<int64_t> sent_to;  // chats that have it already
};
// «🔔 Recordatorio · 18:00 / texto» [✓ Hecho] [⏰ 10 min]; «(Latiddo estaba apagado)»; «(sin conexión:
// enviado a las 18:07)» when `now` is more than kLateSeconds after `rang`; closed: its line, no buttons
Message NoticeMessage(const Notice& n, const LocalTime& at, const LocalTime& now, bool late);
std::string ClosedLine(const Closed& c, const LocalTime& now);  // «✅ Hecho desde Telegram · 18:02»...
// A sent notice, closed: its text, a blank line and ClosedLine (sent again without buttons)
std::string ClosedText(const std::string& sent, const Closed& c, const LocalTime& now);
std::string SnoozedToast(const LocalTime& at, const LocalTime& now);  // «⏰ Te lo recuerdo a las 18:12»
constexpr const char* kGoneToast = "Este recordatorio ya no está";
constexpr int kSnoozeMinutes = 10;  // ⏰ 10 min
// Closed::who from the first name of who pressed ✓ (short: 20 characters, «…» when cut)
std::string Who(const std::string& first_name);

// The notices and closings waiting for the task (a mutex around it in latiddo_telegram)
class Outbox {
public:
    static constexpr size_t kMaxNotices = 5;   // more: the oldest goes (counted in the next one)
    static constexpr size_t kMaxClosings = 10;
    struct Closing {
        uint32_t id = 0;
        int64_t minute = 0;  // UTC minute it was set for
        Closed closed;
    };
    void Notify(const Notice& n);
    // A reminder closed: a notice of it still waiting is sent closed (D4); the messages already sent are
    // edited (the closing waits for the task)
    void Close(uint32_t id, int64_t at, const Closed& c);
    bool FrontNotice(Notice* out) const;
    void SentTo(uint32_t id, int64_t at, int64_t chat);  // the front notice (when it is still that one)
    void PopNotice(uint32_t id, int64_t at);             // the front notice, when it is still that one
    bool FrontClosing(Closing* out) const;
    void PopClosing();
    size_t Notices() const { return notices_.size(); }
    size_t Closings() const { return closings_.size(); }

private:
    std::vector<Notice> notices_;
    std::vector<Closing> closings_;
};

// The notices sent, to edit them when the reminder closes (the task only; lost on a restart: a button of
// an older one gets kGoneToast)
class SentNotices {
public:
    static constexpr size_t kMax = 30;
    struct Sent {
        uint32_t id = 0;
        int64_t minute = 0;
        int64_t chat = 0;
        int64_t message = 0;
        std::string text;
    };
    void Add(const Sent& s);  // the oldest goes when full
    std::vector<Sent> Take(uint32_t id, int64_t minute);  // and forgotten
    bool Has(int64_t chat, int64_t message) const;
    size_t Size() const { return sent_.size(); }

private:
    std::vector<Sent> sent_;
};

Message MoreMessage();
struct StatusInfo {
    std::string version;
    std::string board;
    std::string state;      // «Reposo», «Hablando»...
    std::string battery;    // «78 % · cargando», «Sin batería · por USB», "" unknown
    std::string ssid;
    int rssi = 0;
    std::string ip;
    int64_t uptime_s = 0;
    int pending = 0;
    int bought = 0;
    int reminders = -1;     // -1: unknown
};
std::string StatusText(const StatusInfo& s);
std::string Uptime(int64_t seconds);  // «3 min», «2 h 5 min», «1 d 4 h»
// ai (0.6.28): the user's own AI server, where a loose text goes to the AI; else «¿Lo añado?» and what
// the chat with the AI needs
std::string HelpText(bool ai);
std::string AiNoAnswer();  // no answer from the AI in time (the robot busy, or restarted)
Message Welcome(const std::string& first_name);
std::string LearnReply(int64_t id);
std::string LateNote();  // added to an answer to a message that waited more than kLateSeconds
std::string BoughtToast(const std::string& text, bool bought);

// Why Telegram failed, for the portal (`code`: the HTTP status for kHttp)
std::string FailText(Failure f, int code);

// ---- the portal (GET /api/telegram), never the token
struct Learned {
    int64_t id = 0;
    std::string name;
    std::string username;
};
struct View {
    Stored stored;
    std::string bot;            // «@mi_latiddo_bot», "" not known yet
    std::string state;          // "off", "starting", "ok", "error"
    std::string state_message;
    std::string test_state;     // "", "running", "ok", "error"
    std::string test_message;
    int learn_left_s = 0;
    std::vector<Learned> learned;
};
std::string PortalJson(const View& v);

}  // namespace latiddo_telegram_rules

#endif  // LATIDDO_TELEGRAM_RULES_H
