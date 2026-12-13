#include "latiddo_reminders.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <sys/time.h>
#include <utility>
#include <vector>

#include <cJSON.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <nvs.h>

#include "application.h"
#include "assets/lang_config.h"
#include "backlight.h"
#include "board.h"
#include "display.h"
#include "latiddo_activity.h"
#include "latiddo_clock.h"
#include "latiddo_conversation.h"
#include "latiddo_alarms.h"
#include "latiddo_focus.h"
#include "latiddo_silence.h"
#include "mcp_server.h"
#include <wifi_manager.h>

#define TAG "LatiddoTimers"

namespace latiddo_reminders {

namespace {

constexpr size_t kLabelBytes = 41;        // 40 bytes of UTF-8 + NUL
constexpr int64_t kUsPerS = 1000000;
constexpr int64_t kPollUs = kUsPerS;      // while something waits for idle, is on screen or rings
constexpr int64_t kClockPollUs = 5 * kUsPerS;  // reminders stored, clock not valid yet
constexpr int64_t kMaxWaitUs = 60 * kUsPerS;   // re-read the wall clock at least this often
constexpr int64_t kSettleUs = kUsPerS;    // idle this long before we draw (the idle handler ran)
constexpr int64_t kVoiceDelayUs = 3500 * 1000;     // first ring: the beeps first, then the voice
constexpr int64_t kVoiceStartUs = 5 * kUsPerS;     // no conversation after this: invoke failed
constexpr int64_t kVoiceNoReplyUs = 15 * kUsPerS;  // listening, the server has not spoken yet
constexpr int64_t kVoiceSilenceUs = 6 * kUsPerS;   // after the server spoke: no answer, back to idle
constexpr int kNotificationMs = 5000;     // short notice while the device is busy
constexpr const char* kNvsNamespace = "latiddo_rem";
constexpr const char* kNvsKey = "data";   // {"n":next_id,"r":[[id,utc_seconds,"text"],...]}

enum class State : uint8_t { kFree, kRunning, kDue };

struct Timer {
    State state = State::kFree;
    bool notified = false;   // the short notice was already shown (device busy when it ended)
    uint32_t id = 0;
    uint32_t seconds = 0;    // requested duration
    int64_t due_us = 0;      // esp_timer_get_time() when it ends
    char label[kLabelBytes] = {};
};

struct Reminder {
    uint32_t id = 0;
    int64_t at = 0;          // UTC seconds
    std::string text;
};

// A reminder that has ended (no longer stored). It stays on screen until seen (wake word, button
// or an answer in the conversation it started); it beeps kReminderRings times at most.
struct Ring {
    uint32_t id = 0;
    int64_t at = 0;          // UTC seconds it was set for
    std::string text;        // the reminder text
    std::string message;     // on screen: "Recordatorio: ..." / "Tenías un recordatorio a las ..."
    std::string voice;       // asked to the server the first time
    int rings = 0;           // alerts with sound so far
    int64_t next_us = 0;     // NowUs() of the next beep
    int64_t voice_at_us = 0; // NowUs() from which the voice may start (after the first beeps)
    bool notified = false;   // short notice shown (device busy when it ended)
    bool voiced = false;     // the voice was already requested (once)
};

// The voice conversation started by a reminder (kReminderVoice)
enum class Voice : uint8_t { kNone, kRequested, kActive };
enum class VoicePhase : uint8_t { kWaiting, kSpeaking, kAfterSpeech };

// Only touched from the application task (see the header)
Timer timers[kMaxTimers];
uint32_t next_id = 1;
esp_timer_handle_t tick_timer = nullptr;
int64_t alert_until_us = 0;  // a timer Alert is on screen until then (0: none)
std::function<void()> wake_handler;  // SetWakeHandler()

std::vector<Reminder> reminders;     // stored ones, sorted by time
uint32_t next_reminder_id = 1;
bool reminders_on = false;           // RegisterReminderTools() was called
bool clock_checked = false;          // missed reminders handled (first valid clock)
std::vector<Ring> ringing;           // in the order they ended
bool pinned_shown = false;           // the pending reminders are on screen right now
int64_t idle_since_us = 0;           // first tick that saw idle (0: not idle)

struct Last {
    bool valid = false;
    std::string text;
    int64_t at = 0;
} last_rung;                         // RAM only: "recuérdamelo en 10 minutos"

Voice voice = Voice::kNone;
VoicePhase voice_phase = VoicePhase::kWaiting;
int64_t voice_since_us = 0;          // requested / phase start
bool voice_heard = false;            // the user answered
bool voice_closing = false;          // we asked to stop listening

// Also read by HandleButton() from the button task
std::atomic<bool> button_takes_click{false};

std::function<void(const Event&)> listener;  // SetListener() (0.6.25, Telegram)

void Emit(Event::Kind kind, uint32_t id, int64_t at, const std::string& text, Closed how = Closed::kSeen) {
    if (!listener) {
        return;
    }
    Event e;
    e.kind = kind;
    e.id = id;
    e.at = at;
    e.text = text;
    e.how = how;
    listener(e);
}

const char* ClosedName(Closed how) {
    switch (how) {
        case Closed::kTelegram: return "done in Telegram";
        case Closed::kSnoozed: return "snoozed in Telegram";
        case Closed::kDeleted: return "deleted";
        default: return "seen";
    }
}

int64_t NowUs() {
    return esp_timer_get_time();
}

// "10 minutos", "1 hora 30 minutos", "45 segundos", "2 minutos 5 segundos"
std::string FormatDuration(uint32_t seconds) {
    const uint32_t h = seconds / 3600, m = seconds / 60 % 60, s = seconds % 60;
    std::string out;
    auto add = [&out](uint32_t n, const char* one, const char* many) {
        if (n == 0) {
            return;
        }
        if (!out.empty()) {
            out += ' ';
        }
        out += std::to_string(n);
        out += ' ';
        out += n == 1 ? one : many;
    };
    add(h, "hora", "horas");
    add(m, "minuto", "minutos");
    if (h == 0) {
        add(s, "segundo", "segundos");  // seconds only matter below one hour
    }
    return out.empty() ? std::string("0 segundos") : out;
}

// The label, or the duration when there is none ("pasta", "10 minutos")
std::string Name(const Timer& t) {
    return t.label[0] != '\0' ? std::string(t.label) : FormatDuration(t.seconds);
}

// At most kLabelBytes - 1 bytes, without cutting a UTF-8 character in half
void CopyLabel(char* dst, const std::string& src) {
    size_t n = std::min(src.size(), kLabelBytes - 1);
    while (n > 0 && n < src.size() && (static_cast<unsigned char>(src[n]) & 0xC0) == 0x80) {
        n--;
    }
    memcpy(dst, src.data(), n);
    dst[n] = '\0';
}

uint32_t RemainingSeconds(const Timer& t, int64_t now) {
    const int64_t left = t.due_us - now;
    return left <= 0 ? 0 : static_cast<uint32_t>((left + kUsPerS - 1) / kUsPerS);
}

// ", termina a las 18:42" when the clock is set, "" otherwise
std::string EndsAt(uint32_t remaining) {
    time_t end = time(nullptr) + remaining;
    struct tm tm_end;
    localtime_r(&end, &tm_end);
    if (tm_end.tm_year < 2025 - 1900) {
        return "";
    }
    char buf[32];
    strftime(buf, sizeof(buf), ", termina a las %H:%M", &tm_end);
    return buf;
}

// ---------------------------------------------------------------- reminders: text and time

// Control characters to spaces, no leading/trailing spaces, at most kReminderTextChars
// characters (UTF-8 aware)
std::string CleanText(const std::string& in, bool* cut) {
    *cut = false;
    std::string s;
    for (char c : in) {
        const unsigned char u = static_cast<unsigned char>(c);
        s += (u < 0x20 || u == 0x7F) ? ' ' : c;
    }
    const size_t first = s.find_first_not_of(' ');
    if (first == std::string::npos) {
        return "";
    }
    s = s.substr(first, s.find_last_not_of(' ') - first + 1);
    int chars = 0;
    for (size_t i = 0; i < s.size(); i++) {
        if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80 && ++chars > kReminderTextChars) {
            s.resize(i);
            while (!s.empty() && s.back() == ' ') {
                s.pop_back();
            }
            *cut = true;
            break;
        }
    }
    return s;
}

std::string Trim(const std::string& s) {
    const size_t first = s.find_first_not_of(" \t");
    return first == std::string::npos ? "" : s.substr(first, s.find_last_not_of(" \t") - first + 1);
}

std::string LowerAscii(std::string s) {
    for (auto& c : s) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return s;
}

int Utf8Chars(const std::string& s) {
    int n = 0;
    for (char c : s) {
        n += (static_cast<unsigned char>(c) & 0xC0) != 0x80;
    }
    return n;
}

bool AllDigits(const std::string& s, size_t from, size_t to) {
    if (from >= to) {
        return false;
    }
    for (size_t i = from; i < to; i++) {
        if (s[i] < '0' || s[i] > '9') {
            return false;
        }
    }
    return true;
}

// The reminder text only: "recuérdame que sacar la ropa a las 18:00" -> "sacar la ropa".
// Off the start: recuérdame / recuerda / recordar / que / de (and their variants, repeatedly);
// off the end: one loose time ("a las 18:00", "a las 9", "18:30", "18:30 h").
std::string StripReminderWords(const std::string& in) {
    static const char* const kLead[] = {
        "recuérdame", "recuerdame", "recuérdamelo", "recuerdamelo", "recuérdale", "recuerdale",
        "recuerda",   "recordar",   "recordarme",   "recordatorio", "que",        "de"};
    static const char* const kSkip = " ,.;:!?-";
    std::string s = in;
    for (;;) {
        // leading punctuation, also the Spanish opening marks
        for (;;) {
            if (!s.empty() && strchr(kSkip, s[0]) != nullptr) {
                s.erase(0, 1);
            } else if (s.compare(0, 2, "\xC2\xA1") == 0 || s.compare(0, 2, "\xC2\xBF") == 0) {
                s.erase(0, 2);  // ¡ ¿
            } else {
                break;
            }
        }
        if (s.empty()) {
            return "";
        }
        const size_t end = s.find_first_of(" ,.;:!?");
        const std::string word = LowerAscii(s.substr(0, end));
        bool lead = false;
        for (const char* w : kLead) {
            lead = lead || word == w;
        }
        if (!lead) {
            break;
        }
        s.erase(0, end == std::string::npos ? s.size() : end);
    }
    auto trim_end = [&s]() {
        while (!s.empty() && strchr(" ,.;:!?", s.back()) != nullptr) {
            s.pop_back();
        }
    };
    auto last_word = [&s]() {
        const size_t sp = s.find_last_of(' ');
        return sp == std::string::npos ? s : s.substr(sp + 1);
    };
    auto drop_last = [&s]() {
        const size_t sp = s.find_last_of(' ');
        s.erase(sp == std::string::npos ? 0 : sp);
    };
    trim_end();
    std::string w = LowerAscii(last_word());
    if ((w == "h" || w == "horas" || w == "hrs") && s.find(' ') != std::string::npos) {
        const std::string keep = s;
        drop_last();
        w = LowerAscii(last_word());
        if (w.find(':') == std::string::npos && !AllDigits(w, 0, w.size())) {
            s = keep;  // no time before it: leave it
            w = "";
        }
    }
    bool time_removed = false;
    const size_t colon = w.find(':');
    if (colon != std::string::npos && colon >= 1 && colon <= 2 && w.size() == colon + 3 &&
        AllDigits(w, 0, colon) && AllDigits(w, colon + 1, w.size())) {
        drop_last();  // "18:30"
        time_removed = true;
    } else if (!w.empty() && w.size() <= 2 && AllDigits(w, 0, w.size()) &&
               s.find(' ') != std::string::npos) {
        const std::string keep = s;
        drop_last();
        const std::string before = LowerAscii(last_word());
        if (before == "las" || before == "la") {
            time_removed = true;  // "a las 9"
        } else {
            s = keep;  // "comprar 2": a number, not a time
        }
    }
    if (time_removed) {
        trim_end();
        std::string v = LowerAscii(last_word());
        if (v == "las" || v == "la") {
            drop_last();
            v = LowerAscii(last_word());
        }
        if (v == "a" || v == "para" || v == "sobre" || v == "hacia") {
            drop_last();
        }
        trim_end();
    }
    return s;
}

// CleanText + StripReminderWords. "" when nothing usable is left (less than 3 characters).
std::string ReminderText(const std::string& in) {
    bool cut = false;
    std::string s = StripReminderWords(CleanText(in, &cut));
    s = CleanText(s, &cut);  // spaces, and the length limit once more
    if (cut) {
        ESP_LOGW(TAG, "Reminder text cut to %d characters", kReminderTextChars);
    }
    return Utf8Chars(s) < 3 ? std::string() : s;
}

std::string NoText(const std::string& raw) {
    return "Falta qué hay que recordar: el texto llegó vacío o como «" + raw +
           "». Pregúntale al usuario qué quiere que le recuerde y vuelve a llamar con text igual "
           "a solo eso, sin «recuérdame» ni la hora (por ejemplo «sacar la ropa»).";
}

struct tm Local(int64_t t) {
    const time_t tt = static_cast<time_t>(t);
    struct tm out;
    localtime_r(&tt, &out);
    return out;
}

// "10:00"
std::string HourMinute(int64_t t) {
    struct tm tm = Local(t);
    char buf[8];
    strftime(buf, sizeof(buf), "%H:%M", &tm);
    return buf;
}

// strftime %A / %B would be English
const char* const kDays[] = {"domingo", "lunes", "martes", "miércoles", "jueves", "viernes",
                             "sábado"};
const char* const kMonths[] = {"enero", "febrero", "marzo",      "abril",   "mayo",      "junio",
                               "julio", "agosto",  "septiembre", "octubre", "noviembre", "diciembre"};

// "viernes 2026-11-20 a las 10:00" (for the model, in list)
std::string When(int64_t t) {
    struct tm tm = Local(t);
    char buf[16];
    strftime(buf, sizeof(buf), "%Y-%m-%d", &tm);
    return std::string(kDays[tm.tm_wday]) + " " + buf + " a las " + HourMinute(t);
}

// For the user: "hoy a las 18:00", "mañana a las 09:00", "el viernes 20 a las 10:00" (this week),
// "el viernes 4 de diciembre a las 10:00" (later), with the year when it is another year
std::string Friendly(int64_t t) {
    struct tm at = Local(t), now = Local(time(nullptr));
    auto noon = [](const struct tm& d) {
        struct tm n = {};
        n.tm_year = d.tm_year;
        n.tm_mon = d.tm_mon;
        n.tm_mday = d.tm_mday;
        n.tm_hour = 12;
        n.tm_isdst = -1;
        return static_cast<int64_t>(mktime(&n));
    };
    const int64_t diff = noon(at) - noon(now);
    const int64_t days = (diff + (diff >= 0 ? 43200 : -43200)) / 86400;
    std::string day;
    if (days == 0) {
        day = "hoy";
    } else if (days == 1) {
        day = "mañana";
    } else {
        day = std::string("el ") + kDays[at.tm_wday] + " " + std::to_string(at.tm_mday);
        if (days < 0 || days > 6) {
            day += std::string(" de ") + kMonths[at.tm_mon];
        }
        if (at.tm_year != now.tm_year) {
            day += " de " + std::to_string(at.tm_year + 1900);
        }
    }
    return day + " a las " + HourMinute(t);
}

std::string NowText() {
    return "Ahora es " + When(time(nullptr)) + " (hora de España).";
}

const char kNoClock[] =
    "Latiddo todavía no sabe la hora (no ha podido poner el reloj en hora por internet), así "
    "que ahora no puede guardar recordatorios a una hora. Los temporizadores sí funcionan "
    "(self.timer.start).";

// "YYYY-MM-DD HH:MM" (or with a 'T'), Spanish local time -> UTC seconds
bool ParseDateTime(const std::string& s, int64_t* out) {
    int y, mo, d, h, mi;
    char sep;
    if (sscanf(s.c_str(), "%d-%d-%d%c%d:%d", &y, &mo, &d, &sep, &h, &mi) != 6 ||
        (sep != ' ' && sep != 'T') || y < 2025 || y > 2100 || mo < 1 || mo > 12 || d < 1 ||
        d > 31 || h < 0 || h > 23 || mi < 0 || mi > 59) {
        return false;
    }
    struct tm tm = {};
    tm.tm_year = y - 1900;
    tm.tm_mon = mo - 1;
    tm.tm_mday = d;
    tm.tm_hour = h;
    tm.tm_min = mi;
    tm.tm_isdst = -1;  // the TZ rule decides (summer time)
    const time_t t = mktime(&tm);
    if (t == static_cast<time_t>(-1) || tm.tm_year != y - 1900 || tm.tm_mon != mo - 1 ||
        tm.tm_mday != d) {
        return false;  // 2026-02-30 and the like
    }
    *out = t;
    return true;
}

// "HH:MM"
bool ParseHourMinute(const std::string& s, int* h, int* mi) {
    int used = 0;
    return sscanf(s.c_str(), "%d:%d%n", h, mi, &used) == 2 &&
           used == static_cast<int>(s.size()) && *h >= 0 && *h <= 23 && *mi >= 0 && *mi <= 59;
}

// The new time of a reminder: "at" or "in_minutes" (0 / "" = not given). "" when fine.
std::string NewTime(const std::string& at_in, int in_minutes, int64_t* when) {
    const int64_t now = time(nullptr);
    const std::string at = Trim(at_in);
    if (!at.empty()) {
        if (!ParseDateTime(at, when)) {
            return "No entiendo la fecha «" + at +
                   "». Usa el formato AAAA-MM-DD HH:MM en hora de España, por ejemplo "
                   "2026-11-20 18:00. " + NowText();
        }
    } else if (in_minutes > 0) {
        *when = now + static_cast<int64_t>(in_minutes) * 60;
    } else {
        return "Falta cuándo: at (AAAA-MM-DD HH:MM) o in_minutes. " + NowText();
    }
    if (*when <= now) {
        return "Esa hora ya ha pasado (" + When(*when) + "). " + NowText();
    }
    if (*when > now + static_cast<int64_t>(kMaxReminderDays) * 24 * 60 * 60) {
        return "Como mucho se puede poner un recordatorio a un año vista. " + NowText();
    }
    return "";
}

// What the server is asked to say. No quotes or backslashes: the wake word text goes into a
// JSON string unescaped (Protocol::SendWakeWordDetected).
std::string VoiceText(const std::string& what) {
    std::string out = "<recordatorio>Recuérdale al usuario: " + what + "</recordatorio>";
    std::replace(out.begin(), out.end(), '"', '\'');
    std::replace(out.begin(), out.end(), '\\', '/');
    return out;
}

// ---------------------------------------------------------------- reminders: NVS

void LoadReminders() {
    nvs_handle_t nvs;
    if (nvs_open(kNvsNamespace, NVS_READONLY, &nvs) != ESP_OK) {
        return;  // nothing stored yet
    }
    std::string json;
    size_t size = 0;
    if (nvs_get_blob(nvs, kNvsKey, nullptr, &size) == ESP_OK && size > 0) {
        json.resize(size);
        if (nvs_get_blob(nvs, kNvsKey, json.data(), &size) != ESP_OK) {
            json.clear();
        }
    }
    nvs_close(nvs);
    if (json.empty()) {
        return;
    }
    cJSON* root = cJSON_Parse(json.c_str());
    if (root == nullptr) {
        ESP_LOGW(TAG, "Stored reminders unreadable, ignored");
        return;
    }
    const cJSON* n = cJSON_GetObjectItem(root, "n");
    if (cJSON_IsNumber(n) && n->valuedouble >= 1) {
        next_reminder_id = static_cast<uint32_t>(n->valuedouble);
    }
    const cJSON* item = nullptr;
    cJSON_ArrayForEach(item, cJSON_GetObjectItem(root, "r")) {
        const cJSON* id = cJSON_GetArrayItem(item, 0);
        const cJSON* at = cJSON_GetArrayItem(item, 1);
        const cJSON* text = cJSON_GetArrayItem(item, 2);
        if (cJSON_IsNumber(id) && cJSON_IsNumber(at) && cJSON_IsString(text) &&
            reminders.size() < static_cast<size_t>(kMaxReminders)) {
            reminders.push_back({static_cast<uint32_t>(id->valuedouble),
                                 static_cast<int64_t>(at->valuedouble), text->valuestring});
            next_reminder_id = std::max(next_reminder_id, reminders.back().id + 1);
        }
    }
    cJSON_Delete(root);
    std::stable_sort(reminders.begin(), reminders.end(),
                     [](const Reminder& a, const Reminder& b) { return a.at < b.at; });
    ESP_LOGI(TAG, "%u reminder(s) loaded from NVS", static_cast<unsigned>(reminders.size()));
}

// Only when one is added, changed, deleted or ends
void SaveReminders() {
    cJSON* root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "n", next_reminder_id);
    cJSON* list = cJSON_AddArrayToObject(root, "r");
    for (const auto& r : reminders) {
        cJSON* item = cJSON_CreateArray();
        cJSON_AddItemToArray(item, cJSON_CreateNumber(r.id));
        cJSON_AddItemToArray(item, cJSON_CreateNumber(static_cast<double>(r.at)));
        cJSON_AddItemToArray(item, cJSON_CreateString(r.text.c_str()));
        cJSON_AddItemToArray(list, item);
    }
    char* json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (json == nullptr) {
        ESP_LOGE(TAG, "Reminders not saved: out of memory");
        return;
    }
    const size_t len = strlen(json);
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(kNvsNamespace, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        err = nvs_set_blob(nvs, kNvsKey, json, len);
        if (err == ESP_OK) {
            err = nvs_commit(nvs);
        }
        nvs_close(nvs);
    }
    cJSON_free(json);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "Reminders saved: %u, %u bytes", static_cast<unsigned>(reminders.size()),
                 static_cast<unsigned>(len));
    } else {
        ESP_LOGE(TAG, "Reminders not saved: %s", esp_err_to_name(err));
    }
}

