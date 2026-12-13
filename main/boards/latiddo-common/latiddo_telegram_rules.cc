#include "latiddo_telegram_rules.h"

#include <cmath>
#include <cstdio>

#include "latiddo_json.h"

namespace latiddo_telegram_rules {

namespace ws = latiddo_websearch_rules;

namespace {

std::string Trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) b--;
    return s.substr(a, b - a);
}

std::string LowerAscii(std::string s) {
    for (auto& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    // the accented capitals of the menu words: «MÁS»
    size_t at = 0;
    while ((at = s.find("\xC3\x81", at)) != std::string::npos) s.replace(at, 2, "\xC3\xA1");
    return s;
}

std::string JsonString(const std::string& s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    return out + "\"";
}

std::string Num(int64_t n) {
    char buf[24];
    snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(n));
    return buf;
}

int64_t ToInt(double d) {
    return static_cast<int64_t>(std::llround(d));
}

int64_t IntOf(const latiddo_json::Value* v, const char* key) {
    double d = 0;
    return v != nullptr && v->Number(key, &d) ? ToInt(d) : 0;
}

std::string StringOf(const latiddo_json::Value* v, const char* key) {
    std::string s;
    return v != nullptr && v->String(key, &s) ? s : "";
}

// ---- inline keyboards
struct Button {
    std::string text;
    std::string data;
};
using Row = std::vector<Button>;

std::string Inline(const std::vector<Row>& rows) {
    std::string out = "{\"inline_keyboard\":[";
    bool first_row = true;
    for (const auto& row : rows) {
        if (row.empty()) continue;
        out += first_row ? "[" : ",[";
        first_row = false;
        for (size_t i = 0; i < row.size(); i++) {
            out += (i ? ",{\"text\":" : "{\"text\":") + JsonString(row[i].text) +
                   ",\"callback_data\":" + JsonString(row[i].data) + "}";
        }
        out += "]";
    }
    return out + "]}";
}

std::string Data(Action::Kind kind, int filter = kAll, uint32_t id = 0) {
    Action a;
    a.kind = kind;
    a.filter = filter;
    a.id = id;
    return Encode(a);
}

std::string ReminderData(Action::Kind kind, uint32_t id, int64_t at_utc) {
    Action a;
    a.kind = kind;
    a.id = id;
    a.minute = at_utc / 60;
    return Encode(a);
}

std::string WhenData(WhenChoice when) {
    Action a;
    a.kind = Action::Kind::kWhen;
    a.when = when;
    return Encode(a);
}

// ---- days, for When()
int64_t DaysFromCivil(int y, int m, int d) {  // days since 1970-01-01 (Howard Hinnant's algorithm)
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

LocalTime CivilFromDays(int64_t z) {  // the inverse (Howard Hinnant's algorithm); hour and minute 0
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    LocalTime t;
    t.day = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
    t.month = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
    t.year = static_cast<int>(yoe + era * 400 + (t.month <= 2));
    return t;
}

int DaysInMonth(int year, int month) {
    static const int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) return 0;
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return month == 2 && leap ? 29 : kDays[month - 1];
}

int64_t MinuteOf(const LocalTime& t) {  // to compare two local times
    return DaysFromCivil(t.year, t.month, t.day) * 1440 + t.hour * 60 + t.minute;
}

LocalTime DayAt(const LocalTime& day, int days_later, int hour, int minute) {
    LocalTime t = CivilFromDays(DaysFromCivil(day.year, day.month, day.day) + days_later);
    t.hour = hour;
    t.minute = minute;
    return t;
}

bool SameDay(const LocalTime& a, const LocalTime& b) {
    return a.year == b.year && a.month == b.month && a.day == b.day;
}

// The first `max` characters (not bytes) of UTF-8 text
std::string CutChars(const std::string& s, size_t max, bool* cut) {
    size_t chars = 0;
    for (size_t i = 0; i < s.size(); i++) {
        if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) {
            if (chars == max) {
                if (cut != nullptr) *cut = true;
                return s.substr(0, i);
            }
            chars++;
        }
    }
    if (cut != nullptr) *cut = false;
    return s;
}

// A button's label with a reminder's text: short, «…» when cut
std::string Short(const std::string& s, size_t max) {
    bool cut = false;
    const std::string out = CutChars(s, max, &cut);
    return cut ? out + "…" : out;
}

const char* const kWeekdays[] = {"dom", "lun", "mar", "mié", "jue", "vie", "sáb"};
const char* const kMonths[] = {"ene", "feb", "mar", "abr", "may", "jun", "jul", "ago", "sep", "oct", "nov", "dic"};

std::string Clock(const LocalTime& t) {
    char buf[16];
    snprintf(buf, sizeof(buf), "%d:%02d", t.hour, t.minute);
    return buf;
}

// The groups of the list: the user's stores in order, then «Cualquier tienda» (and stores no longer there)
struct Group {
    std::string name;  // "" = «Cualquier tienda»
    int filter = kAny;
    std::vector<const shop::Item*> items;  // to buy first, then bought
    int pending = 0;
    int bought = 0;
};

std::vector<Group> Groups(const shop::List& list) {
    std::vector<Group> groups;
    for (size_t k = 0; k < list.stores.size(); k++) {
        Group g;
        g.name = list.stores[k];
        g.filter = static_cast<int>(k);
        groups.push_back(g);
    }
    groups.push_back(Group());
    for (int pass = 0; pass < 2; pass++) {  // to buy, then bought
        for (const auto& i : list.items) {
            if (i.bought != (pass == 1)) continue;
            Group* g = &groups.back();
            for (size_t k = 0; k < list.stores.size(); k++) {
                if (list.stores[k] == i.store) {
                    g = &groups[k];
                    break;
                }
            }
            g->items.push_back(&i);
            (i.bought ? g->bought : g->pending)++;
        }
    }
    return groups;
}

std::string GroupTitle(const Group& g) {
    return g.name.empty() ? shop::kAnyStoreTitle : g.name;
}

