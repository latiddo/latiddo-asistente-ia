#include "latiddo_telegram.h"

#include <algorithm>
#include <ctime>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <nvs.h>
#include <wifi_manager.h>

#include "application.h"
#include "board.h"
#include "latiddo_clock.h"
#include "latiddo_lnvs.h"
#include "latiddo_power.h"
#include "latiddo_reminders.h"
#include "latiddo_shopping.h"
#include "latiddo_telegram_rules.h"
#include "latiddo_text.h"
#include "latiddo_textchat.h"
#include "latiddo_textchat_rules.h"
#include "latiddo_version.h"

#define TAG "LatiddoTelegram"

namespace latiddo_telegram {

namespace rules = latiddo_telegram_rules;
namespace shop = latiddo_shopping_rules;
namespace ws = latiddo_websearch_rules;
using ws::Failure;

namespace {

constexpr const char* kNamespace = "telegram";
constexpr uint32_t kTaskStack = 8192;
constexpr uint32_t kTestStack = 6144;
constexpr int kAppWaitMs = 3000;
constexpr int kMaxBackoffMs = 60000;
constexpr int kBadTokenWaitMs = 5 * 60 * 1000;
constexpr size_t kMaxLoosePerChat = 5;

std::mutex mutex;
rules::Stored stored;            // under mutex
std::string bot;                 // «@mi_latiddo_bot», under mutex
std::string bot_token;           // the token `bot` was read with, under mutex
std::string state = "off";       // under mutex
std::string state_message;       // under mutex
enum class TestState { kNone, kRunning, kOk, kError };
TestState test_state = TestState::kNone;  // under mutex
std::string test_message;                 // under mutex
int64_t learn_until_us = 0;               // under mutex
std::vector<rules::Learned> learned;      // under mutex
std::string last_error_json;              // under mutex, "" none
TaskHandle_t task = nullptr;              // under mutex
rules::Outbox outbox;                     // under mutex: reminder notices and closings for the task (0.6.25)

rules::Stored Snapshot() {
    std::lock_guard<std::mutex> lock(mutex);
    return stored;
}

std::string GetString(nvs_handle_t nvs, const char* key) {
    size_t size = 0;
    if (nvs_get_str(nvs, key, nullptr, &size) != ESP_OK || size == 0 || size > 512) {
        return "";
    }
    std::string out(size, '\0');
    if (nvs_get_str(nvs, key, out.data(), &size) != ESP_OK) {
        return "";
    }
    out.resize(size - 1);
    return out;
}

void Load() {
    nvs_handle_t nvs;
    if (latiddo_lnvs::Open(kNamespace, NVS_READONLY, &nvs) != ESP_OK) {
        return;  // nothing saved
    }
    std::lock_guard<std::mutex> lock(mutex);
    stored.token = GetString(nvs, "token");
    std::string error;
    if (!rules::ParseIds(GetString(nvs, "ids"), &stored.ids, &error)) {
        stored.ids.clear();
    }
    uint8_t remind = 1;
    if (nvs_get_u8(nvs, "remind", &remind) == ESP_OK) {
        stored.notify_reminders = remind != 0;
    }
    nvs_close(nvs);
    ESP_LOGI(TAG, "Telegram: %s, %u allowed IDs", stored.Ready() ? "set" : "not set",
             static_cast<unsigned>(stored.ids.size()));
}

// Under the mutex
bool SaveLocked() {
    nvs_handle_t nvs;
    esp_err_t err = latiddo_lnvs::Open(kNamespace, NVS_READWRITE, &nvs);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Could not open the settings (%s)", esp_err_to_name(err));
        return false;
    }
    auto put = [&](const char* key, const std::string& value) {
        if (err != ESP_OK) return;
        err = value.empty() ? nvs_erase_key(nvs, key) : nvs_set_str(nvs, key, value.c_str());
        if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
    };
    put("token", stored.token);
    put("ids", rules::IdsText(stored.ids));
    if (err == ESP_OK) err = nvs_set_u8(nvs, "remind", stored.notify_reminders ? 1 : 0);
    if (err == ESP_OK) err = nvs_commit(nvs);
    nvs_close(nvs);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Could not save the settings (%s)", esp_err_to_name(err));
    }
    return err == ESP_OK;
}

void SetState(const char* kind, const std::string& message) {
    std::lock_guard<std::mutex> lock(mutex);
    state = kind;
    state_message = message;
}

void Record(Failure f, int code) {
    char json[128];
    snprintf(json, sizeof(json), "{\"up_s\":%lld,\"kind\":\"%s\",\"code\":%d}",
             static_cast<long long>(esp_timer_get_time() / 1000000), ws::FailureId(f), code);
    std::lock_guard<std::mutex> lock(mutex);
    last_error_json = json;
}

ws::Memory Measure() {
    ws::Memory m;
    m.internal_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    m.internal_block = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
    m.psram_block = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
    return m;
}

ws::Stage StageOf(const NetworkError& e) {
    switch (e.code) {
        case NetworkErrc::DnsFailed: return ws::Stage::kDns;
        case NetworkErrc::TlsFailed: return ws::Stage::kTls;
        case NetworkErrc::Timeout: return ws::Stage::kTimeout;
        default: return ws::Stage::kConnect;
    }
}

// Wait up to `ms` or until Save() / StartLearn() wakes the task
void Wait(int ms) {
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(ms));
}

void Kick() {
    TaskHandle_t t;
    {
        std::lock_guard<std::mutex> lock(mutex);
        t = task;
    }
    if (t != nullptr) {
        xTaskNotifyGive(t);
    }
}

// ---------------------------------------------------------------- one HTTPS connection

struct Reply {
    bool net_ok = false;  // an HTTP status came
    int status = -1;
    std::string body;
    ws::Stage stage = ws::Stage::kOther;
    int native = 0;
    ws::Memory after;
    bool Ok() const { return net_ok && status == 200; }
};