void InsertSorted(const Reminder& r) {
    reminders.insert(std::upper_bound(reminders.begin(), reminders.end(), r,
                                      [](const Reminder& a, const Reminder& b) {
                                          return a.at < b.at;
                                      }),
                     r);
}

// ---------------------------------------------------------------- reminders: ending

Ring MakeRing(const Reminder& r, bool missed) {
    Ring ring;
    ring.id = r.id;
    ring.at = r.at;
    ring.text = r.text;
    if (missed) {
        ring.message = "Tenías un recordatorio a las " + HourMinute(r.at) + ": " + r.text;
        ring.voice = VoiceText("tenía un recordatorio a las " + HourMinute(r.at) + ", " + r.text);
    } else {
        ring.message = "Recordatorio: " + r.text;
        ring.voice = VoiceText(r.text);
    }
    return ring;
}

// The first time the clock is valid: reminders that ended while the robot was off (or did not
// know the time yet). Those of the last kMissedWindowSeconds ring, older ones are dropped.
void CheckClock() {
    if (clock_checked || !reminders_on || !latiddo_clock::IsValid()) {
        return;
    }
    clock_checked = true;
    const int64_t now = time(nullptr);
    bool changed = false;
    while (!reminders.empty() && reminders.front().at <= now) {
        const Reminder& r = reminders.front();
        if (now - r.at <= kMissedWindowSeconds) {
            ESP_LOGI(TAG, "Missed reminder %lu (%s): %s", static_cast<unsigned long>(r.id),
                     When(r.at).c_str(), r.text.c_str());
            ringing.push_back(MakeRing(r, true));
            Emit(Event::Kind::kMissed, r.id, r.at, r.text);
        } else {
            ESP_LOGI(TAG, "Old reminder %lu dropped (%s): %s", static_cast<unsigned long>(r.id),
                     When(r.at).c_str(), r.text.c_str());
        }
        reminders.erase(reminders.begin());
        changed = true;
    }
    if (changed) {
        SaveReminders();
    }
}