std::string Count(int pending, int bought) {
    std::string out = pending == 0 ? "Nada por comprar" : std::to_string(pending) + " por comprar";
    if (bought > 0) out += " · " + std::to_string(bought) + (bought == 1 ? " comprada" : " compradas");
    return out;
}

std::string Signal(int rssi) {
    return rssi >= -55 ? "muy buena" : rssi >= -67 ? "buena" : rssi >= -75 ? "regular" : "débil";
}

// The first `max` bytes, not cutting a UTF-8 character
std::string CutBytes(const std::string& s, size_t max) {
    if (s.size() <= max) return s;
    size_t n = max;
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) n--;
    return s.substr(0, n);
}

}  // namespace

// ---------------------------------------------------------------- settings

bool CleanToken(const std::string& in, std::string* out, std::string* error) {
    std::string t;
    for (char c : in) {
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') t += c;
    }
    if (t.size() > 3 && (t.compare(0, 3, "bot") == 0 || t.compare(0, 3, "Bot") == 0) && t[3] >= '0' && t[3] <= '9') {
        t = t.substr(3);  // copied from https://api.telegram.org/bot<token>/…
    }
    const size_t colon = t.find(':');
    bool ok = colon != std::string::npos && colon >= 5 && colon <= 15;
    for (size_t i = 0; ok && i < colon; i++) {
        ok = t[i] >= '0' && t[i] <= '9';
    }
    if (ok) {
        const size_t rest = t.size() - colon - 1;
        ok = rest >= 30 && rest <= 50;
        for (size_t i = colon + 1; ok && i < t.size(); i++) {
            const char c = t[i];
            ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
        }
    }
    if (!ok) {
        *error = t.empty() ? "Pega el token del bot (te lo da @BotFather)."
                           : "El token no parece completo: cópialo entero de @BotFather (números, dos puntos y letras).";
        return false;
    }
    *out = t;
    return true;
}

std::string Mask(const std::string& token) {
    return ws::MaskKey(token);
}

bool ParseIds(const std::string& in, std::vector<int64_t>* out, std::string* error) {
    std::vector<int64_t> ids;
    std::string piece;
    auto take = [&]() -> bool {
        if (piece.empty()) return true;
        const std::string p = piece;
        piece.clear();
        size_t i = p[0] == '-' ? 1 : 0;
        const size_t digits = p.size() - i;
        bool ok = digits >= 1 && digits <= 16;
        int64_t v = 0;
        for (; ok && i < p.size(); i++) {
            ok = p[i] >= '0' && p[i] <= '9';
            if (ok) v = v * 10 + (p[i] - '0');
        }
        if (!ok || v == 0) {
            *error = "«" + CutBytes(p, 24) + "» no es un ID: son números (los de grupo empiezan por -).";
            return false;
        }
        if (p[0] == '-') v = -v;
        for (int64_t have : ids) {
            if (have == v) return true;
        }
        ids.push_back(v);
        return true;
    };
    for (char c : in) {
        if (c == ',' || c == ';' || c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            if (!take()) return false;
        } else {
            piece += c;
        }
    }
    if (!take()) return false;
    if (static_cast<int>(ids.size()) > kMaxIds) {
        *error = "Como mucho " + std::to_string(kMaxIds) + " IDs.";
        return false;
    }
    *out = ids;
    return true;
}

std::string IdsText(const std::vector<int64_t>& ids) {
    std::string out;
    for (int64_t id : ids) out += (out.empty() ? "" : ", ") + Num(id);
    return out;
}

bool HasGroups(const std::vector<int64_t>& ids) {
    for (int64_t id : ids) {
        if (id < 0) return true;
    }
    return false;
}

bool Allowed(const std::vector<int64_t>& ids, int64_t chat_id, const std::string& chat_type) {
    if (chat_type != "private" || chat_id <= 0) return false;
    for (int64_t id : ids) {
        if (id == chat_id) return true;
    }
    return false;
}

bool ApplySave(const Stored& now, const std::string& action, const std::string& token, bool has_token,
               const std::string& ids, bool has_ids, bool reminders, bool has_reminders, Stored* next,
               std::string* message) {
    if (action == "forget") {
        *next = Stored();
        *message = "Quitado: Latiddo ya no usa Telegram.";
        return true;
    }
    if (action != "save") {
        *message = "Acción desconocida.";
        return false;
    }
    Stored n = now;
    if (has_token && !Trim(token).empty()) {
        if (!CleanToken(token, &n.token, message)) return false;
    }
    if (has_ids) {
        if (!ParseIds(ids, &n.ids, message)) return false;
    }
    if (has_reminders) n.notify_reminders = reminders;
    if (n.token.empty()) {
        *message = "Falta el token del bot: créalo en Telegram con @BotFather.";
        return false;
    }
    *next = n;
    bool people = false;
    for (int64_t id : n.ids) people = people || id > 0;
    *message = people ? "Guardado: Latiddo contesta en tu bot de Telegram."
                      : "Guardado. Ahora pulsa «Averiguar mi ID» y escríbele a tu bot.";
    if (HasGroups(n.ids)) {
        *message += " Los grupos (IDs negativos) quedan guardados, pero esta versión solo contesta en chats privados.";
    }
    return true;
}

// ---------------------------------------------------------------- requests

Request Call(const std::string& token, const std::string& method, const std::string& body) {
    Request r;
    r.method = "POST";
    r.url = std::string(kApi) + token + "/" + method;
    r.headers.push_back({"Content-Type", "application/json"});
    r.body = body;
    return r;
}

std::string UpdatesBody(int64_t offset, int timeout_s) {
    return "{\"offset\":" + Num(offset) + ",\"timeout\":" + std::to_string(timeout_s) + ",\"limit\":" +
           std::to_string(kUpdatesLimit) + ",\"allowed_updates\":[\"message\",\"callback_query\"]}";
}

std::string SendBody(int64_t chat_id, const std::string& text, const std::string& markup) {
    std::string out = "{\"chat_id\":" + Num(chat_id) + ",\"text\":" + JsonString(text) +
                      ",\"link_preview_options\":{\"is_disabled\":true}";
    if (!markup.empty()) out += ",\"reply_markup\":" + markup;
    return out + "}";
}

