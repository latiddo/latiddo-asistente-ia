#include "latiddo_infos.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <memory>
#include <mutex>

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <wifi_manager.h>

#include "application.h"
#include "board.h"
#include "latiddo_activity.h"
#include "latiddo_claude.h"
#include "latiddo_clock.h"
#include "latiddo_face.h"    // «En reposo, mostrar» (0.6.17: the round skips its page)
#include "latiddo_flight.h"
#include "latiddo_focus.h"
#include "latiddo_habits.h"
#include "latiddo_reminders.h"
#include "latiddo_shopping.h"
#include "settings.h"

#define TAG "LatiddoInfos"

namespace latiddo_infos {

namespace {

constexpr const char* kNvs = "latiddo_info";
constexpr int64_t kFailRetrySeconds = 5 * 60;  // Open-Meteo did not answer: again in 5 min
constexpr uint32_t kFetchStack = 8192;
constexpr int64_t kBridgeFirstSeconds = 60;           // the first ask, after start-up
constexpr int64_t kBridgeEverySeconds = 12 * 3600;
constexpr int64_t kBridgeRetrySeconds = 30 * 60;

std::mutex mutex;  // everything below

// Pages
Page page = Page::kNone;
int64_t opened_us = 0;
int page_timeout_ms = kTimeoutMs;  // ShowClaude(): shorter; kFixed (0): no timeout (the shopping list)
bool shop_saw_idle = false;        // kShopping, kPortal: standby seen since it opened (a new conversation closes it)
PortalView portal;                 // kPortal (0.6.18): as it was when its card opened
NextReminder next_reminder;

// Claude
bool claude_known = false;
latiddo_info_data::Claude claude;

// City and weather
City city;
bool city_known = false;
uint32_t city_gen = 0;  // a new city: a weather fetch for the old one is thrown away
bool weather_known = false;
latiddo_info_data::Weather weather;
int64_t weather_at = 0;  // MonoSeconds() of the fetch
int64_t next_fetch = 0;  // MonoSeconds() of the next try
std::atomic<bool> fetching{false};  // one HTTPS fetch at a time (weather or bridge)
esp_timer_handle_t weather_timer = nullptr;

// The bridge version on the release site
std::string bridge_latest;
int64_t bridge_next = kBridgeFirstSeconds;

int64_t NowUs() {
    return esp_timer_get_time();
}

Page CurrentLocked() {
    if (page != Page::kNone && page_timeout_ms != kFixed &&
        NowUs() - opened_us > static_cast<int64_t>(page_timeout_ms) * 1000) {
        ESP_LOGI(TAG, "Info screen: %d s without a press, back to the face", page_timeout_ms / 1000);
        page = Page::kNone;
    }
    return page;
}

// Application task: the screen after the one on view (0.6.17, latiddo_infos_rules::Following: the
// page opened, else the standby screen of «En reposo, mostrar», else the face)
void Advance() {
    auto& app = Application::GetInstance();
    if (app.GetDeviceState() != kDeviceStateIdle || latiddo_focus::Active() ||
        !latiddo_reminders::Ringing().empty()) {
        ESP_LOGI(TAG, "Button: not in standby (or an alert / the Focus), no info screen");
        return;
    }
    // The reminder of its page, taken now (latiddo_reminders lives in this task)
    NextReminder r;
    const auto list = latiddo_reminders::Reminders();  // sorted by time
    if (!list.empty()) {
        r.any = true;
        r.at = list[0].at;
        r.text = list[0].text;
        r.more = static_cast<int>(list.size()) - 1;
    }
    Page next = Page::kNone;
    RoundData d;
    d.habits = latiddo_habits::Any();
    d.shopping = latiddo_shopping::Pending() > 0;  // 0.6.16: after Claude, skipped with nothing to buy
    const latiddo_face_rules::Rest rest_setting = latiddo_face::GetRest();
    const bool flight = latiddo_flight::Active();
    Page rest = Page::kNone;
    Page from = Page::kNone;
    {
        std::lock_guard<std::mutex> lock(mutex);
        d.claude = claude_known;
        rest = RestPage(rest_setting, claude_known, flight);
        from = CurrentLocked();
        // the fixed list (or the Claude jump) as any page: the round goes on from it. The «Portal»
        // card (0.6.18) is no step of the round: a press closes it
        next = from == Page::kPortal ? Page::kNone : Following(from, rest, d);
        page = next;
        opened_us = NowUs();
        page_timeout_ms = kTimeoutMs;
        shop_saw_idle = true;  // opened in standby
        next_reminder = r;
    }
    if (next == Page::kShopping) {
        latiddo_shopping::ShowRound();  // the whole list, not the last voice change
    }
    // One name per Page, in its order (0.6.11: the two habit pages had none since 0.6.1, and the log
    // read past the end of the list: a crash on the Waveshare with habits, «Hábitos» → next page)
    static const char* const kNames[] = {"face", "Inicio", "Recordatorio", "Hábitos", "Hábitos (lista)", "Claude",
                                         "Lista de la compra", "Portal"};
    static_assert(sizeof(kNames) / sizeof(kNames[0]) == static_cast<size_t>(Page::kPortal) + 1,
                  "kNames: one name per Page");
    // 0.6.17: from which screen to which, so the serial log shows the round (kNone: the standby
    // screen of «En reposo, mostrar», else the face)
    const auto name = [rest](Page p) -> const char* {
        if (p != Page::kNone) return kNames[static_cast<int>(p)];
        return rest == Page::kHome ? "standby (Tiempo)" : rest == Page::kClaude ? "standby (Claude)" : "face";
    };
    ESP_LOGI(TAG, "Info screens: %s -> %s", name(from), name(next));
    if (next != Page::kNone) {
        latiddo_activity::Notify("info screen");  // wakes the dimmed screen on battery
    }
}

// ---------------------------------------------------------------- weather

void FetchTask(void*) {
    // Everything in this block: vTaskDelete never returns, so what is still alive when it is called is
    // never destroyed (0.6.17: the city and the URL stayed in RAM after every fetch, every 30 min)
    {
        City c;
        uint32_t gen = 0;
        {
            std::lock_guard<std::mutex> lock(mutex);
            c = city;
            gen = city_gen;
        }
        bool ok = false;
        const std::string url = latiddo_info_data::OpenMeteoUrl(c.lat, c.lon);
        ESP_LOGI(TAG, "Weather for %s (internal RAM free %u)", c.name.c_str(),
                 static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
        auto network = Board::GetInstance().GetNetwork();
        std::unique_ptr<Http> http;
        if (network != nullptr) {
            http = network->CreateHttp(0);
        }
        if (http != nullptr) {
            http->SetHeader("User-Agent", "Latiddo");
            if (auto opened = http->Open("GET", url); !opened) {
                ESP_LOGW(TAG, "Weather: could not connect (%s)", opened.error().ToString().c_str());
            } else {
                auto status = http->GetStatusCode();
                const std::string body = http->ReadAll();
                http->Close();
                latiddo_info_data::Weather w;
                if (!status || *status != 200) {
                    ESP_LOGW(TAG, "Weather: HTTP %d", status ? *status : -1);
                } else if (!latiddo_info_data::ParseOpenMeteo(body, &w)) {
                    ESP_LOGW(TAG, "Weather: answer not understood (%u bytes)", static_cast<unsigned>(body.size()));
                } else {
                    ok = true;
                    {
                        std::lock_guard<std::mutex> lock(mutex);
                        if (gen == city_gen) {
                            weather = w;
                            weather_known = true;
                            weather_at = MonoSeconds();
                        }
                    }
                    if (!w.timezone.empty()) {
                        latiddo_clock::OnCityZone(w.timezone, w.has_offset, w.utc_offset);  // «Automática»
                    }
                    ESP_LOGI(TAG, "Weather %s: %s, %s", c.name.c_str(), latiddo_info_data::Degrees(w.temp).c_str(),
                             latiddo_info_data::Word(w.code));
                }
            }
        }
        http.reset();
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (gen == city_gen) {
                next_fetch = MonoSeconds() + (ok ? kWeatherEverySeconds : kFailRetrySeconds);
            }
        }
    }
    fetching = false;
    vTaskDelete(nullptr);
}

// The bridge version published on the release site (latest.json, "bridge_version")
void BridgeFetchTask(void*) {
    bool ok = false;
    auto network = Board::GetInstance().GetNetwork();
    std::unique_ptr<Http> http;
    if (network != nullptr) {
        http = network->CreateHttp(0);
    }
    if (http != nullptr) {
        http->SetHeader("User-Agent", "Latiddo");
        if (auto opened = http->Open("GET", kBridgeLatestUrl); !opened) {
            ESP_LOGW(TAG, "Bridge version: could not connect (%s)", opened.error().ToString().c_str());
        } else {
            auto status = http->GetStatusCode();
            const std::string body = http->ReadAll();
            http->Close();
            std::string v;
            if (!status || *status != 200) {
                ESP_LOGW(TAG, "Bridge version: HTTP %d", status ? *status : -1);
            } else if (!latiddo_info_data::ParseBridgeLatest(body, &v)) {
                ESP_LOGW(TAG, "Bridge version: not in latest.json (%u bytes)", static_cast<unsigned>(body.size()));
            } else {
                ok = true;
                std::lock_guard<std::mutex> lock(mutex);
                if (bridge_latest != v) {
                    ESP_LOGI(TAG, "Bridge version published: %s", v.c_str());
                }
                bridge_latest = v;
            }
        }
    }
    http.reset();
    {
        std::lock_guard<std::mutex> lock(mutex);
        bridge_next = MonoSeconds() + (ok ? kBridgeEverySeconds : kBridgeRetrySeconds);
    }
    fetching = false;
    vTaskDelete(nullptr);
}

// esp_timer task, every 10 s: a fetch (weather, else the bridge version) when one is due and the
// robot is free
void WeatherCheck(void*) {
    if (fetching.load()) {
        return;
    }
    bool weather_due = false;
    bool bridge_due = false;
    {
        std::lock_guard<std::mutex> lock(mutex);
        weather_due = city_known && MonoSeconds() >= next_fetch;
        bridge_due = MonoSeconds() >= bridge_next;
    }
    if (!weather_due && !bridge_due) {
        return;
    }
    const bool idle = Application::GetInstance().GetDeviceState() == kDeviceStateIdle;
    const size_t heap = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    if (!idle || !WifiManager::GetInstance().IsConnected() || heap < kMinInternalHeap) {
        if (!idle) {
            ESP_LOGD(TAG, "Weather / bridge version: not now (conversation)");
        } else if (heap < kMinInternalHeap) {
            ESP_LOGW(TAG, "Weather / bridge version: not now, internal RAM free %u", static_cast<unsigned>(heap));
        }
        std::lock_guard<std::mutex> lock(mutex);
        if (weather_due) {
            next_fetch = MonoSeconds() + kWeatherRetrySeconds;
        }
        if (bridge_due) {
            bridge_next = MonoSeconds() + kWeatherRetrySeconds;
        }
        return;
    }
    fetching = true;
    if (xTaskCreate(weather_due ? FetchTask : BridgeFetchTask, weather_due ? "latiddo_wx" : "latiddo_br",
                    kFetchStack, nullptr, 2, nullptr) != pdPASS) {
        ESP_LOGW(TAG, "Weather / bridge version: no RAM for the task");
        fetching = false;
        std::lock_guard<std::mutex> lock(mutex);
        if (weather_due) {
            next_fetch = MonoSeconds() + kWeatherRetrySeconds;
        } else {
            bridge_next = MonoSeconds() + kWeatherRetrySeconds;
        }
    }
}

bool ValidCity(const City& c) {
    return !c.name.empty() && c.name.size() <= kMaxCityName && std::isfinite(c.lat) && std::isfinite(c.lon) &&
           c.lat >= -90 && c.lat <= 90 && c.lon >= -180 && c.lon <= 180;
}

}  // namespace

int64_t MonoSeconds() {
    return esp_timer_get_time() / 1000000;
}

void Init() {
    if (weather_timer != nullptr) {
        return;
    }
    {
        Settings settings(kNvs, false);
        City c;
        c.name = settings.GetString("city");
        c.lat = atof(settings.GetString("lat", "nan").c_str());
        c.lon = atof(settings.GetString("lon", "nan").c_str());
        std::lock_guard<std::mutex> lock(mutex);
        if (ValidCity(c)) {
            city = c;
            city_known = true;
            ESP_LOGI(TAG, "City: %s (%.4f, %.4f)", c.name.c_str(), c.lat, c.lon);
        }
        next_fetch = MonoSeconds() + kFirstWeatherSeconds;
    }
    esp_timer_create_args_t args = {};
    args.callback = WeatherCheck;
    args.name = "latiddo_wx";
    args.dispatch_method = ESP_TIMER_TASK;
    args.skip_unhandled_events = true;
    if (esp_timer_create(&args, &weather_timer) == ESP_OK) {
        esp_timer_start_periodic(weather_timer, 10 * 1000 * 1000);
    }
}

void Step() {
    Application::GetInstance().Schedule([]() { Advance(); });
}

void Click() {
    Application::GetInstance().Schedule([]() {
        // 0.6.22: the shopping list in pages; the double press (Step) leaves it at once
        bool on_list = false;
        {
            std::lock_guard<std::mutex> lock(mutex);
            on_list = CurrentLocked() == Page::kShopping;
        }
        const bool idle = Application::GetInstance().GetDeviceState() == kDeviceStateIdle;
        if (on_list && idle && latiddo_shopping::NextPage()) {
            {
                std::lock_guard<std::mutex> lock(mutex);
                opened_us = NowUs();
                if (page_timeout_ms != kFixed) {
                    page_timeout_ms = kTimeoutMs;  // a voice card's 8 s: now a page of the round
                }
                shop_saw_idle = true;
            }
            latiddo_activity::Notify("info screen");
            return;
        }
        Advance();
    });
}

bool IsOpen() {
    return Current() != Page::kNone;
}

Page Current() {
    std::lock_guard<std::mutex> lock(mutex);
    return CurrentLocked();
}

void ShowClaude(int ms) {
    std::lock_guard<std::mutex> lock(mutex);
    if (!claude_known || page != Page::kNone) {
        return;
    }
    page = Page::kClaude;
    opened_us = NowUs();
    page_timeout_ms = ms;
    ESP_LOGI(TAG, "Info screens: Claude for %d s (the usage changed)", ms / 1000);
}

void ShowShopping(int ms) {
    bool fixed = false;
    {
        std::lock_guard<std::mutex> lock(mutex);
        // a voice change on the fixed list («muéstrame la lista», then «añade pan»): it stays fixed
        fixed = ms == kFixed || (page == Page::kShopping && page_timeout_ms == kFixed);
        if (page != Page::kShopping) {
            shop_saw_idle = false;  // opened in a conversation: that one does not close it
        }
        page = Page::kShopping;
        opened_us = NowUs();
        page_timeout_ms = fixed ? kFixed : ms;
    }
    if (fixed) {
        ESP_LOGI(TAG, "Info screens: the shopping list, fixed (until a press or another thing)");
    } else {
        ESP_LOGI(TAG, "Info screens: the shopping list for %d s", ms / 1000);
    }
    latiddo_activity::Notify("shopping list");
}

void ShoppingTick(bool idle) {
    std::lock_guard<std::mutex> lock(mutex);
    if (page != Page::kShopping && page != Page::kPortal) {
        return;
    }
    if (idle) {
        shop_saw_idle = true;
    } else if (shop_saw_idle) {
        ESP_LOGI(TAG, "Info screen: a new conversation, %s closed",
                 page == Page::kPortal ? "the Portal card" : "the shopping list");
        page = Page::kNone;
    }
}

void ShowPortal(const std::string& ip, const std::string& name, int ms) {
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (page != Page::kPortal) {
            shop_saw_idle = false;  // opened in a conversation: that one does not close it
        }
        portal.ip = ip;
        portal.name = name;
        page = Page::kPortal;
        opened_us = NowUs();
        page_timeout_ms = ms;
    }
    ESP_LOGI(TAG, "Info screens: the Portal card for %d s (%s, %s)", ms / 1000, ip.c_str(), name.c_str());
    latiddo_activity::Notify("portal card");  // wakes the dimmed screen on battery
}