// Stored reminders whose time has come start ringing
void CheckReminders() {
    CheckClock();
    if (!clock_checked) {
        return;
    }
    const int64_t now = time(nullptr);
    bool changed = false;
    while (!reminders.empty() && reminders.front().at <= now) {
        const Reminder& r = reminders.front();
        ESP_LOGI(TAG, "Reminder %lu ended: %s", static_cast<unsigned long>(r.id), r.text.c_str());
        ringing.push_back(MakeRing(r, false));
        Emit(Event::Kind::kRang, r.id, r.at, r.text);
        reminders.erase(reminders.begin());
        changed = true;
    }
    if (changed) {
        SaveReminders();
    }
}

// The reminders that rang and wait to be seen: the latest one, and "(+N)" for the others
std::string PinnedMessage() {
    const Ring* latest = nullptr;
    int pending = 0;
    for (const auto& r : ringing) {
        if (r.rings > 0) {
            latest = &r;
            pending++;
        }
    }
    if (latest == nullptr) {
        return "";
    }
    return latest->message + (pending > 1 ? " (+" + std::to_string(pending - 1) + ")" : "");
}

// Reminders that rang are attended: off the screen, and the beeps they had left are cancelled
// (they leave `ringing` for good; a reminder never goes back to the stored list)
void MarkSeen(const char* how) {
    for (const auto& r : ringing) {
        if (r.rings > 0) {
            ESP_LOGI(TAG, "Reminder %lu attended (%s) after %d/%d beeps: %s",
                     static_cast<unsigned long>(r.id), how, r.rings, kReminderRings,
                     r.text.c_str());
            Emit(Event::Kind::kClosed, r.id, r.at, r.text, Closed::kSeen);
        }
    }
    ringing.erase(std::remove_if(ringing.begin(), ringing.end(),
                                 [](const Ring& r) { return r.rings > 0; }),
                  ringing.end());
    pinned_shown = false;
}