// A request on `http` (kept open between requests: keep-alive). A connection that was already open and
// fails before sending is opened again once (Telegram closes idle ones).
Reply Post(std::unique_ptr<Http>& http, const ws::Request& request, int timeout_ms) {
    Reply r;
    for (int attempt = 0; attempt < 2; attempt++) {
        const bool fresh = http == nullptr;
        if (fresh) {
            auto network = Board::GetInstance().GetNetwork();
            if (network == nullptr) {
                return r;
            }
            http = network->CreateHttp(0);
            if (http == nullptr) {
                return r;
            }
        }
        http->SetKeepAlive(true);
        http->SetHeader("User-Agent", "Latiddo/" LATIDDO_VERSION);
        for (const auto& h : request.headers) {
            http->SetHeader(h.first, h.second);
        }
        http->SetTimeout(timeout_ms);
        http->SetContent(std::string(request.body));
        auto opened = http->Open(request.method, request.url);
        if (!opened) {
            r.stage = StageOf(opened.error());
            r.native = opened.error().native;
            r.after = Measure();
            http.reset();
            if (!fresh) continue;
            return r;
        }
        auto status = http->GetStatusCode();
        if (!status) {
            r.stage = StageOf(status.error());
            r.native = status.error().native;
            r.after = Measure();
            http.reset();
            if (!fresh && status.error().code != NetworkErrc::Timeout) continue;  // closed under us: once more
            return r;
        }
        r.net_ok = true;
        r.status = *status;
        std::vector<char> buf(2048);
        bool whole = false;
        while (r.body.size() <= rules::kMaxAnswer) {
            auto n = http->Read(buf.data(), buf.size());
            if (!n) break;
            if (*n <= 0) {
                whole = true;
                break;
            }
            r.body.append(buf.data(), static_cast<size_t>(*n));
        }
        if (!whole) {
            http.reset();  // cut or too long: this connection cannot carry the next request
            if (r.body.size() > rules::kMaxAnswer) r.body.resize(rules::kMaxAnswer);
        }
        return r;
    }
    return r;
}

Failure FailureOf(const Reply& r, int* code) {
    if (r.net_ok) {
        *code = r.status;
        return Failure::kHttp;
    }
    const Failure f = ws::Classify(r.stage, r.native, r.after);
    *code = f == Failure::kTls ? r.native : 0;
    return f;
}

// ---------------------------------------------------------------- what the bot shows

// Work for the application task, waiting up to kAppWaitMs (latiddo_reminders lives there)
template <typename T>
bool RunInApp(std::function<T()> work, T* out) {
    struct Job {
        SemaphoreHandle_t done = xSemaphoreCreateBinary();
        T out;
        ~Job() { vSemaphoreDelete(done); }
    };
    auto job = std::make_shared<Job>();
    Application::GetInstance().Schedule([job, work = std::move(work)]() {
        job->out = work();
        xSemaphoreGive(job->done);
    });
    if (xSemaphoreTake(job->done, pdMS_TO_TICKS(kAppWaitMs)) != pdTRUE) {
        return false;
    }
    *out = std::move(job->out);
    return true;
}

struct ReminderSnapshot {
    std::vector<latiddo_reminders::ReminderInfo> ringing;
    std::vector<latiddo_reminders::ReminderInfo> coming;
};

bool Reminders(ReminderSnapshot* out) {
    return RunInApp<ReminderSnapshot>(
        []() {
            ReminderSnapshot s;
            s.ringing = latiddo_reminders::Ringing();
            s.coming = latiddo_reminders::Reminders();
            return s;
        },
        out);
}

rules::LocalTime Local(int64_t utc) {
    const time_t t = static_cast<time_t>(utc);
    struct tm tm_local = {};
    localtime_r(&t, &tm_local);
    rules::LocalTime l;
    l.year = tm_local.tm_year + 1900;
    l.month = tm_local.tm_mon + 1;
    l.day = tm_local.tm_mday;
    l.hour = tm_local.tm_hour;
    l.minute = tm_local.tm_min;
    return l;
}

std::vector<rules::ReminderLine> Lines(const ReminderSnapshot& s) {
    std::vector<rules::ReminderLine> lines;
    for (const auto& r : s.ringing) {
        lines.push_back({Local(r.at), r.text, true, r.id, r.at});
    }
    for (const auto& r : s.coming) {
        bool ringing = false;
        for (const auto& g : s.ringing) ringing = ringing || g.id == r.id;
        if (!ringing) lines.push_back({Local(r.at), r.text, false, r.id, r.at});
    }
    return lines;
}

rules::Message RemindersNow(const std::string& before = "") {
    ReminderSnapshot s;
    if (!Reminders(&s)) {
        rules::Message m;
        m.text = "🔔 Latiddo está ocupado ahora: pulsa 🔄 en un momento.";
        m.markup = rules::RemindersMessage({}, rules::LocalTime(), false).markup;
        return m;
    }
    return rules::RemindersMessage(Lines(s), Local(time(nullptr)), latiddo_clock::IsValid(), before);
}

// A tool's answer (latiddo_reminders): its sentence, and whether it worked
std::string ToolText(const ToolResult& r, bool* ok) {
    *ok = r.has_value();
    if (!r) {
        return r.error();
    }
    const auto* s = std::get_if<std::string>(&r.value());
    return s != nullptr ? *s : "Hecho.";
}

struct AddOut {
    bool ok = false;
    std::string text;
};
struct AiOut {  // 0.6.28: a loose text sent to the AI (id 0: not sent, and why)
    uint32_t id = 0;
    std::string refusal;
};
struct SnoozeOut {
    bool ok = false;
    bool gone = false;
    int64_t at = 0;
    std::string text;
};
struct DeleteOut {
    int found = 0;  // 0: not there, 1: deleted, 2: an error
    std::string text;
};

// A reminder event (application task): queued for the task, which sends or edits the notices
void OnReminder(const latiddo_reminders::Event& e) {
    using Kind = latiddo_reminders::Event::Kind;
    using How = latiddo_reminders::Closed;
    TaskHandle_t t = nullptr;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (!stored.Ready() || task == nullptr) {
            return;
        }
        if (e.kind == Kind::kClosed) {
            if (e.how == How::kTelegram || e.how == How::kSnoozed) {
                return;  // the bot closes those itself (who pressed it, the new time)
            }
            rules::Closed c;
            c.how = e.how == How::kDeleted ? rules::CloseHow::kDeleted : rules::CloseHow::kLatiddo;
            c.when = Local(time(nullptr));
            outbox.Close(e.id, e.at, c);
        } else {
            bool people = false;
            for (int64_t id : stored.ids) people = people || id > 0;
            if (!stored.notify_reminders || !people) {
                return;
            }
            rules::Notice n;
            n.id = e.id;
            n.at = e.at;
            n.text = e.text;
            n.missed = e.kind == Kind::kMissed;
            n.rang = time(nullptr);
            outbox.Notify(n);
        }
        t = task;
    }
    xTaskNotifyGive(t);  // only wakes a wait: a getUpdates in progress ends first (≤ kPollSeconds, D1)
}

