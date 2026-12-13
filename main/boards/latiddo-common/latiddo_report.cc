#include "latiddo_report.h"

#include <ctime>
#include <memory>
#include <mutex>

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_mac.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <wifi_manager.h>

#include "board.h"
#include "latiddo_clock.h"
#include "latiddo_report_rules.h"
#include "latiddo_trace.h"
#include "latiddo_version.h"
#include "settings.h"

#if __has_include("latiddo_commit.h")
#include "latiddo_commit.h"  // written at every build (tools/latiddo_commit.cmake)
#endif
#ifndef LATIDDO_COMMIT
#define LATIDDO_COMMIT "unknown"
#endif

#define TAG "LatiddoReport"

namespace latiddo_report {

namespace {

namespace rules = latiddo_report_rules;

constexpr const char* kNvs = "latiddo_report";
constexpr uint32_t kTaskStack = 8192;   // TLS, as the update (latiddo_ota)
constexpr int kTimeoutMs = 15000;

enum class State { kIdle, kSending, kSent, kError, kLimit };

std::mutex mu;
State state = State::kIdle;
// The internal RAM malloc uses (not the DMA / internal reserve, never used): free and lowest
constexpr uint32_t kGeneralRam = MALLOC_CAP_INTERNAL | MALLOC_CAP_DEFAULT;
bool boot_done = false;

const char* StateName(State s) {
    switch (s) {
        case State::kSending: return "sending";
        case State::kSent: return "sent";
        case State::kError: return "error";
        case State::kLimit: return "limit";
        default: return "idle";
    }
}

// The local day (for the 5 a day), -1 without the clock
int Today() {
    if (!latiddo_clock::IsValid()) {
        return -1;
    }
    const time_t t = time(nullptr);
    struct tm l = {};
    localtime_r(&t, &l);
    return (l.tm_year + 1900) * 400 + l.tm_yday;
}

rules::DayCount LoadCount() {
    Settings s(kNvs, false);
    rules::DayCount c;
    c.day = s.GetInt("day", -1);
    c.sent = s.GetInt("sent", 0);
    return c;
}

void SaveCount(const rules::DayCount& c) {
    Settings s(kNvs, true);
    s.SetInt("day", c.day);
    s.SetInt("sent", c.sent);
}

std::string Device() {
    uint8_t mac[6] = {};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    return rules::DeviceId(mac);
}

rules::Tech TechNow() {
    rules::Tech t;
    t.reset = rules::ResetName(static_cast<int>(esp_reset_reason()));
    t.uptime_s = esp_timer_get_time() / 1000000;
    // the RAM malloc uses; its lowest since the start-up was over (BootTick), not since power-on
    t.heap_internal = heap_caps_get_free_size(kGeneralRam);
    t.heap_internal_min = heap_caps_get_minimum_free_size(kGeneralRam);
    t.psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    t.rssi = WifiManager::GetInstance().IsConnected() ? WifiManager::GetInstance().GetRssi() : 0;
    t.events_json = latiddo_trace::EventsJson(rules::kEvents);
    return t;
}

std::string PayloadOf(const std::string& text_json, bool with_tech) {
    if (!with_tech) {
        return rules::Payload(Device(), rules::BoardKey(BOARD_NAME), LATIDDO_VERSION, LATIDDO_COMMIT, text_json,
                              nullptr);
    }
    const rules::Tech tech = TechNow();
    return rules::Payload(Device(), rules::BoardKey(BOARD_NAME), LATIDDO_VERSION, LATIDDO_COMMIT, text_json, &tech);
}

void Finish(State s) {
    std::lock_guard<std::mutex> lock(mu);
    state = s;
}

void SendTask(void* arg) {
    std::unique_ptr<std::string> body(static_cast<std::string*>(arg));
    State result = State::kError;
    // a network failure (no connection, no answer): once more 5 s later (0.6.13); never after an
    // answer of the web. Only a send that went counts in the day's 5 (below)
    for (int attempt = 0;; attempt++) {
        int code = -1;
        auto network = Board::GetInstance().GetNetwork();
        std::unique_ptr<Http> http = network != nullptr ? network->CreateHttp(0) : nullptr;
        if (http != nullptr) {
            http->SetHeader("User-Agent", "Latiddo/" LATIDDO_VERSION);
            http->SetHeader("Content-Type", "application/json");
            http->SetTimeout(kTimeoutMs);
            http->SetContent(std::string(*body));
            if (auto opened = http->Open("POST", rules::kUrl); opened) {
                auto status = http->GetStatusCode();
                const std::string answer = http->ReadAll();
                code = status ? *status : -1;
                if (code == 200 && answer.find("\"ok\":true") != std::string::npos) {
                    result = State::kSent;
                } else if (code == 429) {
                    result = State::kLimit;  // the web's own limit
                }
                ESP_LOGI(TAG, "Report: HTTP %d (%s)", code, StateName(result));
            } else {
                ESP_LOGW(TAG, "Report: could not connect to latiddo.com");
            }
            http->Close();
        }
        if (!rules::RetryAfter(attempt, code)) {
            break;
        }
        ESP_LOGI(TAG, "Report: the network failed, once more in %d s", rules::kRetryDelayMs / 1000);
        vTaskDelay(pdMS_TO_TICKS(rules::kRetryDelayMs));
    }
    if (result == State::kSent) {
        const int today = Today();
        SaveCount(rules::AfterSend(LoadCount(), today));
    }
    Finish(result);
    vTaskDelete(nullptr);
}

}  // namespace

std::string Start(const std::string& raw_text, bool with_tech) {
    const std::string text = rules::CleanText(raw_text);
    if (text.empty()) {
        return "Escribe qué ha pasado.";
    }
    const int today = Today();
    {
        std::lock_guard<std::mutex> lock(mu);
        if (state == State::kSending) {
            return "Ya se está enviando uno.";
        }
        if (today < 0) {
            state = State::kError;
            return "Latiddo todavía no tiene la hora: prueba en un momento.";
        }
        if (!rules::CanSend(LoadCount(), today)) {
            state = State::kLimit;
            return "Ya has enviado " + std::to_string(rules::kMaxPerDay) + " hoy. Prueba mañana.";
        }
        state = State::kSending;
    }
    auto* body = new std::string(PayloadOf(rules::JsonString(text), with_tech));
    ESP_LOGI(TAG, "Report: %u characters, %u bytes, technical data %s", static_cast<unsigned>(text.size()),
             static_cast<unsigned>(body->size()), with_tech ? "yes" : "no");
    if (xTaskCreate(SendTask, "latiddo_report", kTaskStack, body, 2, nullptr) != pdPASS) {
        delete body;
        Finish(State::kError);
        return "No se ha podido enviar. Prueba más tarde.";
    }
    return "";
}

void BootTick(bool idle, bool wake_word_running) {
    if (boot_done) {
        return;
    }
    const int64_t up_s = esp_timer_get_time() / 1000000;
    if (!((idle && wake_word_running) || up_s >= 60)) {
        return;
    }
    boot_done = true;
    heap_caps_monitor_local_minimum_free_size_start();
    ESP_LOGI(TAG, "Start-up over at %lld s: the internal RAM's lowest counted from here (free %u)",
             static_cast<long long>(up_s), static_cast<unsigned>(heap_caps_get_free_size(kGeneralRam)));
}

std::string StatusJson() {
    State s;
    {
        std::lock_guard<std::mutex> lock(mu);
        s = state;
    }
    const int today = Today();
    const int sent = today < 0 ? 0 : rules::SentToday(LoadCount(), today);
    return std::string("{\"state\":\"") + StateName(s) + "\",\"sent_today\":" + std::to_string(sent) +
           ",\"max\":" + std::to_string(rules::kMaxPerDay) + ",\"preview\":" + PayloadOf("null", true) + "}";
}

}  // namespace latiddo_report