std::string EditBody(int64_t chat_id, int64_t message_id, const std::string& text, const std::string& markup) {
    std::string out = "{\"chat_id\":" + Num(chat_id) + ",\"message_id\":" + Num(message_id) +
                      ",\"text\":" + JsonString(text) + ",\"link_preview_options\":{\"is_disabled\":true}";
    if (!markup.empty()) out += ",\"reply_markup\":" + markup;
    return out + "}";
}

std::string TypingBody(int64_t chat_id) {
    return "{\"chat_id\":" + Num(chat_id) + ",\"action\":\"typing\"}";
}

std::string AnswerBody(const std::string& callback_id, const std::string& text) {
    std::string out = "{\"callback_query_id\":" + JsonString(callback_id);
    if (!text.empty()) out += ",\"text\":" + JsonString(CutBytes(text, 190));
    return out + "}";
}

// ---------------------------------------------------------------- answers

bool ParseUpdates(const std::string& body, std::vector<Update>* out, int64_t* next) {
    out->clear();
    latiddo_json::Value root;
    if (!latiddo_json::Parse(body, &root) || !root.IsObject()) return false;
    const latiddo_json::Value* ok = root.Get("ok");
    const latiddo_json::Value* result = root.Get("result");
    if (ok == nullptr || ok->type != latiddo_json::Value::Type::kBool || !ok->boolean || result == nullptr ||
        !result->IsArray()) {
        return false;
    }
    for (const auto& u : result->array) {
        double id = 0;
        if (!u.Number("update_id", &id)) continue;
        const int64_t update_id = ToInt(id);
        if (update_id + 1 > *next) *next = update_id + 1;
        Update up;
        up.update_id = update_id;
        const latiddo_json::Value* msg = u.Get("message");
        const latiddo_json::Value* cb = u.Get("callback_query");
        const latiddo_json::Value* from = nullptr;
        if (msg != nullptr && msg->IsObject()) {
            const latiddo_json::Value* chat = msg->Get("chat");
            if (chat == nullptr || !chat->IsObject()) continue;
            up.chat_id = IntOf(chat, "id");
            up.chat_type = StringOf(chat, "type");
            up.message_id = IntOf(msg, "message_id");
            up.date = IntOf(msg, "date");
            up.text = StringOf(msg, "text");
            from = msg->Get("from");
        } else if (cb != nullptr && cb->IsObject()) {
            const latiddo_json::Value* m = cb->Get("message");
            const latiddo_json::Value* chat = m != nullptr ? m->Get("chat") : nullptr;
            if (chat == nullptr || !chat->IsObject()) continue;  // a button of an inline message: not ours
            up.callback = true;
            up.chat_id = IntOf(chat, "id");
            up.chat_type = StringOf(chat, "type");
            up.message_id = IntOf(m, "message_id");
            up.callback_id = StringOf(cb, "id");
            up.data = StringOf(cb, "data");
            up.message_text = StringOf(m, "text");
            from = cb->Get("from");
        } else {
            continue;  // another kind: skipped, but the offset goes past it
        }
        if (from != nullptr && from->IsObject()) {
            up.from_id = IntOf(from, "id");
            up.first_name = StringOf(from, "first_name");
            up.username = StringOf(from, "username");
        }
        out->push_back(up);
    }
    return true;
}

bool ParseMe(const std::string& body, std::string* username, std::string* name) {
    latiddo_json::Value root;
    if (!latiddo_json::Parse(body, &root)) return false;
    const latiddo_json::Value* r = root.Get("result");
    if (r == nullptr || !r->IsObject() || !r->String("username", username)) return false;
    if (!r->String("first_name", name)) name->clear();
    return true;
}

int64_t ParseMessageId(const std::string& body) {
    latiddo_json::Value root;
    if (!latiddo_json::Parse(body, &root)) return 0;
    return IntOf(root.Get("result"), "message_id");
}

bool NotModified(const std::string& body) {
    return body.find("message is not modified") != std::string::npos;
}

// ---------------------------------------------------------------- routing

Route RouteText(const std::string& text, Waiting waiting) {
    const std::string t = Trim(text);
    if (t.empty()) return Route::kIgnore;
    if (t == kButtonList) return Route::kList;
    if (t == kButtonReminders) return Route::kReminders;
    if (t == kButtonMore) return Route::kMore;
    if (t[0] == '/') {
        std::string cmd = LowerAscii(t);
        const size_t end = cmd.find_first_of(" @");
        if (end != std::string::npos) cmd.resize(end);
        if (cmd == "/lista") return Route::kList;
        if (cmd == "/recordatorios") return Route::kReminders;
        if (cmd == "/mas" || cmd == "/más") return Route::kMore;
        if (cmd == "/ayuda" || cmd == "/help") return Route::kHelp;
        if (cmd == "/fin") return Route::kChatEnd;                           // 0.6.29
        if (cmd == "/borrar" || cmd == "/nuevo") return Route::kChatClear;  // 0.6.29
        return Route::kWelcome;  // /start, /menu and anything else
    }
    // the menu's words, with or without their emoji: «⚙ Más», «lista», «MÁS»
    size_t a = 0;
    while (a < t.size() && !((t[a] >= 'a' && t[a] <= 'z') || (t[a] >= 'A' && t[a] <= 'Z'))) a++;
    const std::string w = LowerAscii(Trim(t.substr(a)));
    if (w == "lista") return Route::kList;
    if (w == "recordatorios") return Route::kReminders;
    if (w == "más" || w == "mas") return Route::kMore;
    if (w == "ayuda") return Route::kHelp;
    if (w == "menú" || w == "menu" || w == "hola" || w == "inicio") return Route::kWelcome;
    switch (waiting) {
        case Waiting::kAdd: return Route::kAdd;
        case Waiting::kReminderText: return Route::kReminderText;
        case Waiting::kReminderTime: return Route::kReminderTime;
        default: return Route::kLoose;
    }
}

// ---------------------------------------------------------------- callback_data