const char* StateText(DeviceState s) {
    switch (s) {
        case kDeviceStateStarting: return "Arrancando";
        case kDeviceStateWifiConfiguring: return "Configurando el Wi-Fi";
        case kDeviceStateIdle: return "Reposo";
        case kDeviceStateConnecting: return "Conectando";
        case kDeviceStateListening: return "Escuchando";
        case kDeviceStateSpeaking: return "Hablando";
        case kDeviceStateNotifying: return "Avisando";
        case kDeviceStateUpgrading: return "Actualizando";
        case kDeviceStateActivating: return "Activando";
        default: return "—";
    }
}

std::string StatusNow() {
    rules::StatusInfo s;
    s.version = LATIDDO_VERSION;
    s.board = BOARD_NAME;
    s.state = StateText(Application::GetInstance().GetDeviceState());
    const latiddo_power::Battery b = latiddo_power::GetBattery();
    if (b.absent) {
        s.battery = "Sin batería · por USB";
    } else if (b.known) {
        s.battery = std::to_string(b.level) + " %" + (b.charging ? " · cargando" : b.on_battery ? "" : " · con cable");
    }
    auto& wifi = WifiManager::GetInstance();
    s.ssid = wifi.GetSsid();
    s.rssi = wifi.GetRssi();
    s.ip = wifi.GetIpAddress();
    s.uptime_s = esp_timer_get_time() / 1000000;
    const shop::List list = latiddo_shopping::Snapshot();
    s.pending = shop::Pending(list);
    s.bought = shop::Bought(list);
    ReminderSnapshot r;
    if (Reminders(&r)) {
        s.reminders = static_cast<int>(r.coming.size());
    }
    return rules::StatusText(s);
}

// ---------------------------------------------------------------- the bot

struct Loose {
    int64_t message_id = 0;  // the «¿Lo añado?» message
    std::string text;
    rules::ListView view;    // the list seen when it was asked: its store
};

struct Chat {
    rules::ListView view;       // the list it saw last: ➕ and «¿Lo añado?» add to its store
    rules::ListView add_view;   // after ➕: where the next text goes
    // What the next text is for (➕ Añadir, ➕ Nuevo, «Otra…»), until waiting_until_us
    rules::Waiting waiting = rules::Waiting::kNone;
    int64_t waiting_until_us = 0;
    std::string reminder_text;  // ➕ Nuevo: the reminder's text, until it gets a time (reminder_until_us)
    int64_t reminder_until_us = 0;
    std::vector<Loose> loose;

    void Wait(rules::Waiting w) {
        waiting = w;
        waiting_until_us = esp_timer_get_time() + static_cast<int64_t>(rules::kAddWaitSeconds) * 1000000;
    }
    void StopWaiting() { waiting_until_us = 0; }
    rules::Waiting Waiting() const {
        return esp_timer_get_time() < waiting_until_us ? waiting : rules::Waiting::kNone;
    }
    bool HasReminderText() const { return !reminder_text.empty() && esp_timer_get_time() < reminder_until_us; }
};

// Whether more than one person may use the bot: then «✅ Hecho desde Telegram (Ana)» (D2)
int People(const std::vector<int64_t>& ids) {
    int n = 0;
    for (int64_t id : ids) n += id > 0 ? 1 : 0;
    return n;
}

class Bot {
public:
    explicit Bot(const std::string& token) : token_(token) {}

    Reply Call(const char* method, const std::string& body, int timeout_ms = rules::kCallTimeoutMs) {
        return Post(http_, rules::Call(token_, method, body), timeout_ms);
    }
    void Drop() { http_.reset(); }
    bool Open() const { return http_ != nullptr; }

    void Handle(const rules::Stored& s, const rules::Update& u) {
        if (!rules::Allowed(s.ids, u.chat_id, u.chat_type)) {
            Unknown(u);
            return;
        }
        ESP_LOGI(TAG, "Telegram: a %s from an allowed chat", u.callback ? "button" : "message");
        people_ = People(s.ids);
        if (u.callback) {
            Button(u);
        } else {
            Text(u);
        }
    }