// ---------------------------------------------------------------- scheduling and alerts

void UpdateButtonFlag() {
    bool takes = alert_until_us != 0;
    for (const auto& r : ringing) {
        takes = takes || r.rings > 0;
    }
    button_takes_click = takes && voice == Voice::kNone;
}

// One-shot esp_timer for the next event: the earliest timer or reminder (the wall clock is
// re-read at least every minute), or a short poll while something waits for idle, is on
// screen or rings.
void Rearm() {
    const int64_t now = NowUs();
    int64_t next = INT64_MAX;
    for (const auto& t : timers) {
        if (t.state == State::kRunning) {
            next = std::min(next, t.due_us);
        } else if (t.state == State::kDue) {
            next = std::min(next, now + kPollUs);
        }
    }
    if (alert_until_us != 0 || !ringing.empty() || voice != Voice::kNone) {
        next = std::min(next, now + kPollUs);
    }
    if (reminders_on && !reminders.empty()) {
        if (!clock_checked) {
            next = std::min(next, now + kClockPollUs);
        } else {
            struct timeval tv;
            gettimeofday(&tv, nullptr);
            const int64_t wall_us = static_cast<int64_t>(tv.tv_sec) * kUsPerS + tv.tv_usec;
            const int64_t wait = reminders.front().at * kUsPerS - wall_us;
            next = std::min(next, now + std::clamp<int64_t>(wait, 0, kMaxWaitUs));
        }
    }
    UpdateButtonFlag();
    esp_timer_stop(tick_timer);  // ESP_ERR_INVALID_STATE when it was not running: fine
    if (next == INT64_MAX) {
        return;
    }
    esp_timer_start_once(tick_timer, static_cast<uint64_t>(std::max<int64_t>(next - now, 1000)));
}

// Alert with our face; with the alarm sound or silent (the pending reminders drawn again)
void ShowAlert(const char* title, const std::string& message, const char* emotion, bool sound) {
    if (sound && latiddo_silence::Muted()) {
        ESP_LOGI(TAG, "Silence or flight mode: alert without the beep");
        sound = false;
    }
    ESP_LOGI(TAG, "Alert%s: %s", sound ? "" : " (silent)", message.c_str());
    latiddo_activity::Notify("alert");
    // The board's power save wakes up first (its exit callback may set its own face), then a
    // dimmed screen comes back; SetEmotion (inside Alert) stops any idle scene.
    if (wake_handler) {
        wake_handler();
    }
    auto backlight = Board::GetInstance().GetBacklight();
    if (backlight != nullptr) {
        backlight->RestoreBrightness();
    }
    Application::GetInstance().Alert(title, message.c_str(), emotion,
                                     sound ? Lang::Sounds::OGG_LATIDDO_ALARM : std::string_view());
}

// Button: the alert goes away (timer or reminder) and the reminders that rang are attended.
// Only that: no conversation, and the standby screen comes back with the clock in the status
// bar (DismissAlert alone would leave "En espera" there until the next minute).
void Seen() {
    ESP_LOGI(TAG, "Button: alert dismissed");
    MarkSeen("button");
    alert_until_us = 0;
    auto& app = Application::GetInstance();
    if (app.GetDeviceState() == kDeviceStateIdle) {
        app.DismissAlert();
        Board::GetInstance().GetDisplay()->UpdateStatusBar(true);
    }
    Rearm();
}

// 0.6.25: one reminder that rings, attended alone (Telegram, or deleted). The others stay: drawn again
// in idle with one "(+N)" less (Tick, pinned_shown false); with none left, the standby screen.
void RemoveRing(std::vector<Ring>::iterator it, Closed how) {
    const Ring r = *it;
    ringing.erase(it);
    ESP_LOGI(TAG, "Reminder %lu attended alone (%s): %s", static_cast<unsigned long>(r.id), ClosedName(how),
             r.text.c_str());
    Emit(Event::Kind::kClosed, r.id, r.at, r.text, how);
    pinned_shown = false;
    auto& app = Application::GetInstance();
    if (PinnedMessage().empty() && alert_until_us == 0 && app.GetDeviceState() == kDeviceStateIdle) {
        app.DismissAlert();
        Board::GetInstance().GetDisplay()->UpdateStatusBar(true);
    }
    Rearm();
}