std::string Encode(const Action& a) {
    const std::string f = std::to_string(a.filter);
    switch (a.kind) {
        case Action::Kind::kList: return "l:" + f;
        case Action::Kind::kBought: return "b:" + std::to_string(a.id) + ":" + f;
        case Action::Kind::kClearBought: return "c:" + f;
        case Action::Kind::kAdd: return "a:" + f;
        case Action::Kind::kYes: return "y";
        case Action::Kind::kNo: return "n";
        case Action::Kind::kReminders: return "r";
        case Action::Kind::kStatus: return "s";
        case Action::Kind::kHelp: return "h";
        case Action::Kind::kNew: return "N";
        case Action::Kind::kDone:
        case Action::Kind::kDoneInList:
        case Action::Kind::kSnooze:
        case Action::Kind::kAskDelete:
        case Action::Kind::kDelete: {
            const char* k = a.kind == Action::Kind::kDone         ? "d:"
                            : a.kind == Action::Kind::kDoneInList ? "D:"
                            : a.kind == Action::Kind::kSnooze     ? "z:"
                            : a.kind == Action::Kind::kAskDelete  ? "x:"
                                                                  : "X:";
            return k + std::to_string(a.id) + ":" + Num(a.minute);
        }
        case Action::Kind::kWhen:
            switch (a.when) {
                case WhenChoice::kIn10: return "w:10";
                case WhenChoice::kIn60: return "w:60";
                case WhenChoice::kToday18: return "w:t18";
                case WhenChoice::kTomorrow18: return "w:m18";
                case WhenChoice::kTomorrow9: return "w:m9";
                case WhenChoice::kOther: return "w:o";
                case WhenChoice::kCancel: return "w:c";
                default: return "";
            }
        default: return "";
    }
}

namespace {

// A whole decimal number (an optional «-»), at most `max_digits` digits
bool ReadInt(const std::string& s, int64_t* out, size_t max_digits) {
    size_t i = !s.empty() && s[0] == '-' ? 1 : 0;
    if (s.size() == i || s.size() - i > max_digits) return false;
    int64_t v = 0;
    for (; i < s.size(); i++) {
        if (s[i] < '0' || s[i] > '9') return false;
        v = v * 10 + (s[i] - '0');
    }
    *out = s[0] == '-' ? -v : v;
    return true;
}

bool ReadFilter(const std::string& s, int* out) {
    int64_t v = 0;
    if (!ReadInt(s, &v, 3) || v < kAny || v >= shop::kMaxStores) return false;
    *out = static_cast<int>(v);
    return true;
}

}  // namespace

bool Decode(const std::string& data, Action* out) {
    *out = Action();
    if (data.empty() || data.size() > kMaxData) return false;
    if (data.size() == 1) {
        switch (data[0]) {
            case 'y': out->kind = Action::Kind::kYes; return true;
            case 'n': out->kind = Action::Kind::kNo; return true;
            case 'r': out->kind = Action::Kind::kReminders; return true;
            case 's': out->kind = Action::Kind::kStatus; return true;
            case 'h': out->kind = Action::Kind::kHelp; return true;
            case 'N': out->kind = Action::Kind::kNew; return true;
            default: return false;
        }
    }
    if (data.size() < 3 || data[1] != ':') return false;
    const std::string rest = data.substr(2);
    Action a;
    if (data[0] == 'w') {
        static const struct {
            const char* code;
            WhenChoice when;
        } kCodes[] = {{"10", WhenChoice::kIn10},       {"60", WhenChoice::kIn60},      {"t18", WhenChoice::kToday18},
                      {"m18", WhenChoice::kTomorrow18}, {"m9", WhenChoice::kTomorrow9}, {"o", WhenChoice::kOther},
                      {"c", WhenChoice::kCancel}};
        for (const auto& c : kCodes) {
            if (rest == c.code) {
                out->kind = Action::Kind::kWhen;
                out->when = c.when;
                return true;
            }
        }
        return false;
    }
    if (data[0] == 'd' || data[0] == 'D' || data[0] == 'z' || data[0] == 'x' || data[0] == 'X') {
        const size_t colon = rest.find(':');
        int64_t id = 0, minute = 0;
        if (colon == std::string::npos || !ReadInt(rest.substr(0, colon), &id, 10) || id <= 0 || id > 0xFFFFFFFFLL ||
            !ReadInt(rest.substr(colon + 1), &minute, 10) || minute <= 0) {
            return false;
        }
        a.kind = data[0] == 'd'   ? Action::Kind::kDone
                 : data[0] == 'D' ? Action::Kind::kDoneInList
                 : data[0] == 'z' ? Action::Kind::kSnooze
                 : data[0] == 'x' ? Action::Kind::kAskDelete
                                  : Action::Kind::kDelete;
        a.id = static_cast<uint32_t>(id);
        a.minute = minute;
        *out = a;
        return true;
    }
    switch (data[0]) {
        case 'l': a.kind = Action::Kind::kList; break;
        case 'c': a.kind = Action::Kind::kClearBought; break;
        case 'a': a.kind = Action::Kind::kAdd; break;
        case 'b': {
            const size_t colon = rest.find(':');
            int64_t id = 0;
            if (colon == std::string::npos || !ReadInt(rest.substr(0, colon), &id, 10) || id <= 0 || id > 0xFFFFFFFFLL ||
                !ReadFilter(rest.substr(colon + 1), &a.filter)) {
                return false;
            }
            a.kind = Action::Kind::kBought;
            a.id = static_cast<uint32_t>(id);
            *out = a;
            return true;
        }
        default: return false;
    }
    if (!ReadFilter(rest, &a.filter)) return false;
    *out = a;
    return true;
}

// ---------------------------------------------------------------- messages

std::string MainKeyboard(const std::string& placeholder) {
    return "{\"keyboard\":[[{\"text\":" + JsonString(kButtonList) + "},{\"text\":" + JsonString(kButtonReminders) +
           "},{\"text\":" + JsonString(kButtonMore) + "}]],\"resize_keyboard\":true,\"is_persistent\":true" +
           (placeholder.empty() ? std::string() : ",\"input_field_placeholder\":" + JsonString(placeholder)) + "}";
}