    // The reminder notices waiting in the outbox, to every allowed private chat, and the closings (the
    // messages already sent, edited). False when the network failed: the rest waits for the next turn.
    bool Flush(const rules::Stored& s) {
        for (;;) {
            rules::Notice n;
            {
                std::lock_guard<std::mutex> lock(mutex);
                if (!outbox.FrontNotice(&n)) break;
            }
            const int64_t now = time(nullptr);
            const bool late = latiddo_clock::IsValid() && n.rang > 0 && now - n.rang > rules::kLateSeconds;
            const rules::Message m = rules::NoticeMessage(n, Local(n.at), Local(now), late);
            for (int64_t chat : s.ids) {
                if (chat <= 0 || std::find(n.sent_to.begin(), n.sent_to.end(), chat) != n.sent_to.end()) {
                    continue;
                }
                const Reply r = Call("sendMessage", rules::SendBody(chat, m.text, m.markup));
                if (!r.net_ok) {
                    return false;  // no network: this notice and the rest, later
                }
                if (!r.Ok()) {
                    ESP_LOGW(TAG, "Telegram: a reminder notice answered %d", r.status);  // blocked the bot...
                } else if (!n.test && n.closed.how == rules::CloseHow::kNone) {
                    const int64_t message = rules::ParseMessageId(r.body);
                    if (message != 0) sent_.Add({n.id, n.at / 60, chat, message, m.text});
                }
                std::lock_guard<std::mutex> lock(mutex);
                outbox.SentTo(n.id, n.at, chat);
            }
            ESP_LOGI(TAG, "Telegram: %s %lu sent%s", n.test ? "test notice" : "reminder notice",
                     static_cast<unsigned long>(n.id), late ? " (late)" : "");
            std::lock_guard<std::mutex> lock(mutex);
            outbox.PopNotice(n.id, n.at);
        }
        for (;;) {
            rules::Outbox::Closing c;
            {
                std::lock_guard<std::mutex> lock(mutex);
                if (!outbox.FrontClosing(&c)) break;
            }
            if (!CloseNotices(c.id, c.minute, c.closed)) {
                return false;
            }
            std::lock_guard<std::mutex> lock(mutex);
            outbox.PopClosing();
        }
        return true;
    }

private:
    // Every notice sent of the reminder (`id`, set for `minute`): its text and the closing line, without
    // buttons. False when the network failed (the ones not edited are kept for the next try).
    bool CloseNotices(uint32_t id, int64_t minute, const rules::Closed& c, int64_t pressed_chat = 0,
                      int64_t pressed_message = 0, bool* pressed_done = nullptr) {
        const rules::LocalTime now = Local(time(nullptr));
        std::vector<rules::SentNotices::Sent> all = sent_.Take(id, minute);
        for (size_t i = 0; i < all.size(); i++) {
            const auto& s = all[i];
            const Reply r = Call("editMessageText", rules::EditBody(s.chat, s.message, rules::ClosedText(s.text, c, now), ""));
            if (!r.net_ok) {
                for (size_t k = i; k < all.size(); k++) sent_.Add(all[k]);
                return false;
            }
            if (pressed_done != nullptr && s.chat == pressed_chat && s.message == pressed_message) {
                *pressed_done = true;
            }
        }
        return true;
    }

    // The notice whose button was pressed, closed with `c` when the table of sent ones no longer has it (a
    // restart since: «Este recordatorio ya no está»)
    void ClosePressed(const rules::Update& u, const rules::Closed& c) {
        if (u.message_text.empty()) return;
        Call("editMessageText", rules::EditBody(u.chat_id, u.message_id,
                                                 rules::ClosedText(u.message_text, c, Local(time(nullptr))), ""));
    }

    static rules::Message Busy() {
        rules::Message m;
        m.text = "Latiddo está ocupado ahora: prueba otra vez en un momento.";
        return m;
    }

    // ➕ Nuevo: the text kept in the chat, at `at` («YYYY-MM-DD HH:MM») or in `minutes`; then the list. When
    // Latiddo refuses it (20 already, no clock...): why, and «¿Cuándo?» again.
    static rules::Message AddNew(Chat& c, const std::string& at, int minutes) {
        const std::string text = c.reminder_text;
        AddOut out;
        if (!RunInApp<AddOut>(
                [text, at, minutes]() {
                    AddOut o;
                    o.text = ToolText(latiddo_reminders::Add(text, at, true, minutes), &o.ok);
                    return o;
                },
                &out)) {
            return Busy();
        }
        if (out.ok) {
            ESP_LOGI(TAG, "Telegram: a reminder created");
            c.reminder_text.clear();
            c.reminder_until_us = 0;
            return RemindersNow("✅ " + out.text);
        }
        rules::Message m = rules::AskWhen(text, false, Local(time(nullptr)));
        m.text = out.text + "\n\n" + m.text;
        return m;
    }
    void Send(int64_t chat_id, const rules::Message& m, int64_t* message_id = nullptr) {
        const Reply r = Call("sendMessage", rules::SendBody(chat_id, m.text, m.markup));
        if (!r.Ok()) {
            ESP_LOGW(TAG, "Telegram: sendMessage answered %d", r.status);
        } else if (message_id != nullptr) {
            *message_id = rules::ParseMessageId(r.body);
        }
    }

    // The message with the button, changed; a new one when it cannot be changed
    void Edit(const rules::Update& u, const rules::Message& m) {
        const Reply r = Call("editMessageText", rules::EditBody(u.chat_id, u.message_id, m.text, m.markup));
        if (!r.Ok() && !(r.net_ok && rules::NotModified(r.body))) {
            Send(u.chat_id, m);
        }
    }

    // The list with `filter`, remembered as what the chat sees
    static rules::Message ShowList(Chat& c, int filter, const std::string& before) {
        const shop::List list = latiddo_shopping::Snapshot();
        c.view = rules::ViewOf(list, filter);
        return rules::ListMessage(list, filter, before);
    }

    // `text` added to the store of `v` («Cualquier tienda» for Todas), then that list
    static rules::Message AddTo(Chat& c, const rules::ListView& v, const std::string& text) {
        std::string said;
        latiddo_shopping::Portal("add", 0, false, text, rules::StoreOf(latiddo_shopping::Snapshot(), v), "", &said);
        return ShowList(c, rules::FilterOf(latiddo_shopping::Snapshot(), v), said);
    }