std::vector<Ring>::iterator FindRing(uint32_t id, int64_t at) {
    return std::find_if(ringing.begin(), ringing.end(),
                        [id, at](const Ring& r) { return r.id == id && r.at / 60 == at / 60; });
}

// Ask the server to say the reminder (EN PRUEBAS). With CONFIG_SEND_WAKE_WORD_DATA this sends
// {"type":"listen","state":"detect","text":"<voice>"}, as if that had been the wake word.
// The answer shows in the log as ">> ..." (what the server took as the user's words, if any)
// and "<< ..." (what it says).
void StartVoice(Ring& r) {
    r.voiced = true;
    voice = Voice::kRequested;
    voice_phase = VoicePhase::kWaiting;
    voice_since_us = NowUs();
    voice_heard = false;
    voice_closing = false;
    ESP_LOGI(TAG, "Reminder voice: WakeWordInvoke (listen/detect) text: %s", r.voice.c_str());
    Application::GetInstance().WakeWordInvoke(r.voice);
}

void StopListening(const char* why) {
    if (voice_closing) {
        return;
    }
    voice_closing = true;
    ESP_LOGI(TAG, "Reminder voice: %s, back to idle", why);
    Application::GetInstance().ToggleChatState();  // listening -> stop listening, idle
}

// While the conversation started by a reminder lasts
void VoiceTick(DeviceState state, int64_t now) {
    if (state == kDeviceStateSpeaking) {
        if (voice_phase == VoicePhase::kAfterSpeech && !voice_heard) {
            voice_heard = true;  // the server speaks again: the user said something
            MarkSeen("answered in the reminder conversation");
        }
        if (voice_phase != VoicePhase::kSpeaking) {
            ESP_LOGI(TAG, "Reminder voice: the server speaks");
        }
        voice_phase = VoicePhase::kSpeaking;
    } else if (state == kDeviceStateListening) {
        if (voice_phase == VoicePhase::kSpeaking) {
            voice_phase = VoicePhase::kAfterSpeech;
            voice_since_us = now;
            ESP_LOGI(TAG, "Reminder voice: the server stopped, listening");
        }
        if (voice_phase == VoicePhase::kAfterSpeech) {
            if (Application::GetInstance().IsVoiceDetected()) {
                if (!voice_heard) {
                    voice_heard = true;
                    MarkSeen("answered in the reminder conversation");
                }
            } else if (!voice_heard && now - voice_since_us >= kVoiceSilenceUs) {
                StopListening("no answer from the user");
            }
        } else if (now - voice_since_us >= kVoiceNoReplyUs) {
            StopListening("the server did not speak");
        }
    }
}

void Tick() {
    const int64_t now = NowUs();
    for (auto& t : timers) {
        if (t.state == State::kRunning && t.due_us <= now) {
            t.state = State::kDue;
            t.notified = false;
            ESP_LOGI(TAG, "Timer %lu ended: %s", static_cast<unsigned long>(t.id), Name(t).c_str());
        }
    }
    if (reminders_on) {
        CheckReminders();
    }

    auto& app = Application::GetInstance();
    const DeviceState state = app.GetDeviceState();
    const bool busy = state == kDeviceStateListening || state == kDeviceStateSpeaking ||
                      state == kDeviceStateConnecting;

    std::string timers_all, timers_fresh;
    int due = 0;
    for (const auto& t : timers) {
        if (t.state != State::kDue) {
            continue;
        }
        timers_all += (due++ > 0 ? ", " : "") + Name(t);
        if (!t.notified) {
            timers_fresh += (timers_fresh.empty() ? "" : ", ") + Name(t);
        }
    }

    if (state == kDeviceStateIdle) {  // idle scenes and the sleepy face included
        if (idle_since_us == 0) {
            idle_since_us = now;
        }
        if (voice == Voice::kActive) {
            ESP_LOGI(TAG, "Reminder voice: conversation over (user answered: %s)",
                     voice_heard ? "yes" : "no");
            voice = Voice::kNone;
        } else if (voice == Voice::kRequested && now - voice_since_us >= kVoiceStartUs) {
            ESP_LOGW(TAG, "Reminder voice: no conversation started (no connection?)");
            voice = Voice::kNone;
        }
        // Wait until idle has settled: the idle state handler clears the screen once
        if (voice == Voice::kNone && now - idle_since_us >= kSettleUs) {
            std::string timer_message;
            if (due > 0) {
                for (auto& t : timers) {
                    if (t.state == State::kDue) {
                        t = Timer{};
                    }
                }
                timer_message = (due == 1 ? "Temporizador: " : "Temporizadores: ") + timers_all;
            }
            bool beep = false;
            for (auto& r : ringing) {
                if (r.rings < kReminderRings && (r.rings == 0 || now >= r.next_us)) {
                    if (r.rings == 0) {
                        last_rung = {true, r.text, r.at};
                        r.voice_at_us = now + kVoiceDelayUs;
                    }
                    r.rings++;
                    r.next_us = now + static_cast<int64_t>(kRingEverySeconds) * kUsPerS;
                    beep = true;
                    ESP_LOGI(TAG, "Reminder %lu beeps (%d/%d): %s",
                             static_cast<unsigned long>(r.id), r.rings, kReminderRings,
                             r.text.c_str());
                }
            }
            const std::string pinned = PinnedMessage();
            if (!timer_message.empty()) {
                // The timer for kAlertShowSeconds (pending reminders below it), then back
                ShowAlert(pinned.empty() ? "Temporizador" : "Avisos",
                          pinned.empty() ? timer_message : timer_message + "\n" + pinned,
                          pinned.empty() ? "surprised" : "aviso", true);
                alert_until_us = now + static_cast<int64_t>(kAlertShowSeconds) * kUsPerS;
                pinned_shown = !pinned.empty();
            } else if (beep) {
                ShowAlert("Recordatorio", pinned, "aviso", true);
                alert_until_us = 0;
                pinned_shown = true;
            } else if (alert_until_us != 0 && now >= alert_until_us) {
                alert_until_us = 0;
                if (pinned.empty()) {
                    app.DismissAlert();
                } else {
                    ShowAlert("Recordatorio", pinned, "aviso", false);
                    pinned_shown = true;
                }
            } else if (!pinned.empty() && !pinned_shown) {
                ShowAlert("Recordatorio", pinned, "aviso", false);  // after a conversation
                pinned_shown = true;
            }
            // The voice, once per reminder, after its first beeps; idle and connected only, never in
            // silence or travel mode (0.6.2: no notice sounds then, the voice neither)
            if (kReminderVoice && alert_until_us == 0 && !latiddo_silence::Muted() &&
                WifiManager::GetInstance().IsConnected()) {
                for (auto& r : ringing) {
                    if (r.rings > 0 && !r.voiced && now >= r.voice_at_us) {
                        StartVoice(r);
                        break;
                    }
                }
            }
        }
    } else {
        idle_since_us = 0;
        pinned_shown = false;  // a conversation redraws the screen: drawn again back in idle
        if (alert_until_us != 0 && busy) {
            alert_until_us = 0;  // talking removes the timer alert at once
        }
        if (voice == Voice::kRequested && busy) {
            voice = Voice::kActive;
            ESP_LOGI(TAG, "Reminder voice: conversation started");
        }
        if (voice == Voice::kActive) {
            VoiceTick(state, now);
        } else if (busy) {
            // The user talks to the robot (wake word): the reminders that rang are seen
            MarkSeen("wake word / conversation");
            std::string notice;
            if (!timers_fresh.empty()) {
                for (auto& t : timers) {
                    if (t.state == State::kDue) {
                        t.notified = true;
                    }
                }
                notice = "Temporizador: " + timers_fresh;
            }
            for (auto& r : ringing) {
                if (r.rings == 0 && !r.notified) {
                    r.notified = true;
                    notice += (notice.empty() ? "" : " · ") + r.message;
                }
            }
            if (!notice.empty()) {
                Board::GetInstance().GetDisplay()->ShowNotification(notice, kNotificationMs);
            }
        }
        // Any other state (upgrading, Wi-Fi setup...): wait for idle
    }
    Rearm();
}