int ValidFilter(const shop::List& list, int filter) {
    if (filter == kAll || filter == kAny) return filter;
    return filter >= 0 && filter < static_cast<int>(list.stores.size()) ? filter : kAll;
}

ListView ViewOf(const shop::List& list, int filter) {
    ListView v;
    v.filter = ValidFilter(list, filter);
    if (v.filter >= 0) v.store = list.stores[v.filter];
    return v;
}

int FilterOf(const shop::List& list, const ListView& v) {
    if (v.filter < 0) return v.filter;
    for (size_t k = 0; k < list.stores.size(); k++) {
        if (list.stores[k] == v.store) return static_cast<int>(k);
    }
    return kAll;
}

std::string StoreOf(const shop::List& list, const ListView& v) {
    const int f = FilterOf(list, v);
    return f >= 0 ? list.stores[f] : "";
}

Message ListMessage(const shop::List& list, int filter, const std::string& before) {
    filter = ValidFilter(list, filter);
    const std::vector<Group> groups = Groups(list);
    int bought = 0;
    for (const auto& g : groups) bought += g.bought;
    Message m;
    std::vector<Row> rows;
    // the filter: only with stores, and some of them with things (or one chosen)
    bool named = false;
    for (const auto& g : groups) named = named || (!g.name.empty() && !g.items.empty());
    if (named || filter != kAll) {
        Row row;
        auto add = [&](const std::string& text, int f) {
            row.push_back({(f == filter ? "✓ " : "") + text, Data(Action::Kind::kList, f)});
            if (row.size() == 3) {
                rows.push_back(row);
                row.clear();
            }
        };
        add("Todas", kAll);
        for (const auto& g : groups) {
            if (g.items.empty() && g.filter != filter) continue;
            if (g.name.empty() && !named && filter != kAny) continue;
            add(GroupTitle(g), g.filter);
        }
        if (!row.empty()) rows.push_back(row);
    }
    int shown_pending = 0, shown_bought = 0;
    for (const auto& g : groups) {
        if (filter != kAll && g.filter != filter) continue;
        if (g.items.empty()) continue;
        shown_pending += g.pending;
        shown_bought += g.bought;
        if (filter == kAll && !list.stores.empty()) {  // a header: a tap shows only this store
            rows.push_back({{"🏪 " + GroupTitle(g) + " · " + std::to_string(g.pending), Data(Action::Kind::kList, g.filter)}});
        }
        for (const shop::Item* i : g.items) {
            rows.push_back({{(i->bought ? "✅ " : "☐ ") + i->text, Data(Action::Kind::kBought, filter, i->id)}});
        }
    }
    Row bottom = {{"➕ Añadir", Data(Action::Kind::kAdd, filter)}};
    if (bought > 0) bottom.push_back({"🧹 Quitar comprados", Data(Action::Kind::kClearBought, filter)});
    bottom.push_back({"🔄", Data(Action::Kind::kList, filter)});
    rows.push_back(bottom);

    std::string text;
    if (list.items.empty()) {
        text = "🛒 La lista está vacía.\nPulsa ➕ Añadir o escribe lo que falta.";
    } else {
        std::string title = "🛒 Lista de la compra";
        if (filter == kAny) title = std::string("🛒 ") + shop::kAnyStoreTitle;
        if (filter >= 0) title = "🛒 " + list.stores[filter];
        text = title + "\n";
        if (shown_pending + shown_bought == 0) {
            text += "Nada en esta tienda.";
        } else {
            text += Count(shown_pending, shown_bought);
            if (shown_pending > 0) text += "\nToca una cosa para marcarla como comprada.";
        }
    }
    m.text = before.empty() ? text : before + "\n\n" + text;
    m.markup = Inline(rows);
    return m;
}

Message AskAdd(const std::string& store) {
    Message m;
    m.text = "¿Qué añado" + (store.empty() ? std::string() : " a " + store) +
             "?\nUna cosa por línea o separadas por comas.";
    m.markup = MainKeyboard("leche, pan, huevos");  // not force_reply: it took the keyboard's place
    return m;
}

std::string LooseKept(const std::string& text) {
    return CutBytes(Trim(text), kMaxLoose);
}

Message AskLoose(const std::string& text, const std::string& store) {
    Message m;
    m.text = "¿Lo añado a " + (store.empty() ? std::string("la lista") : store) + "?\n«" + LooseKept(text) + "»";
    m.markup = Inline({{{"✓ Añadir", Data(Action::Kind::kYes)}, {"✗ No", Data(Action::Kind::kNo)}}});
    return m;
}

std::string When(const LocalTime& at, const LocalTime& now) {
    const int64_t a = DaysFromCivil(at.year, at.month, at.day);
    const int64_t days = a - DaysFromCivil(now.year, now.month, now.day);
    if (days == 0) return "hoy " + Clock(at);
    if (days == 1) return "mañana " + Clock(at);
    if (days == -1) return "ayer " + Clock(at);
    const int month = at.month >= 1 && at.month <= 12 ? at.month - 1 : 0;
    std::string out = std::to_string(at.day) + " " + kMonths[month];
    if (at.year != now.year) {
        out += " " + std::to_string(at.year);
    } else {
        out = std::string(kWeekdays[((a + 4) % 7 + 7) % 7]) + " " + out;  // 1970-01-01 was a Thursday
    }
    return out + " " + Clock(at);
}