    // Someone not allowed (or a group): nothing, except while «Averiguar mi ID»
    void Unknown(const rules::Update& u) {
        if (u.callback || u.chat_type != "private" || u.chat_id <= 0) {
            return;
        }
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (esp_timer_get_time() >= learn_until_us) {
                return;
            }
            bool seen = false;
            for (auto& l : learned) {
                if (l.id == u.chat_id) {
                    seen = true;
                    l.name = u.first_name;
                    l.username = u.username;
                }
            }
            if (!seen) {
                if (learned.size() >= rules::kMaxLearned) learned.erase(learned.begin());
                learned.push_back({u.chat_id, u.first_name, u.username});
            }
        }
        ESP_LOGI(TAG, "Telegram: «Averiguar mi ID»: someone wrote, their ID is in the portal");
        rules::Message m;
        m.text = rules::LearnReply(u.chat_id);
        Send(u.chat_id, m);
    }

    void Text(const rules::Update& u) {
        Chat& c = chats_[u.chat_id];
        rules::Waiting waiting = c.Waiting();
        if ((waiting == rules::Waiting::kReminderTime) && !c.HasReminderText()) {
            waiting = rules::Waiting::kNone;
        }
        const rules::Route route = rules::RouteText(u.text, waiting);
        rules::Message m;
        switch (route) {
            case rules::Route::kIgnore:
                return;
            case rules::Route::kWelcome:
                c.StopWaiting();
                m = rules::Welcome(u.first_name);
                break;
            case rules::Route::kList:
                c.StopWaiting();
                m = ShowList(c, rules::kAll, "");
                break;
            case rules::Route::kReminders:
                c.StopWaiting();
                m = RemindersNow();
                break;
            case rules::Route::kMore:
                c.StopWaiting();
                m = rules::MoreMessage();
                break;
            case rules::Route::kHelp:
                c.StopWaiting();
                m.text = rules::HelpText(latiddo_textchat::Enabled());
                m.markup = rules::MainKeyboard();
                break;
            case rules::Route::kAdd:
                c.StopWaiting();
                m = AddTo(c, c.add_view, u.text);
                break;
            case rules::Route::kReminderText: {  // after ➕ Nuevo: what to remember; then «¿Cuándo?»
                bool cut = false;
                const std::string kept = rules::ReminderKept(u.text, &cut);
                if (kept.empty()) return;
                c.StopWaiting();
                c.reminder_text = kept;
                c.reminder_until_us = esp_timer_get_time() + static_cast<int64_t>(rules::kAddWaitSeconds) * 1000000;
                m = rules::AskWhen(kept, cut, Local(time(nullptr)));
                break;
            }
            case rules::Route::kReminderTime: {  // after «Otra…»: «18:30» or «24/12 18:30», nothing else
                std::string at, error;
                if (!rules::ParseWhen(u.text, Local(time(nullptr)), &at, &error)) {
                    c.Wait(rules::Waiting::kReminderTime);  // another go
                    c.reminder_until_us = c.waiting_until_us;
                    m = rules::AskOtherTime(c.reminder_text);
                    m.text = error;
                    break;
                }
                c.StopWaiting();
                m = AddNew(c, at, 0);
                break;
            }
            case rules::Route::kChatEnd:  // 0.6.29: /fin
            case rules::Route::kChatClear: {  // 0.6.29: /borrar, /nuevo
                c.StopWaiting();
                m.text = ChatCommand(route == rules::Route::kChatClear);
                break;
            }
            case rules::Route::kLoose: {
                if (latiddo_textchat::Enabled()) {  // 0.6.28: the user's own AI server: to the AI
                    c.StopWaiting();
                    // 0.6.29: «adiós» / «nada más» end the open conversation, «empezar de cero» erases it
                    const latiddo_text::ChatEnd e = latiddo_text::EndOfChat(u.text);
                    if (e == latiddo_text::ChatEnd::kClear ||
                        (e == latiddo_text::ChatEnd::kEnd && latiddo_textchat::Open())) {
                        m.text = ChatCommand(e == latiddo_text::ChatEnd::kClear);
                        break;
                    }
                    ToAi(u);
                    return;
                }
                m = rules::AskLoose(u.text, rules::StoreOf(latiddo_shopping::Snapshot(), c.view));
                if (latiddo_clock::IsValid() && u.date > 0 && time(nullptr) - u.date > rules::kLateSeconds) {
                    m.text += rules::LateNote();
                }
                int64_t id = 0;
                Send(u.chat_id, m, &id);
                if (id != 0) {
                    if (c.loose.size() >= kMaxLoosePerChat) c.loose.erase(c.loose.begin());
                    c.loose.push_back({id, rules::LooseKept(u.text), c.view});
                }
                return;
            }
        }
        if (latiddo_clock::IsValid() && u.date > 0 && time(nullptr) - u.date > rules::kLateSeconds) {
            m.text += rules::LateNote();
        }
        Send(u.chat_id, m);
    }

    // 0.6.28: a loose text, to the AI as if said aloud (Latiddo stays silent: kTelegram never speaks).
    // «escribiendo…» in the chat while it answers; then its answer (what it said, and the tools it used).
    // This task waits for it (at most kTurnSeconds and a bit): the other messages wait too. Never the
    // words in the log: latiddo_textchat logs the lengths.
    void ToAi(const rules::Update& u) {
        namespace tc = latiddo_textchat_rules;
        const bool late = latiddo_clock::IsValid() && u.date > 0 && time(nullptr) - u.date > rules::kLateSeconds;
        const std::string text = u.text;
        AiOut out;
        rules::Message m;
        if (!RunInApp<AiOut>(
                [text]() {
                    AiOut o;
                    o.id = latiddo_textchat::Start(tc::Channel::kTelegram, text, &o.refusal, nullptr);
                    return o;
                },
                &out)) {
            Send(u.chat_id, Busy());
            return;
        }
        if (out.id == 0) {
            m.text = out.refusal;
        } else {
            const int64_t until = esp_timer_get_time() + static_cast<int64_t>(tc::kTurnSeconds + 5) * 1000000;
            int64_t typing_at = 0;
            bool got = false;
            while (esp_timer_get_time() < until) {
                if (esp_timer_get_time() >= typing_at) {
                    Call("sendChatAction", rules::TypingBody(u.chat_id));
                    typing_at = esp_timer_get_time() + static_cast<int64_t>(tc::kTypingSeconds) * 1000000;
                }
                if (latiddo_textchat::Result(out.id, &m.text)) {
                    got = true;
                    break;
                }
                vTaskDelay(pdMS_TO_TICKS(500));
            }
            if (!got) {
                m.text = rules::AiNoAnswer();
            }
        }
        if (late) {
            m.text += rules::LateNote();
        }
        Send(u.chat_id, m);
    }

    // 0.6.29: /fin (or «adiós») and /borrar, /nuevo (or «empezar de cero»): the sentence for the chat.
    // One conversation for the portal and Telegram: erasing empties the portal's history too.
    static std::string ChatCommand(bool clear) {
        if (!latiddo_textchat::Enabled()) {
            return latiddo_textchat_rules::kCloudText;
        }
        std::string reply;
        if (!RunInApp<std::string>(
                [clear]() { return clear ? latiddo_textchat::ClearByUser() : latiddo_textchat::EndByUser(false); },
                &reply)) {
            return Busy().text;
        }
        return reply;
    }

    void Button(const rules::Update& u) {
        rules::Action a;
        std::string toast;
        rules::Message m;
        bool new_message = false;
        Chat& c = chats_[u.chat_id];
        if (!rules::Decode(u.data, &a)) {
            Call("answerCallbackQuery", rules::AnswerBody(u.callback_id, ""));
            return;
        }
        switch (a.kind) {
            case rules::Action::Kind::kList:
                m = ShowList(c, a.filter, "");
                break;
            case rules::Action::Kind::kBought: {
                const shop::List list = latiddo_shopping::Snapshot();
                const shop::Item* item = nullptr;
                for (const auto& i : list.items) {
                    if (i.id == a.id) item = &i;
                }
                if (item == nullptr) {
                    toast = "Eso ya no está en la lista.";
                } else {
                    const bool bought = !item->bought;
                    std::string said;
                    toast = latiddo_shopping::Portal("bought", static_cast<int>(a.id), bought, "", "", "", &said)
                                ? rules::BoughtToast(item->text, bought)
                                : said;
                }
                m = ShowList(c, a.filter, "");
                break;
            }
            case rules::Action::Kind::kClearBought: {
                std::string said;
                latiddo_shopping::Portal("clear_bought", 0, false, "", "", "", &said);
                toast = "🧹 Quitado lo comprado";
                m = ShowList(c, a.filter, "");
                break;
            }
            case rules::Action::Kind::kAdd: {
                const shop::List list = latiddo_shopping::Snapshot();
                c.view = rules::ViewOf(list, a.filter);  // the ➕ of [Mercadona]: to Mercadona
                c.add_view = c.view;
                c.Wait(rules::Waiting::kAdd);
                m = rules::AskAdd(rules::StoreOf(list, c.add_view));
                new_message = true;  // a new message: it brings the fixed keyboard back too
                break;
            }
            case rules::Action::Kind::kYes:
            case rules::Action::Kind::kNo: {
                Loose asked;
                for (auto it = c.loose.begin(); it != c.loose.end(); ++it) {
                    if (it->message_id == u.message_id) {
                        asked = *it;
                        c.loose.erase(it);
                        break;
                    }
                }
                if (a.kind == rules::Action::Kind::kNo) {
                    m.text = "Vale, no lo añado.";
                } else if (asked.text.empty()) {
                    m.text = "Ya no lo recuerdo: escríbelo otra vez.";
                    toast = m.text;
                } else {
                    m = AddTo(c, asked.view, asked.text);  // to the store it asked about
                }
                break;
            }
            case rules::Action::Kind::kReminders:
                m = RemindersNow();
                break;
            case rules::Action::Kind::kStatus:
                m.text = StatusNow();
                m.markup = rules::MoreMessage().markup;
                break;
            case rules::Action::Kind::kHelp:
                m.text = rules::HelpText(latiddo_textchat::Enabled());
                m.markup = rules::MoreMessage().markup;
                break;
            case rules::Action::Kind::kDone:  // ✓ Hecho on a notice, or in the list: only that reminder
            case rules::Action::Kind::kDoneInList: {
                const uint32_t id = a.id;
                const int64_t at = a.minute * 60;
                bool dismissed = false;
                if (!RunInApp<bool>(
                        [id, at]() { return latiddo_reminders::Dismiss(id, at, latiddo_reminders::Closed::kTelegram); },
                        &dismissed)) {
                    toast = Busy().text;
                    break;
                }
                rules::Closed cl;
                if (dismissed) {
                    ESP_LOGI(TAG, "Telegram: reminder %lu done", static_cast<unsigned long>(id));
                    cl.how = rules::CloseHow::kTelegram;
                    cl.when = Local(time(nullptr));
                    cl.who = people_ > 1 ? rules::Who(u.first_name) : "";
                    toast = "✅ Hecho";
                } else {
                    cl.how = rules::CloseHow::kGone;
                    toast = rules::kGoneToast;
                }
                bool pressed_done = false;
                CloseNotices(id, a.minute, cl, u.chat_id, u.message_id, &pressed_done);
                if (a.kind == rules::Action::Kind::kDoneInList) {
                    m = RemindersNow();
                } else if (!pressed_done) {
                    ClosePressed(u, cl);
                }
                break;
            }
            case rules::Action::Kind::kSnooze: {  // ⏰ 10 min: the same text again in 10 min
                const uint32_t id = a.id;
                const int64_t at = a.minute * 60;
                SnoozeOut out;
                if (!RunInApp<SnoozeOut>(
                        [id, at]() {
                            SnoozeOut o;
                            o.text = ToolText(latiddo_reminders::Snooze(id, at, rules::kSnoozeMinutes, &o.at, &o.gone),
                                              &o.ok);
                            return o;
                        },
                        &out)) {
                    toast = Busy().text;
                    break;
                }
                rules::Closed cl;
                if (out.ok) {
                    ESP_LOGI(TAG, "Telegram: reminder %lu snoozed", static_cast<unsigned long>(id));
                    cl.how = rules::CloseHow::kSnoozed;
                    cl.when = Local(time(nullptr));
                    cl.snooze_at = Local(out.at);
                    toast = rules::SnoozedToast(cl.snooze_at, cl.when);
                } else if (out.gone) {
                    cl.how = rules::CloseHow::kGone;
                    toast = rules::kGoneToast;
                } else {
                    toast = out.text;  // it could not be added (20 already...): it keeps ringing
                    break;
                }
                bool pressed_done = false;
                CloseNotices(id, a.minute, cl, u.chat_id, u.message_id, &pressed_done);
                if (!pressed_done) {
                    ClosePressed(u, cl);
                }
                break;
            }
            case rules::Action::Kind::kAskDelete:  // 🗑: asks first (D6)
            case rules::Action::Kind::kDelete: {
                ReminderSnapshot s;
                if (!Reminders(&s)) {
                    toast = Busy().text;
                    break;
                }
                const rules::ReminderLine* line = nullptr;
                const std::vector<rules::ReminderLine> lines = Lines(s);
                for (const auto& l : lines) {
                    if (!l.ringing && l.id == a.id && l.at_utc / 60 == a.minute) line = &l;
                }
                if (line == nullptr) {
                    toast = rules::kGoneToast;
                    m = RemindersNow();
                    break;
                }
                if (a.kind == rules::Action::Kind::kAskDelete) {
                    m = rules::AskDelete(*line, Local(time(nullptr)));
                    break;
                }
                const int id = static_cast<int>(a.id);
                AddOut out;  // ok and the sentence
                if (!RunInApp<AddOut>(
                        [id]() {
                            AddOut o;
                            o.text = ToolText(latiddo_reminders::Delete(id), &o.ok);
                            return o;
                        },
                        &out)) {
                    toast = Busy().text;
                    break;
                }
                if (out.ok) ESP_LOGI(TAG, "Telegram: reminder %d deleted", id);
                m = RemindersNow((out.ok ? "🗑 " : "") + out.text);
                break;
            }
            case rules::Action::Kind::kNew:  // ➕ Nuevo: «¿Qué te recuerdo?» (a new message: the fixed keyboard)
                c.Wait(rules::Waiting::kReminderText);
                c.reminder_text.clear();
                m = rules::AskReminderText();
                new_message = true;
                break;
            case rules::Action::Kind::kWhen: {
                if (a.when == rules::WhenChoice::kCancel) {
                    c.StopWaiting();
                    c.reminder_text.clear();
                    m.text = "Vale, no lo apunto.";
                    break;
                }
                if (!c.HasReminderText()) {
                    m.text = "Ya no lo recuerdo: pulsa ➕ Nuevo otra vez.";
                    toast = m.text;
                    break;
                }
                if (a.when == rules::WhenChoice::kOther) {
                    c.Wait(rules::Waiting::kReminderTime);
                    c.reminder_until_us = c.waiting_until_us;
                    m = rules::AskOtherTime(c.reminder_text);
                    break;
                }
                std::string at, error;
                int minutes = 0;
                const rules::LocalTime now = Local(time(nullptr));
                if (!rules::ResolveWhen(a.when, now, &at, &minutes, &error)) {
                    toast = error;
                    m = rules::AskWhen(c.reminder_text, false, now);  // the buttons of now (D7)
                    break;
                }
                c.StopWaiting();
                m = AddNew(c, at, minutes);
                break;
            }
            default:
                break;
        }
        Call("answerCallbackQuery", rules::AnswerBody(u.callback_id, toast));
        if (m.text.empty()) {
            return;
        }
        if (new_message) {
            Send(u.chat_id, m);
        } else {
            Edit(u, m);
        }
    }

    std::string token_;
    std::unique_ptr<Http> http_;
    std::map<int64_t, Chat> chats_;
    rules::SentNotices sent_;  // the notices sent, to edit them when their reminder closes (lost on a restart)
    int people_ = 0;           // allowed people, for «(Ana)» (D2)
};