PortalView Portal() {
    std::lock_guard<std::mutex> lock(mutex);
    return portal;
}

void Close() {
    std::lock_guard<std::mutex> lock(mutex);
    if (page != Page::kNone) {
        ESP_LOGI(TAG, "Info screen closed: the screen is needed");
        page = Page::kNone;
    }
}

NextReminder Reminder() {
    std::lock_guard<std::mutex> lock(mutex);
    return next_reminder;
}

bool SetClaude(const std::string& json, std::string* error) {
    latiddo_info_data::Claude c;
    if (!latiddo_info_data::ParseClaude(json, time(nullptr), MonoSeconds(), &c, error)) {
        ESP_LOGW(TAG, "Claude data refused: %s", error->c_str());
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (!claude_known || c.session != claude.session || c.week != claude.week || c.fable != claude.fable) {
            ESP_LOGI(TAG, "Claude: session %d %%, week %d %%, fable %d", c.session, c.week, c.fable);
        }
        claude = c;
        claude_known = true;
    }
    latiddo_claude::OnUsage(c, c.received);  // the 80 % / 90 % notices, the jump (latiddo_claude)
    return true;
}

std::string BridgeLatest() {
    std::lock_guard<std::mutex> lock(mutex);
    return bridge_latest;
}

bool GetClaude(latiddo_info_data::Claude* out) {
    std::lock_guard<std::mutex> lock(mutex);
    if (claude_known) {
        *out = claude;
    }
    return claude_known;
}