Message RemindersMessage(const std::vector<ReminderLine>& lines, const LocalTime& now, bool clock_ok,
                         const std::string& before) {
    Message m;
    std::string text;
    if (!clock_ok) {
        m.markup = Inline({{{"🔄 Actualizar", Data(Action::Kind::kReminders)}}});
        text = "🔔 Recordatorios\nLatiddo aún no sabe la hora: prueba en un momento.";
    } else {
        std::vector<Row> rows;
        if (lines.empty()) {
            text = "🔔 No hay recordatorios.\nPulsa ➕ Nuevo para crear uno, o pídeselo a Latiddo: «recuérdame mañana a "
                   "las 9 llamar al dentista».";
        } else {
            text = "🔔 Recordatorios";
            bool coming = false;
            for (const auto& l : lines) {
                if (!l.ringing) continue;
                text += "\n🔴 Sonando: " + l.text + " (" + When(l.at, now) + ")";
                rows.push_back({{"✓ Hecho · " + Short(l.text, 28), ReminderData(Action::Kind::kDoneInList, l.id, l.at_utc)}});
            }
            for (const auto& l : lines) {
                if (l.ringing) continue;
                coming = true;
                text += "\n• " + When(l.at, now) + " · " + l.text;
                rows.push_back({{"🗑 " + When(l.at, now) + " · " + Short(l.text, 24),
                                 ReminderData(Action::Kind::kAskDelete, l.id, l.at_utc)}});
            }
            text += coming ? "\n\nToca 🗑 para borrar uno, o ➕ Nuevo para crear otro." : "\n\nPulsa ➕ Nuevo para crear otro.";
        }
        rows.push_back({{"➕ Nuevo", Data(Action::Kind::kNew)}, {"🔄", Data(Action::Kind::kReminders)}});
        m.markup = Inline(rows);
    }
    m.text = before.empty() ? text : before + "\n\n" + text;
    return m;
}

Message AskDelete(const ReminderLine& line, const LocalTime& now) {
    Message m;
    m.text = "🗑 ¿Borro este recordatorio?\n«" + line.text + "» · " + When(line.at, now);
    m.markup = Inline({{{"🗑 Sí, borrar", ReminderData(Action::Kind::kDelete, line.id, line.at_utc)},
                        {"No", Data(Action::Kind::kReminders)}}});
    return m;
}

std::string ReminderKept(const std::string& text, bool* cut) {
    std::string flat;
    for (char c : Trim(text)) {
        const char s = c == '\n' || c == '\r' || c == '\t' ? ' ' : c;
        if (s == ' ' && !flat.empty() && flat.back() == ' ') continue;
        flat += s;
    }
    return CutChars(flat, kReminderChars, cut);
}

Message AskReminderText() {
    Message m;
    m.text = "🔔 ¿Qué te recuerdo?\nEscríbelo (hasta " + std::to_string(kReminderChars) + " letras); luego eliges cuándo.";
    m.markup = MainKeyboard("llamar a mamá");
    return m;
}

Message AskWhen(const std::string& text, bool cut, const LocalTime& now) {
    Message m;
    m.text = "🔔 ¿Cuándo te recuerdo «" + text + "»?";
    if (cut) m.text += "\n(Lo he acortado a " + std::to_string(kReminderChars) + " letras.)";
    const bool before18 = now.hour < 18;  // D7: «Hoy 18:00» only while it is to come
    m.markup = Inline({{{"En 10 min", WhenData(WhenChoice::kIn10)}, {"En 1 h", WhenData(WhenChoice::kIn60)}},
                       {{before18 ? "Hoy 18:00" : "Mañana 18:00",
                         WhenData(before18 ? WhenChoice::kToday18 : WhenChoice::kTomorrow18)},
                        {"Mañana 9:00", WhenData(WhenChoice::kTomorrow9)}},
                       {{"Otra…", WhenData(WhenChoice::kOther)}, {"✗ Cancelar", WhenData(WhenChoice::kCancel)}}});
    return m;
}

Message AskOtherTime(const std::string& text) {
    Message m;
    m.text = "🔔 ¿Cuándo te recuerdo «" + text +
             "»?\nEscribe la hora: 18:30 (hoy, o mañana si ya ha pasado), o el día y la hora: 24/12 18:30.";
    m.markup = Inline({{{"✗ Cancelar", WhenData(WhenChoice::kCancel)}}});
    return m;
}

std::string AtText(const LocalTime& t) {
    char buf[24];
    snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d", t.year, t.month, t.day, t.hour, t.minute);
    return buf;
}

bool ResolveWhen(WhenChoice choice, const LocalTime& now, std::string* at, int* minutes, std::string* error) {
    at->clear();
    *minutes = 0;
    switch (choice) {
        case WhenChoice::kIn10: *minutes = 10; return true;
        case WhenChoice::kIn60: *minutes = 60; return true;
        case WhenChoice::kToday18:
            if (now.hour >= 18) {
                *error = "Ya son más de las 18:00: elige otra hora.";
                return false;
            }
            *at = AtText(DayAt(now, 0, 18, 0));
            return true;
        case WhenChoice::kTomorrow18: *at = AtText(DayAt(now, 1, 18, 0)); return true;
        case WhenChoice::kTomorrow9: *at = AtText(DayAt(now, 1, 9, 0)); return true;
        default: *error = "Elige cuándo con los botones."; return false;
    }
}

bool ParseWhen(const std::string& text, const LocalTime& now, std::string* at, std::string* error) {
    const std::string t = Trim(text);
    *error = "No lo entiendo. Escribe la hora (18:30) o el día y la hora (24/12 18:30).";
    if (t.empty() || t.size() > 16) return false;
    for (char c : t) {
        if (!((c >= '0' && c <= '9') || c == ':' || c == '/' || c == ' ')) return false;
    }
    int d = 0, mo = 0, h = 0, mi = 0, used = 0;
    const int len = static_cast<int>(t.size());
    LocalTime when;
    if (sscanf(t.c_str(), "%d:%d%n", &h, &mi, &used) == 2 && used == len) {
        if (h < 0 || h > 23 || mi < 0 || mi > 59) return false;
        when = DayAt(now, 0, h, mi);
        if (MinuteOf(when) <= MinuteOf(now)) when = DayAt(now, 1, h, mi);  // D8: it has passed today
    } else if (sscanf(t.c_str(), "%d/%d %d:%d%n", &d, &mo, &h, &mi, &used) == 4 && used == len) {
        if (h < 0 || h > 23 || mi < 0 || mi > 59 || mo < 1 || mo > 12 || d < 1 || d > 31) return false;
        when = {now.year, mo, d, h, mi};
        if (d > DaysInMonth(now.year, mo) || MinuteOf(when) <= MinuteOf(now)) {
            when.year = now.year + 1;  // passed this year (or 29/02 of a common year): the next one
            if (d > DaysInMonth(when.year, mo)) {
                *error = "Esa fecha no existe.";
                return false;
            }
        }
    } else {
        return false;
    }
    error->clear();
    *at = AtText(when);
    return true;
}