void Failed(Failure f, int code) {
    const std::string text = rules::FailText(f, code);
    ESP_LOGW(TAG, "Telegram: %s (%d)", ws::FailureId(f), code);
    SetState("error", text);
    Record(f, code);
}

void TaskMain(void*) {
    std::unique_ptr<Bot> b;
    std::string token;
    int64_t offset = 0;
    bool me_ok = false;
    int backoff_ms = 0;
    auto retry = [&]() {
        backoff_ms = backoff_ms == 0 ? 5000 : std::min(backoff_ms * 2, kMaxBackoffMs);
        Wait(backoff_ms);
    };
    for (;;) {
        const rules::Stored s = Snapshot();
        if (!s.Ready()) {
            b.reset();
            token.clear();
            SetState("off", "");
            Wait(60000);
            continue;
        }
        if (s.token != token) {
            b = std::make_unique<Bot>(s.token);  // another bot: from its first message, its chats anew
            token = s.token;
            offset = 0;
            me_ok = false;
            backoff_ms = 0;
            SetState("starting", "Conectando con Telegram…");
        }
        if (!WifiManager::GetInstance().IsConnected()) {
            b->Drop();
            SetState("starting", "Esperando al Wi-Fi…");
            Wait(5000);
            continue;
        }
        if (Application::GetInstance().GetDeviceState() == kDeviceStateUpgrading) {
            b->Drop();  // the update by Wi-Fi wants the memory and the network
            Wait(10000);
            continue;
        }
        if (!b->Open() && !ws::EnoughMemory(Measure(), nullptr)) {
            Failed(Failure::kMemory, 0);
            retry();
            continue;
        }
        if (!me_ok) {
            const Reply r = b->Call("getMe", "{}");
            int code = 0;
            if (!r.Ok()) {
                const Failure f = FailureOf(r, &code);
                Failed(f, code);
                if (f == Failure::kHttp && (code == 401 || code == 404)) {
                    Wait(kBadTokenWaitMs);  // a wrong token: until it is changed (Save wakes the task)
                } else {
                    retry();
                }
                continue;
            }
            std::string user, name;
            if (rules::ParseMe(r.body, &user, &name)) {
                std::lock_guard<std::mutex> lock(mutex);
                bot = "@" + user;
                bot_token = token;
            }
            me_ok = true;
            ESP_LOGI(TAG, "Telegram: the bot answers, waiting for messages");
        }
        // The reminder notices first (D1: a notice that comes during a getUpdates waits for its end,
        // kPollSeconds at most). Without network they stay queued; getUpdates fails too and waits.
        b->Flush(s);
        const Reply r = b->Call("getUpdates", rules::UpdatesBody(offset, rules::kPollSeconds), rules::kPollTimeoutMs);
        if (!r.Ok()) {
            int code = 0;
            const Failure f = FailureOf(r, &code);
            Failed(f, code);
            if (f == Failure::kHttp && (code == 401 || code == 404)) {
                me_ok = false;
                Wait(kBadTokenWaitMs);
            } else {
                retry();
            }
            continue;
        }
        std::vector<rules::Update> updates;
        if (!rules::ParseUpdates(r.body, &updates, &offset)) {
            Failed(Failure::kAnswer, 0);
            retry();
            continue;
        }
        backoff_ms = 0;
        SetState("ok", "Conectado: Latiddo contesta en Telegram.");
        const rules::Stored now = Snapshot();  // the IDs may have changed while it waited
        if (now.token != token) {
            continue;
        }
        for (const auto& u : updates) {
            b->Handle(now, u);
        }
    }
}