bool GetCity(City* out) {
    std::lock_guard<std::mutex> lock(mutex);
    if (city_known) {
        *out = city;
    }
    return city_known;
}

bool SetCity(const City& c, std::string* error) {
    if (!ValidCity(c)) {
        *error = "Ciudad no válida (nombre de 1 a 60 caracteres, latitud y longitud)";
        return false;
    }
    {
        Settings settings(kNvs, true);
        char buf[24];
        settings.SetString("city", c.name);
        snprintf(buf, sizeof(buf), "%.5f", c.lat);
        settings.SetString("lat", buf);
        snprintf(buf, sizeof(buf), "%.5f", c.lon);
        settings.SetString("lon", buf);
    }
    std::lock_guard<std::mutex> lock(mutex);
    city = c;
    city_known = true;
    city_gen++;
    weather_known = false;
    next_fetch = MonoSeconds();  // the next check (within 10 s), if the robot is free
    ESP_LOGI(TAG, "City set: %s (%.4f, %.4f)", c.name.c_str(), c.lat, c.lon);
    return true;
}

void ClearCity() {
    {
        Settings settings(kNvs, true);
        settings.EraseKey("city");
        settings.EraseKey("lat");
        settings.EraseKey("lon");
    }
    latiddo_clock::OnCityZone("", false, 0);  // no city: «Automática» is the default zone again
    std::lock_guard<std::mutex> lock(mutex);
    city = City{};
    city_known = false;
    city_gen++;
    weather_known = false;
    ESP_LOGI(TAG, "City removed");
}

bool GetWeather(latiddo_info_data::Weather* out, int64_t* age_s) {
    std::lock_guard<std::mutex> lock(mutex);
    if (!city_known || !weather_known) {
        return false;
    }
    *out = weather;
    *age_s = MonoSeconds() - weather_at;
    return true;
}

std::string WeatherSentence() {
    City c;
    if (!GetCity(&c)) {
        return "Elige tu ciudad en Ajustes del portal y te digo el tiempo.";
    }
    latiddo_info_data::Weather w;
    int64_t age = 0;
    if (!GetWeather(&w, &age)) {
        return "Todavía no tengo el tiempo de " + c.name + "; lo pido en cuanto pueda.";
    }
    return latiddo_info_data::Sentence(c.name, w, age);
}

}  // namespace latiddo_infos