// ---------------------------------------------------------------- reminder notices

namespace {

std::string ClockOr(const LocalTime& t, const LocalTime& now) {
    return SameDay(t, now) ? Clock(t) : When(t, now);
}

}  // namespace

std::string ClosedLine(const Closed& c, const LocalTime& now) {
    switch (c.how) {
        case CloseHow::kTelegram:
            return "✅ Hecho desde Telegram" + (c.who.empty() ? std::string() : " (" + c.who + ")") + " · " +
                   ClockOr(c.when, now);
        case CloseHow::kLatiddo: return "✅ Visto en Latiddo · " + ClockOr(c.when, now);
        case CloseHow::kSnoozed: return SnoozedToast(c.snooze_at, now);
        case CloseHow::kDeleted: return "🗑 Quitado en Latiddo";
        case CloseHow::kGone: return "Este recordatorio ya no está en Latiddo.";
        default: return "";
    }
}

std::string SnoozedToast(const LocalTime& at, const LocalTime& now) {
    return "⏰ Te lo recuerdo " + (SameDay(at, now) ? "a las " + Clock(at) : When(at, now));
}

std::string Who(const std::string& first_name) {
    return Short(Trim(first_name), 20);
}

std::string ClosedText(const std::string& sent, const Closed& c, const LocalTime& now) {
    return sent + "\n\n" + ClosedLine(c, now);
}

Message NoticeMessage(const Notice& n, const LocalTime& at, const LocalTime& now, bool late) {
    Message m;
    if (n.test) {
        m.text = "🔔 Aviso de prueba · " + Clock(now) +
                 "\nAsí te llegarán los recordatorios de Latiddo, con ✓ Hecho y ⏰ 10 min.";
    } else {
        m.text = "🔔 Recordatorio · " + ClockOr(at, now) + (n.missed ? " (Latiddo estaba apagado)" : "") + "\n" + n.text;
    }
    if (late) m.text += "\n(sin conexión: enviado a las " + Clock(now) + ")";
    if (n.dropped == 1) m.text += "\n(y 1 aviso más que no se pudo enviar)";
    if (n.dropped > 1) m.text += "\n(y " + std::to_string(n.dropped) + " avisos más que no se pudieron enviar)";
    if (n.closed.how != CloseHow::kNone) {
        m.text += "\n\n" + ClosedLine(n.closed, now);  // D4: closed before it went out, no buttons
    } else if (!n.test) {
        m.markup = Inline({{{"✓ Hecho", ReminderData(Action::Kind::kDone, n.id, n.at)},
                            {"⏰ 10 min", ReminderData(Action::Kind::kSnooze, n.id, n.at)}}});
    }
    return m;
}

void Outbox::Notify(const Notice& n) {
    notices_.push_back(n);
    if (notices_.size() > kMaxNotices) {
        const int lost = notices_.front().dropped + 1;
        notices_.erase(notices_.begin());
        notices_.front().dropped += lost;
    }
}

void Outbox::Close(uint32_t id, int64_t at, const Closed& c) {
    for (auto& n : notices_) {
        if (!n.test && n.id == id && n.at / 60 == at / 60 && n.closed.how == CloseHow::kNone) n.closed = c;
    }
    closings_.push_back({id, at / 60, c});
    if (closings_.size() > kMaxClosings) closings_.erase(closings_.begin());
}

bool Outbox::FrontNotice(Notice* out) const {
    if (notices_.empty()) return false;
    *out = notices_.front();
    return true;
}

void Outbox::SentTo(uint32_t id, int64_t at, int64_t chat) {
    if (!notices_.empty() && notices_.front().id == id && notices_.front().at == at) {
        notices_.front().sent_to.push_back(chat);
    }
}

void Outbox::PopNotice(uint32_t id, int64_t at) {
    if (!notices_.empty() && notices_.front().id == id && notices_.front().at == at) notices_.erase(notices_.begin());
}

bool Outbox::FrontClosing(Closing* out) const {
    if (closings_.empty()) return false;
    *out = closings_.front();
    return true;
}

void Outbox::PopClosing() {
    if (!closings_.empty()) closings_.erase(closings_.begin());
}

void SentNotices::Add(const Sent& s) {
    sent_.push_back(s);
    if (sent_.size() > kMax) sent_.erase(sent_.begin());
}

std::vector<SentNotices::Sent> SentNotices::Take(uint32_t id, int64_t minute) {
    std::vector<Sent> out, keep;
    for (auto& s : sent_) {
        (s.id == id && s.minute == minute ? out : keep).push_back(s);
    }
    sent_ = keep;
    return out;
}

bool SentNotices::Has(int64_t chat, int64_t message) const {
    for (const auto& s : sent_) {
        if (s.chat == chat && s.message == message) return true;
    }
    return false;
}

Message MoreMessage() {
    Message m;
    m.text = "⚙️ Más\n¿Qué quieres ver?";
    m.markup = Inline({{{"📊 Estado", Data(Action::Kind::kStatus)}, {"❓ Ayuda", Data(Action::Kind::kHelp)}}});
    return m;
}

std::string Uptime(int64_t s) {
    if (s < 60) return "menos de 1 min";
    const int64_t min = s / 60;
    if (min < 60) return std::to_string(min) + " min";
    const int64_t h = min / 60;
    if (h < 24) return std::to_string(h) + " h" + (min % 60 ? " " + std::to_string(min % 60) + " min" : "");
    return std::to_string(h / 24) + " d" + (h % 24 ? " " + std::to_string(h % 24) + " h" : "");
}

std::string StatusText(const StatusInfo& s) {
    std::string out = "📊 Latiddo " + s.version;
    if (!s.board.empty()) out += " (" + s.board + ")";
    out += "\nEstado: " + s.state;
    if (!s.battery.empty()) out += "\nBatería: " + s.battery;
    if (!s.ssid.empty()) out += "\nWi-Fi: " + s.ssid + " · señal " + Signal(s.rssi) + " (" + std::to_string(s.rssi) + " dBm)";
    out += "\nEncendido desde hace " + Uptime(s.uptime_s);
    out += "\nLista: " + Count(s.pending, s.bought);
    if (s.reminders >= 0) {
        out += "\nRecordatorios: " + (s.reminders == 0 ? std::string("ninguno") : std::to_string(s.reminders));
    }
    if (!s.ip.empty()) out += "\nPortal (en casa): http://" + s.ip;
    return out;
}