// ---------------------------------------------------------------- timer tools

ToolResult Start(int seconds, const std::string& label) {
    Timer* slot = nullptr;
    for (auto& t : timers) {
        if (t.state == State::kFree) {
            slot = &t;
            break;
        }
    }
    if (slot == nullptr) {
        return std::unexpected("Ya hay " + std::to_string(kMaxTimers) +
                               " temporizadores. Cancela uno antes de poner otro.");
    }
    *slot = Timer{};
    slot->state = State::kRunning;
    slot->id = next_id++;
    slot->seconds = static_cast<uint32_t>(seconds);
    slot->due_us = NowUs() + static_cast<int64_t>(seconds) * kUsPerS;
    CopyLabel(slot->label, label);
    Rearm();
    ESP_LOGI(TAG, "Timer %lu started: %d s, label \"%s\"", static_cast<unsigned long>(slot->id),
             seconds, slot->label);

    // "Vale, te aviso a las 18:42." (no number: the numbers are only in self.timer.list)
    const std::string at = EndsAt(slot->seconds);  // ", termina a las 18:42" or ""
    if (!at.empty()) {
        return "Vale, te aviso a las " + at.substr(at.size() - 5) + ".";
    }
    return "Vale, te aviso dentro de " + FormatDuration(slot->seconds) + ".";
}

ToolResult List() {
    const int64_t now = NowUs();
    std::string out;
    for (const auto& t : timers) {
        if (t.state == State::kFree) {
            continue;
        }
        if (!out.empty()) {
            out += "\n";
        }
        out += "Temporizador " + std::to_string(t.id);
        if (t.label[0] != '\0') {
            out += " (" + std::string(t.label) + ")";
        }
        out += " de " + FormatDuration(t.seconds);
        if (t.state == State::kDue) {
            out += ": ya ha terminado; el aviso sale al acabar la conversación";
        } else {
            const uint32_t left = RemainingSeconds(t, now);
            out += ": quedan " + FormatDuration(left) + EndsAt(left);
        }
    }
    // The Focus counts down too: "¿cuánto me queda?" may be about it
    const std::string focus = latiddo_focus::Summary();
    if (out.empty()) {
        out = "No hay temporizadores activos.";
    }
    out = focus.empty() ? out : out + "\n" + focus;
    const std::string alarms = latiddo_alarms::Summary();  // 0.6.27: «¿qué alarmas tengo?»
    return alarms.empty() ? out : out + "\n" + alarms;
}

ToolResult Cancel(int id) {
    Timer* target = nullptr;
    for (auto& t : timers) {
        if (t.state == State::kFree) {
            continue;
        }
        if (id > 0) {
            if (t.id == static_cast<uint32_t>(id)) {
                target = &t;
                break;
            }
        } else if (target == nullptr || t.id > target->id) {
            target = &t;  // 0: the last one started
        }
    }
    if (target == nullptr) {
        return std::unexpected(id > 0 ? "No hay ningún temporizador con el número " +
                                            std::to_string(id) + "."
                                      : std::string("No hay temporizadores activos."));
    }
    std::string text = target->label[0] != '\0'
                           ? "Cancelado el temporizador «" + std::string(target->label) + "»"
                           : "Cancelado el temporizador de " + FormatDuration(target->seconds);
    if (target->state == State::kRunning) {
        text += "; quedaban " + FormatDuration(RemainingSeconds(*target, NowUs()));
    }
    ESP_LOGI(TAG, "Timer %lu cancelled", static_cast<unsigned long>(target->id));
    *target = Timer{};
    Rearm();
    return text + ".";
}

// ---------------------------------------------------------------- reminder tools

// A stored reminder by id, or by its time ("HH:MM" or "YYYY-MM-DD HH:MM": the closest one).
// "" when found.
std::string FindReminder(int id, const std::string& at_in,
                         std::vector<Reminder>::iterator* found) {
    const std::string at = Trim(at_in);
    *found = reminders.end();
    if (id > 0) {
        *found = std::find_if(reminders.begin(), reminders.end(), [id](const Reminder& r) {
            return r.id == static_cast<uint32_t>(id);
        });
        if (*found == reminders.end()) {
            return "No hay ningún recordatorio guardado con el número " + std::to_string(id) + ".";
        }
        return "";
    }
    if (at.empty()) {
        return "Indica el número (id) o la hora (at) del recordatorio; self.reminder.list los "
               "muestra.";
    }
    int64_t when = 0;
    int h = 0, mi = 0;
    if (ParseDateTime(at, &when)) {
        *found = std::find_if(reminders.begin(), reminders.end(),
                              [when](const Reminder& r) { return r.at / 60 == when / 60; });
    } else if (ParseHourMinute(at, &h, &mi)) {
        *found = std::find_if(reminders.begin(), reminders.end(), [h, mi](const Reminder& r) {
            struct tm tm = Local(r.at);
            return tm.tm_hour == h && tm.tm_min == mi;
        });  // sorted: the closest one
    } else {
        return "No entiendo la hora «" + at + "». Usa HH:MM o AAAA-MM-DD HH:MM.";
    }
    if (*found == reminders.end()) {
        return "No hay ningún recordatorio guardado a esa hora (" + at + ").";
    }
    return "";
}

ToolResult AddReminder(const std::string& text_in, const std::string& at, int in_minutes, bool exact = false) {
    ESP_LOGI(TAG, "self.reminder.add args: text=\"%s\" at=\"%s\" in_minutes=%d", text_in.c_str(),
             at.c_str(), in_minutes);
    if (!latiddo_clock::IsValid()) {
        return std::unexpected(std::string(kNoClock));
    }
    CheckClock();  // missed ones first, so the stored list is current
    bool cut = false;
    const std::string text = exact ? CleanText(text_in, &cut) : ReminderText(text_in);
    if (text.empty()) {
        return std::unexpected(NoText(text_in));
    }
    if (reminders.size() >= static_cast<size_t>(kMaxReminders)) {
        return std::unexpected("Ya hay " + std::to_string(kMaxReminders) +
                               " recordatorios guardados. Borra alguno antes de añadir otro.");
    }
    int64_t when = 0;
    const std::string error = NewTime(at, in_minutes, &when);
    if (!error.empty()) {
        return std::unexpected(error);
    }
    for (const auto& other : reminders) {
        if (other.at / 60 == when / 60 && LowerAscii(other.text) == LowerAscii(text)) {
            ESP_LOGW(TAG, "Reminder %lu already there, not added twice",
                     static_cast<unsigned long>(other.id));
            return "Te lo recordaré " + Friendly(other.at) + ": " + other.text + ".";
        }
    }
    const Reminder r{next_reminder_id++, when, text};
    InsertSorted(r);
    SaveReminders();
    Rearm();
    ESP_LOGI(TAG, "Reminder %lu added for %s: %s", static_cast<unsigned long>(r.id),
             When(when).c_str(), text.c_str());
    return "Te lo recordaré " + Friendly(when) + ": " + text + ".";
}