void EnsureTask() {
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (task != nullptr || !stored.Ready()) {
            return;
        }
    }
    // HttpClient says «Reusing existing connection» at info level for every request: every 25 s here
    esp_log_level_set("HttpClient", ESP_LOG_WARN);
    TaskHandle_t t = nullptr;
    if (xTaskCreate(TaskMain, "latiddo_tg", kTaskStack, nullptr, 2, &t) != pdPASS) {
        ESP_LOGE(TAG, "Could not start the Telegram task");
        SetState("error", rules::FailText(Failure::kMemory, 0));
        return;
    }
    std::lock_guard<std::mutex> lock(mutex);
    task = t;
}

void TestTask(void* arg) {
    {
        std::unique_ptr<std::string> token(static_cast<std::string*>(arg));
        std::unique_ptr<Http> http;
        std::string text;
        bool ok = false;
        if (!WifiManager::GetInstance().IsConnected()) {
            text = rules::FailText(Failure::kNoWifi, 0);
        } else if (!ws::EnoughMemory(Measure(), nullptr)) {
            text = rules::FailText(Failure::kMemory, 0);
        } else {
            const Reply r = Post(http, rules::Call(*token, "getMe", "{}"), rules::kCallTimeoutMs);
            std::string user, name;
            if (r.Ok() && rules::ParseMe(r.body, &user, &name)) {
                ok = true;
                text = "Funciona: tu bot es @" + user + (name.empty() ? "" : " («" + name + "»)") + ".";
                std::lock_guard<std::mutex> lock(mutex);
                if (stored.token == *token) {
                    bot = "@" + user;
                    bot_token = *token;
                }
            } else {
                int code = 0;
                const Failure f = r.Ok() ? Failure::kAnswer : FailureOf(r, &code);
                text = rules::FailText(f, code);
                Record(f, code);
            }
        }
        http.reset();
        token->assign(token->size(), ' ');
        std::lock_guard<std::mutex> lock(mutex);
        test_state = ok ? TestState::kOk : TestState::kError;
        test_message = text;
    }
    vTaskDelete(nullptr);
}

}  // namespace