std::string HelpText(bool ai) {
    return "❓ Cómo usar este bot\n"
           "🛒 Lista: tu lista de la compra. Toca una cosa para marcarla como comprada (otra vez para "
           "desmarcarla). ➕ Añadir para apuntar cosas (una por línea o con comas) y 🧹 para quitar lo comprado. "
           "Arriba eliges la tienda.\n" +
           std::string(ai ? "💬 Lo que escribas sin pulsar nada se lo pregunto a la IA y te contesto aquí, sin "
                            "hablar (también «apunta leche» o «recuérdame…»). Recuerda la conversación 2 min "
                            "después de su última respuesta: /fin la termina y /borrar empieza de cero.\n"
                          : "También puedes escribir lo que falta sin pulsar nada: te preguntaré si lo añado.\n"
                            "💬 Para hablar por escrito con la IA, Latiddo necesita tu propio servidor (en el portal: "
                            "Ajustes → Avanzado → Servidor de la IA).\n") +
           "🔔 Recordatorios: los próximos. ➕ Nuevo para crear uno (escribes qué y eliges cuándo) y 🗑 para borrarlo.\n"
           "Cuando suene uno te llega un aviso: ✓ Hecho lo quita también de la pantalla de Latiddo y ⏰ 10 min te lo "
           "vuelve a recordar. Si lo ves antes en Latiddo, el aviso lo dice.\n"
           "⚙️ Más: el estado de Latiddo y esta ayuda.\n"
           "Latiddo te contesta desde casa: si está apagado o sin internet, te contestará al volver.";
}

std::string AiNoAnswer() {
    return "No me ha llegado la respuesta de la IA; prueba otra vez en un momento.";
}

Message Welcome(const std::string& first_name) {
    Message m;
    const std::string name = CutBytes(Trim(first_name), 40);
    m.text = "¡Hola" + (name.empty() ? std::string() : ", " + name) +
             "! Soy Latiddo.\nUsa los botones de abajo: 🛒 Lista para ver y apuntar la compra, 🔔 Recordatorios "
             "para verlos, crearlos y borrarlos, y ⚙️ Más para el estado y la ayuda.\nCuando suene un recordatorio "
             "te aviso aquí.\nTambién puedes escribir lo que falta: te "
             "preguntaré si lo añado a la lista.";
    m.markup = MainKeyboard();
    return m;
}

std::string LearnReply(int64_t id) {
    return "Tu ID de Telegram es " + Num(id) +
           ".\nPara que Latiddo te conteste, añádelo en su portal: Ajustes → Conexiones → Telegram.";
}

std::string LateNote() {
    return "\n\n(llegó con retraso)";
}

std::string BoughtToast(const std::string& text, bool bought) {
    return bought ? "✅ " + text : "☐ " + text + ": otra vez por comprar";
}

std::string FailText(Failure f, int code) {
    switch (f) {
        case Failure::kNoWifi: return "Latiddo no tiene Wi-Fi.";
        case Failure::kMemory: return "Latiddo no tiene memoria libre ahora.";
        case Failure::kDns: return "No encuentra api.telegram.org: ¿hay internet?";
        case Failure::kConnect:
        case Failure::kTimeout: return "No llega a Telegram: ¿hay internet?";
        case Failure::kTls:
        case Failure::kTlsMemory: return "Error de conexión segura con Telegram.";
        case Failure::kNoSocket: return "Latiddo no tiene conexiones libres ahora: lo intenta de nuevo enseguida.";
        case Failure::kAnswer: return "Telegram ha contestado algo que Latiddo no entiende.";
        case Failure::kBusy: return "Ya está probando.";
        case Failure::kHttp:
            if (code == 401 || code == 404) return "Telegram no acepta el token: cópialo otra vez de @BotFather.";
            if (code == 409) {
                return "Otro programa está usando este bot (u otro Latiddo, o tiene un webhook): cada Latiddo "
                       "necesita su propio bot.";
            }
            if (code == 429) return "Telegram pide esperar un poco.";
            return "Telegram responde con un error (" + std::to_string(code) + ").";
        default: return "No se ha podido hablar con Telegram.";
    }
}

std::string PortalJson(const View& v) {
    std::string out = "{\"token\":" + JsonString(Mask(v.stored.token)) +
                      ",\"ready\":" + (v.stored.Ready() ? "true" : "false") +
                      ",\"ids\":" + JsonString(IdsText(v.stored.ids)) +
                      ",\"groups\":" + (HasGroups(v.stored.ids) ? "true" : "false") +
                      ",\"notify\":{\"reminders\":" + (v.stored.notify_reminders ? "true" : "false") + "}" +
                      ",\"bot\":" + JsonString(v.bot) +
                      ",\"state\":{\"kind\":" + JsonString(v.state.empty() ? "off" : v.state) +
                      ",\"message\":" + JsonString(v.state_message) + "}";
    if (!v.test_state.empty()) {
        out += ",\"test\":{\"state\":" + JsonString(v.test_state) + ",\"message\":" + JsonString(v.test_message) + "}";
    }
    if (v.learn_left_s > 0 || !v.learned.empty()) {
        out += ",\"learn\":{\"left_s\":" + std::to_string(v.learn_left_s) + ",\"seen\":[";
        for (size_t i = 0; i < v.learned.size(); i++) {
            const Learned& l = v.learned[i];
            out += (i ? ",{\"id\":" : "{\"id\":") + JsonString(Num(l.id)) + ",\"name\":" + JsonString(l.name) +
                   ",\"user\":" + JsonString(l.username.empty() ? "" : "@" + l.username) + "}";
        }
        out += "]}";
    }
    return out + "}";
}

}  // namespace latiddo_telegram_rules