ToolResult UpdateReminder(int id, const std::string& at, const std::string& new_at,
                          int new_in_minutes, const std::string& new_text_in) {
    ESP_LOGI(TAG,
             "self.reminder.update args: id=%d at=\"%s\" new_at=\"%s\" new_in_minutes=%d "
             "new_text=\"%s\"",
             id, at.c_str(), new_at.c_str(), new_in_minutes, new_text_in.c_str());
    std::vector<Reminder>::iterator target;
    std::string error = FindReminder(id, at, &target);
    if (!error.empty()) {
        return std::unexpected(error);
    }
    const bool new_time = !Trim(new_at).empty() || new_in_minutes > 0;
    const std::string new_text = ReminderText(new_text_in);
    if (new_text.empty() && !Trim(new_text_in).empty()) {
        return std::unexpected(NoText(new_text_in));
    }
    if (!new_time && new_text.empty()) {
        return std::unexpected(
            std::string("Indica qué cambiar: la nueva hora (new_at o new_in_minutes) y/o el "
                        "nuevo texto (new_text)."));
    }
    Reminder r = *target;
    if (new_time) {
        if (!latiddo_clock::IsValid()) {
            return std::unexpected(std::string(kNoClock));
        }
        error = NewTime(new_at, new_in_minutes, &r.at);
        if (!error.empty()) {
            return std::unexpected(error);
        }
    }
    if (!new_text.empty()) {
        r.text = new_text;
    }
    reminders.erase(target);
    InsertSorted(r);
    SaveReminders();
    Rearm();
    ESP_LOGI(TAG, "Reminder %lu changed: %s: %s", static_cast<unsigned long>(r.id),
             When(r.at).c_str(), r.text.c_str());
    return "Te lo recordaré " + Friendly(r.at) + ": " + r.text + ".";
}

ToolResult ListReminders() {
    std::string out = latiddo_clock::IsValid() ? NowText() : std::string(kNoClock);
    for (const auto& r : ringing) {
        if (r.rings > 0) {
            out += "\nSonando ahora (sin ver): recordatorio " + std::to_string(r.id) + ": " +
                   r.text;
        }
    }
    if (last_rung.valid) {
        out += "\nÚltimo que sonó: «" + last_rung.text + "» (era para el " + When(last_rung.at) +
               "). Usa este texto solo si el usuario pide expresamente que se lo vuelvas a "
               "recordar («recuérdamelo en 10 minutos»); nunca para un recordatorio nuevo.";
    }
    if (reminders.empty()) {
        return out + "\nNo hay recordatorios guardados.";
    }
    for (const auto& r : reminders) {
        out += "\nRecordatorio " + std::to_string(r.id) + ": " + When(r.at) + ": " + r.text;
    }
    return out;
}

ToolResult DeleteReminder(int id, const std::string& at) {
    if (id > 0) {
        // One that is ringing right now: stop it
        auto ring = std::find_if(ringing.begin(), ringing.end(), [id](const Ring& r) {
            return r.id == static_cast<uint32_t>(id);
        });
        if (ring != ringing.end()) {
            RemoveRing(ring, Closed::kDeleted);  // the others redrawn (or the standby screen) back in idle
            return std::string("Quitado el recordatorio que estaba sonando.");
        }
    }
    std::vector<Reminder>::iterator target;
    const std::string error = FindReminder(id, at, &target);
    if (!error.empty()) {
        return std::unexpected(error);
    }
    const std::string text =
        "Borrado el recordatorio de " + Friendly(target->at) + ": " + target->text + ".";
    ESP_LOGI(TAG, "Reminder %lu deleted", static_cast<unsigned long>(target->id));
    reminders.erase(target);
    SaveReminders();
    Rearm();
    return text;
}

}  // namespace

void SetWakeHandler(std::function<void()> handler) {
    wake_handler = std::move(handler);
}

bool AlertShown() {
    if (alert_until_us != 0) {
        return true;
    }
    for (const auto& r : ringing) {
        if (r.rings > 0) {
            return true;
        }
    }
    return false;
}

std::vector<TimerInfo> Timers() {
    std::vector<TimerInfo> out;
    const int64_t now = NowUs();
    for (const auto& t : timers) {
        if (t.state == State::kFree) {
            continue;
        }
        TimerInfo i;
        i.id = t.id;
        i.seconds = t.seconds;
        i.due = t.state == State::kDue;
        i.left = i.due ? 0 : RemainingSeconds(t, now);
        i.label = t.label;
        out.push_back(i);
    }
    return out;
}

std::vector<ReminderInfo> Reminders() {
    std::vector<ReminderInfo> out;
    for (const auto& r : reminders) {
        out.push_back({r.id, r.at, r.text});
    }
    return out;
}

std::vector<ReminderInfo> Ringing() {
    std::vector<ReminderInfo> out;
    for (const auto& r : ringing) {
        out.push_back({r.id, r.at, r.text});
    }
    return out;
}

ToolResult Add(const std::string& text, const std::string& at, bool exact, int in_minutes) {
    return AddReminder(text, at, Trim(at).empty() ? in_minutes : 0, exact);
}

void SetListener(std::function<void(const Event&)> l) {
    listener = std::move(l);
}

bool Dismiss(uint32_t id, int64_t at, Closed how) {
    auto it = FindRing(id, at);
    if (it == ringing.end()) {
        return false;
    }
    RemoveRing(it, how);
    return true;
}

ToolResult Snooze(uint32_t id, int64_t at, int minutes, int64_t* new_at, bool* gone) {
    *gone = false;
    auto it = FindRing(id, at);
    if (it == ringing.end()) {
        *gone = true;
        return std::unexpected(std::string("Este recordatorio ya no está."));
    }
    const std::string text = it->text;
    const uint32_t new_id = next_reminder_id;
    ToolResult added = AddReminder(text, "", minutes, true);
    if (!added) {
        return added;  // nothing dismissed: it keeps ringing
    }
    *new_at = time(nullptr) + static_cast<int64_t>(minutes) * 60;
    for (const auto& r : reminders) {
        if (r.id == new_id || (r.text == text && r.at / 60 == *new_at / 60)) {  // new, or already there
            *new_at = r.at;
        }
    }
    it = FindRing(id, at);  // AddReminder does not touch `ringing`; found again all the same
    if (it != ringing.end()) {
        RemoveRing(it, Closed::kSnoozed);
    }
    return added;
}

ToolResult Delete(int id) {
    return DeleteReminder(id, "");
}

ToolResult StartTimer(int seconds, const std::string& label) {
    if (seconds < 1 || seconds > kMaxSeconds) {
        return std::unexpected(std::string("Un temporizador puede durar de 1 segundo a 24 horas."));
    }
    return Start(seconds, label);
}

ToolResult CancelTimer(int id) {
    return Cancel(id);
}

bool HandleButton() {
    // The flag is not cleared here: Seen() recomputes it (Rearm). A second click before that
    // is swallowed too, instead of opening a conversation.
    if (!button_takes_click.load()) {
        return false;
    }
    latiddo_activity::Notify("alert dismissed");
    Application::GetInstance().Schedule([]() { Seen(); });
    return true;
}