void Init() {
    Load();
    latiddo_reminders::SetListener(OnReminder);  // the notices (0.6.25): queued only with a token and a task
    EnsureTask();
}

bool SendTestNotice(std::string* message) {
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (!stored.Ready()) {
            *message = "Primero guarda el token del bot.";
            return false;
        }
        if (People(stored.ids) == 0) {
            *message = "Añade antes tu ID de Telegram (solo chats privados).";
            return false;
        }
        rules::Notice n;
        n.test = true;
        n.rang = time(nullptr);
        outbox.Notify(n);
    }
    EnsureTask();
    Kick();
    ESP_LOGI(TAG, "Telegram: test notice queued");
    *message = "Enviado: llegará a cada ID permitido en unos segundos (hasta medio minuto).";
    return true;
}

std::string SettingsJson() {
    rules::View v;
    std::lock_guard<std::mutex> lock(mutex);
    v.stored = stored;
    v.bot = bot_token == stored.token ? bot : "";
    v.state = stored.Ready() ? state : "off";
    v.state_message = stored.Ready() ? state_message : "";
    v.test_state = test_state == TestState::kNone      ? ""
                   : test_state == TestState::kRunning ? "running"
                   : test_state == TestState::kOk      ? "ok"
                                                       : "error";
    v.test_message = test_message;
    const int64_t left_us = learn_until_us - esp_timer_get_time();
    v.learn_left_s = left_us > 0 ? static_cast<int>((left_us + 999999) / 1000000) : 0;
    v.learned = learned;
    return rules::PortalJson(v);  // the token masked (tests/telegram_test.cc)
}

bool Save(const std::string& action, const std::string& token, bool has_token, const std::string& ids, bool has_ids,
          bool reminders, bool has_reminders, std::string* message) {
    bool ok = false;
    {
        std::lock_guard<std::mutex> lock(mutex);
        rules::Stored next;
        if (rules::ApplySave(stored, action, token, has_token, ids, has_ids, reminders, has_reminders, &next, message)) {
            const rules::Stored old = stored;
            stored = next;
            ok = SaveLocked();
            if (!ok) {
                stored = old;
                *message = "No se ha podido guardar en Latiddo.";
            } else {
                if (old.token != stored.token) {
                    test_state = TestState::kNone;  // another bot: the last test says nothing
                    test_message.clear();
                    learned.clear();
                    learn_until_us = 0;
                }
                ESP_LOGI(TAG, "Telegram %s, %u allowed IDs", stored.Ready() ? "set" : "forgotten",
                         static_cast<unsigned>(stored.ids.size()));
            }
        }
    }
    if (ok) {
        EnsureTask();
        Kick();
    }
    return ok;
}

bool StartTest(std::string* message) {
    std::string token;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (!stored.Ready()) {
            *message = "Falta el token del bot.";
            return false;
        }
        if (test_state == TestState::kRunning) {
            *message = "Ya está probando.";
            return true;
        }
        test_state = TestState::kRunning;
        test_message = "Probando…";
        token = stored.token;
    }
    auto* arg = new std::string(token);
    token.assign(token.size(), ' ');
    if (xTaskCreate(TestTask, "latiddo_tgtest", kTestStack, arg, 2, nullptr) != pdPASS) {
        arg->assign(arg->size(), ' ');
        delete arg;
        std::lock_guard<std::mutex> lock(mutex);
        test_state = TestState::kError;
        test_message = rules::FailText(Failure::kMemory, 0);
        *message = test_message;
        return false;
    }
    *message = "Probando…";
    return true;
}

bool StartLearn(std::string* message) {
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (!stored.Ready()) {
            *message = "Primero guarda el token del bot.";
            return false;
        }
        learn_until_us = esp_timer_get_time() + static_cast<int64_t>(rules::kLearnSeconds) * 1000000;
        learned.clear();
    }
    EnsureTask();
    Kick();
    *message = "Escríbele cualquier cosa a tu bot en Telegram en los próximos 2 minutos.";
    return true;
}

std::string LastErrorJson() {
    std::lock_guard<std::mutex> lock(mutex);
    return last_error_json.empty() ? "null" : last_error_json;
}

}  // namespace latiddo_telegram
