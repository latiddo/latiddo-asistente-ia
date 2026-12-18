#include "latiddo_textchat.h"

#include <atomic>
#include <deque>
#include <mutex>
#include <utility>

#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <wifi_manager.h>

#include "application.h"
#include "latiddo_activity.h"
#include "latiddo_alarms.h"
#include "latiddo_chat.h"
#include "latiddo_flight.h"
#include "latiddo_server.h"
#include "latiddo_silence.h"

#define TAG "LatiddoTextChat"

namespace latiddo_textchat {

namespace {

namespace rules = latiddo_textchat_rules;

constexpr int64_t kUsPerS = 1000000;
constexpr size_t kKeep = 4;  // the answers kept for Result()

std::atomic<bool> busy{false};
std::atomic<bool> silent{false};
std::atomic<bool> telegram_turn{false};  // the turn now is Telegram's (Private)
std::atomic<bool> sent{false};           // 0.6.31: the turn's text went to the server
std::mutex mutex;                 // the turn's texts (the network task adds, the application task ends)
rules::Turn turn;
uint32_t turn_id = 0;             // the current one, or the last
int64_t started_us = 0;
Channel channel = Channel::kPortal;
std::function<void(const std::string&)> on_done;   // application task only
std::deque<std::pair<uint32_t, std::string>> done;  // under mutex
uint32_t boot_id = 0;
esp_timer_handle_t tick_timer = nullptr;

// 0.6.29: the conversation. `alive` from its first message until it ends; `window_end_us` set after
// each answer (0 during a turn). Application task, read by any (atomics).
std::atomic<bool> alive{false};
std::atomic<int64_t> window_end_us{0};
int64_t last_sent_us = 0;
std::atomic<bool> portal_in{false};  // the portal took part: «Conversación abierta», the grey line
bool had_window = false;             // an answer came: there was a conversation to end (the grey line)

const char* ChannelName(Channel c) {
    return c == Channel::kTelegram ? "Telegram" : "portal";
}

void StopTick() {
    if (tick_timer != nullptr) {
        esp_timer_stop(tick_timer);
    }
}

// The conversation is over: the portal's grey line (only when it took part) and, when `close` and
// nothing else uses it, the connection closed (the server forgets the context)
void EndWindow(rules::Close why, bool close) {
    if (!alive.exchange(false)) {
        return;
    }
    window_end_us = 0;
    StopTick();
    const bool portal = portal_in.exchange(false);
    const bool shown = portal && (had_window || why == rules::Close::kFarewell);
    had_window = false;
    static const char* const kWhy[] = {"2 min without writing", "ended by the user", "erased",
                                       "the voice goes on", "the AI said goodbye", "no answer",
                                       "the connection closed", "a message from the other channel"};
    ESP_LOGI(TAG, "Text chat: conversation over (%s)%s", kWhy[static_cast<int>(why)],
             portal ? "" : ", not shown in the portal");
    latiddo_chat::ConversationOver(shown ? rules::Separator(why) : std::string());
    auto& app = Application::GetInstance();
    // 0.6.31: a timed-out channel too (LatiddoChannelExists): left open, its close came over the next one
    if (close && !busy.load() && app.GetDeviceState() == kDeviceStateIdle && app.LatiddoChannelExists()) {
        app.LatiddoEndConversation("text chat: conversation over");
    }
}

// Every second during a turn and an open conversation (application task)
void Tick() {
    const int64_t now = esp_timer_get_time();
    if (busy.load()) {
        if (now - started_us < static_cast<int64_t>(rules::kTurnSeconds) * kUsPerS) {
            return;
        }
        ESP_LOGW(TAG, "Text chat: no answer in %d s", rules::kTurnSeconds);
        Over(rules::End::kTimeout);
        Application::GetInstance().LatiddoEndConversation("text chat: no answer in time");
        return;
    }
    const int64_t end = window_end_us.load();
    if (!alive.load()) {
        StopTick();
    } else if (end != 0 && now >= end) {
        EndWindow(rules::Close::kTimeout, true);
    }
}

void ArmTick() {
    if (tick_timer == nullptr) {
        esp_timer_create_args_t args = {};
        args.callback = [](void*) { Application::GetInstance().Schedule([]() { Tick(); }); };
        args.dispatch_method = ESP_TIMER_TASK;
        args.name = "latiddo_textchat";
        args.skip_unhandled_events = true;
        if (esp_timer_create(&args, &tick_timer) != ESP_OK) {
            tick_timer = nullptr;
            return;
        }
    }
    esp_timer_stop(tick_timer);
    esp_timer_start_periodic(tick_timer, kUsPerS);
}

}  // namespace

bool Enabled() {
    return latiddo_server::Custom();
}

uint32_t Boot() {
    if (boot_id == 0) {
        boot_id = esp_random() | 1;
    }
    return boot_id;
}

uint32_t Start(Channel ch, const std::string& text, std::string* refusal,
               std::function<void(const std::string& answer)> on_answer) {
    auto& app = Application::GetInstance();
    const std::string cleaned = rules::Clean(text);
    rules::Situation s;
    s.custom = Enabled();
    s.wifi = WifiManager::GetInstance().IsConnected();
    s.idle = app.GetDeviceState() == kDeviceStateIdle && !latiddo_alarms::Ringing();
    s.turn = busy.load();
    const rules::Refusal why = rules::Check(s, cleaned);
    if (why != rules::Refusal::kNone) {
        if (refusal != nullptr) *refusal = rules::RefusalText(why);
        ESP_LOGI(TAG, "Text chat (%s): not sent (%d)", ChannelName(ch), static_cast<int>(why));
        return 0;
    }
    const bool speak = rules::Speaks(ch, latiddo_silence::Muted(), latiddo_flight::Active());
    {
        std::lock_guard<std::mutex> lock(mutex);
        turn = rules::Turn{};
        turn_id++;
        if (turn_id == 0) turn_id = 1;
    }
    // the open conversation goes on: its connection is open and the message comes from the same channel
    const bool connected = app.LatiddoChannelOpen();
    const bool again = rules::SameConversation(alive.load(), connected, channel, ch);
    // 0.6.31: from the other channel (Telegram / portal): a new conversation on a new connection
    const bool other = alive.load() && connected && channel != ch;
    if (!again && alive.load()) {
        // its connection is gone, or the other channel: a new one
        EndWindow(other ? rules::Close::kChannel : rules::Close::kConnection, false);
    }
    channel = ch;
    on_done = std::move(on_answer);
    started_us = esp_timer_get_time();
    last_sent_us = started_us;
    window_end_us = 0;
    silent = !speak;
    telegram_turn = ch == Channel::kTelegram;
    sent = false;
    alive = true;
    if (ch == Channel::kPortal) portal_in = true;
    busy = true;
    // never the words: only how long, where from, aloud or not
    ESP_LOGI(TAG, "Text chat: a message of %u characters from the %s for the AI (%s, %s)",
             static_cast<unsigned>(rules::Chars(cleaned)), ChannelName(ch), speak ? "aloud" : "silent",
             again ? "same conversation" : "new conversation");
    latiddo_activity::Notify("text chat");
    if (!app.LatiddoSendText(cleaned, other, rules::Source(ch, s.custom))) {
        busy = false;
        silent = false;
        telegram_turn = false;
        EndWindow(rules::Close::kConnection, false);
        if (refusal != nullptr) *refusal = rules::RefusalText(rules::Refusal::kBusy);
        return 0;
    }
    ArmTick();
    return turn_id;
}

bool Result(uint32_t id, std::string* answer) {
    std::lock_guard<std::mutex> lock(mutex);
    for (const auto& d : done) {
        if (d.first == id) {
            if (answer != nullptr) *answer = d.second;
            return true;
        }
    }
    return false;
}

void AddStatus(cJSON* root) {
    cJSON* ai = cJSON_AddObjectToObject(root, "ai");
    cJSON_AddBoolToObject(ai, "on", Enabled());
    cJSON_AddBoolToObject(ai, "busy", busy.load());
    // Telegram stays out of what is seen at home: a conversation only Telegram took part in is not shown
    const bool open = Open() && portal_in.load();
    cJSON_AddBoolToObject(ai, "open", open);
    cJSON_AddNumberToObject(ai, "left_s",
                            open ? rules::LeftSeconds(window_end_us.load(), esp_timer_get_time()) : 0);
    std::lock_guard<std::mutex> lock(mutex);
    cJSON_AddNumberToObject(ai, "id", turn_id);
    cJSON_AddNumberToObject(ai, "boot", Boot());
}

bool Open() {
    return alive.load() && !busy.load() && window_end_us.load() != 0;
}

std::string EndByUser(bool from_portal) {
    if (busy.load()) {
        return rules::kAnsweringText;
    }
    if (!Open() || (from_portal && !portal_in.load())) {
        return rules::kNoConversationText;
    }
    EndWindow(rules::Close::kEnded, true);
    return rules::kEndedText;
}

std::string ClearByUser() {
    if (busy.load()) {
        return rules::kAnsweringText;
    }
    EndWindow(rules::Close::kCleared, true);  // no grey line: the history goes
    latiddo_chat::Clear();
    ESP_LOGI(TAG, "Text chat: erased (the portal's history and the chat's questions)");
    return rules::kClearedText;
}

bool Busy() {
    return busy.load();
}

bool Silent() {
    return busy.load() && silent.load();
}

bool Private() {
    return busy.load() && telegram_turn.load();
}

void Heard(const char* stt) {
    if (!busy.load() || stt == nullptr) return;
    std::lock_guard<std::mutex> lock(mutex);
    rules::Heard(&turn, stt);
}

void Sent() {
    if (busy.load()) sent = true;
}

void NotDone(const char* tool) {
    if (!busy.load() || tool == nullptr) return;
    std::lock_guard<std::mutex> lock(mutex);
    rules::NotDone(&turn, tool);
}

void Said(const char* sentence) {
    if (!busy.load() || sentence == nullptr) return;
    std::lock_guard<std::mutex> lock(mutex);
    rules::Said(&turn, sentence);
}

void Over(rules::End how) {
    if (!busy.load()) {
        return;
    }
    how = rules::Settle(how, sent.load());  // 0.6.31: over before the text went: «no he podido enviarlo»
    std::string answer;
    size_t tools = 0;
    uint32_t id = 0;
    bool farewell = false;
    {
        std::lock_guard<std::mutex> lock(mutex);
        answer = rules::Answer(turn, how);
        tools = turn.tools.size();
        farewell = turn.farewell;
        id = turn_id;
        done.emplace_back(id, answer);
        while (done.size() > kKeep) done.pop_front();
    }
    static const char* const kHow[] = {"answered", "no answer in time", "the voice took over", "no server",
                                       "not sent (the turn ended before)"};
    ESP_LOGI(TAG, "Text chat: %s in %lld ms, %u characters, %u tools (%s)", kHow[static_cast<int>(how)],
             static_cast<long long>((esp_timer_get_time() - started_us) / 1000),
             static_cast<unsigned>(rules::Chars(answer)), static_cast<unsigned>(tools), ChannelName(channel));
    auto callback = std::move(on_done);
    on_done = nullptr;
    if (callback) {
        callback(answer);  // first (the portal's history), so «not busy» always comes with the answer
    }
    busy = false;
    silent = false;
    telegram_turn = false;
    sent = false;
    // 0.6.29: the conversation after the turn
    auto& app = Application::GetInstance();
    const bool open = app.LatiddoChannelOpen();
    if (how == rules::End::kDone && open && !farewell) {
        window_end_us = rules::WindowEndUs(esp_timer_get_time(), last_sent_us);
        had_window = true;
        ESP_LOGI(TAG, "Text chat: conversation open for %d s", rules::LeftSeconds(window_end_us.load(), esp_timer_get_time()));
        // the tick keeps running: it ends the conversation on time
    } else if (how == rules::End::kDone && farewell) {
        EndWindow(rules::Close::kFarewell, true);
    } else if (how == rules::End::kInterrupted && open) {
        EndWindow(rules::Close::kVoice, false);  // the voice goes on in this connection
    } else if (how == rules::End::kTimeout) {
        EndWindow(rules::Close::kNoAnswer, true);
    } else {
        EndWindow(rules::Close::kConnection, false);
    }
}

void VoiceTookOver() {
    if (busy.load()) {
        Over(rules::End::kInterrupted);
        return;
    }
    EndWindow(rules::Close::kVoice, false);  // the voice goes on with the context
}

void ChannelClosed() {
    if (busy.load()) {
        return;  // the turn ends when the device is back to idle (Over)
    }
    EndWindow(rules::Close::kConnection, false);
}

}  // namespace latiddo_textchat