void RegisterTools() {
    if (tick_timer != nullptr) {
        return;
    }
    esp_timer_create_args_t args = {};
    // Runs in the esp_timer task: only hand the work over to the application task
    args.callback = [](void*) { Application::GetInstance().Schedule([]() { Tick(); }); };
    args.dispatch_method = ESP_TIMER_TASK;
    args.name = "latiddo_timers";
    ESP_ERROR_CHECK(esp_timer_create(&args, &tick_timer));

    auto& mcp = McpServer::GetInstance();
    mcp.AddTool(
        "self.timer.start",
        "Temporizador (cuenta atrás), hasta 5 a la vez: «temporizador de 10 minutos», «avísame dentro de media "
        "hora», «8 minutos para la pasta». Solo duraciones, no una hora del reloj.\n"
        "- seconds: el total (10 min = 600, hora y media = 5400; máximo 24 h).\n"
        "- label: una o dos palabras si las dice («pasta»); si no, vacío.\n"
        "NUNCA para focus, concentración, pomodoro o descanso, aunque dé minutos: self.focus.start.\n"
        "Di la frase que devuelve, sin números.",
        PropertyList({Property("seconds", kPropertyTypeInteger, 1, kMaxSeconds),
                      Property("label", kPropertyTypeString, std::string(""))}),
        [](const PropertyList& properties) -> ToolResult {
            return latiddo_conversation::Closing(Start(properties["seconds"].value<int>(),
                                                       properties["label"].value<std::string>()));
        });

    mcp.AddTool(
        "self.timer.list",
        "Lista los temporizadores de Latiddo con su número, su etiqueta y el tiempo que les "
        "queda, y también el modo focus si está en marcha (fase y tiempo que le queda). Úsalo "
        "cuando el usuario pregunte «¿cuánto me queda?», «¿cuánto le queda al temporizador?» o "
        "«¿qué temporizadores tengo?», y antes de cancelar uno si no está claro cuál. Si solo hay "
        "focus, «¿cuánto me queda?» es por el focus: contesta con su tiempo. Para empezar, parar o "
        "seguir el focus no uses self.timer.*: usa self.focus.*.",
        PropertyList(), [](const PropertyList& properties) -> ToolResult { return List(); });

    mcp.AddTool(
        "self.timer.cancel",
        "Cancela un temporizador de Latiddo. Úsalo cuando el usuario diga «cancela el "
        "temporizador», «quita el de la pasta» o «para el temporizador 2».\n"
        "- id: número del temporizador (lo da self.timer.list). Si se "
        "omite o es 0, cancela el último que se puso.\n"
        "Si hay varios y el usuario lo nombra por su etiqueta, llama antes a self.timer.list "
        "para saber su número. Nunca para el modo focus, la concentración, el pomodoro o el "
        "descanso: para pararlo usa self.focus.stop.",
        PropertyList({Property("id", kPropertyTypeInteger, 0, 0, 1000000)}),
        [](const PropertyList& properties) -> ToolResult {
            return latiddo_conversation::Closing(Cancel(properties["id"].value<int>()));
        });
}

void RegisterReminderTools() {
    if (reminders_on || tick_timer == nullptr) {
        return;  // already done, or RegisterTools() not called
    }
    reminders_on = true;
    LoadReminders();
    CheckClock();  // usually not valid yet at boot: then Tick() polls until it is
    Rearm();

    auto& mcp = McpServer::GetInstance();
    mcp.AddTool(
        "self.reminder.add",
        "Guarda un recordatorio con texto, de UNA vez, para un día y una hora (Latiddo pita y lo muestra): "
        "«recuérdame a las 18:00 llamar a mamá», «recordatorio mañana a las 9, la cita del médico». Para una "
        "cuenta atrás sin texto, self.timer.start.\n"
        "NUNCA para alarmas: «pon una alarma a las 7», «despiértame a las 7:30» o «alarma todos los días» "
        "son self.alarm.set.\n"
        "- text: SOLO lo que hay que recordar, dicho en ESTA petición, corto, sin «recuérdame» ni la hora "
        "(máximo 60). Si no lo ha dicho, pregúntalo antes de llamar; nunca lo inventes ni copies el de otro. "
        "Excepción: «recuérdamelo en 10 minutos» justo después de sonar uno: el «Último que sonó» de "
        "self.reminder.list.\n"
        "- at: «AAAA-MM-DD HH:MM», 24 h, hora de España. «a las 18:00» = hoy, o mañana si ya ha pasado; «el "
        "viernes a las 10» = el próximo viernes; «esta tarde a las 5» = 17:00. Si no sabes qué día y hora es, "
        "self.reminder.list lo dice.\n"
        "- in_minutes: en vez de at, «dentro de 2 horas» = 120; si no, 0.\n"
        "Di entera, sin números, la frase que devuelve («Te lo recordaré hoy a las 18:00: llamar a mamá.»). Si "
        "falta el texto, pregúntalo.",
        PropertyList({Property("text", kPropertyTypeString),
                      Property("at", kPropertyTypeString, std::string("")),
                      Property("in_minutes", kPropertyTypeInteger, 0, 0,
                               kMaxReminderDays * 24 * 60)}),
        [](const PropertyList& properties) -> ToolResult {
            return latiddo_conversation::Closing(AddReminder(properties["text"].value<std::string>(),
                                                             properties["at"].value<std::string>(),
                                                             properties["in_minutes"].value<int>()));
        });

    mcp.AddTool(
        "self.reminder.list",
        "Devuelve la fecha y hora actuales de Latiddo (hora de España), el recordatorio que está "
        "sonando o el último que sonó, y los recordatorios guardados con su número, día de la "
        "semana, fecha, hora y texto. Úsalo cuando el usuario pregunte «¿qué recordatorios "
        "tengo?», antes de borrar o cambiar uno si no está claro cuál, para «recuérdamelo en 10 "
        "minutos» justo después de que haya sonado uno (el último que sonó), y siempre que "
        "necesites saber qué día y qué hora es ahora para calcular la fecha de un recordatorio. "
        "Los textos de esta lista no son para recordatorios nuevos.",
        PropertyList(),
        [](const PropertyList& properties) -> ToolResult { return ListReminders(); });

    mcp.AddTool(
        "self.reminder.update",
        "Cambia la hora o el texto de un recordatorio sin borrarlo: «cambia el de las 18:00 a las 19:00».\n"
        "- id: su número (self.reminder.list), o 0 y at: su hora actual «HH:MM» o «AAAA-MM-DD HH:MM».\n"
        "- new_at: «AAAA-MM-DD HH:MM», hora de España, o vacío. new_in_minutes: en vez de new_at; si no, 0.\n"
        "- new_text: solo si lo dice ahora, sin «recuérdame» ni la hora; si no, vacío. Nunca lo inventes.\n"
        "Di entera, sin números, la frase que devuelve.",
        PropertyList({Property("id", kPropertyTypeInteger, 0, 0, 1000000),
                      Property("at", kPropertyTypeString, std::string("")),
                      Property("new_at", kPropertyTypeString, std::string("")),
                      Property("new_in_minutes", kPropertyTypeInteger, 0, 0,
                               kMaxReminderDays * 24 * 60),
                      Property("new_text", kPropertyTypeString, std::string(""))}),
        [](const PropertyList& properties) -> ToolResult {
            return latiddo_conversation::Closing(UpdateReminder(properties["id"].value<int>(),
                                  properties["at"].value<std::string>(),
                                  properties["new_at"].value<std::string>(),
                                  properties["new_in_minutes"].value<int>(),
                                  properties["new_text"].value<std::string>()));
        });

    mcp.AddTool(
        "self.reminder.delete",
        "Borra un recordatorio (o para el que suena): «borra el de las 18:00». Cambiarlo: "
        "self.reminder.update.\n"
        "- id: su número (míralo en self.reminder.list).\n"
        "- at: en vez de id, «HH:MM» o «AAAA-MM-DD HH:MM».",
        PropertyList({Property("id", kPropertyTypeInteger, 0, 0, 1000000),
                      Property("at", kPropertyTypeString, std::string(""))}),
        [](const PropertyList& properties) -> ToolResult {
            return latiddo_conversation::Closing(DeleteReminder(properties["id"].value<int>(),
                                                                properties["at"].value<std::string>()));
        });
}

}  // namespace latiddo_reminders
