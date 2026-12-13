#include "latiddo_alarms.h"

#include <atomic>
#include <ctime>
#include <string>
#include <vector>

#include <esp_log.h>
#include <esp_timer.h>
#include <nvs.h>

#include "application.h"
#include "assets/lang_config.h"
#include "audio_codec.h"
#include "backlight.h"
#include "board.h"
#include "display.h"
#include "latiddo_activity.h"
#include "latiddo_alarm_rules.h"
#include "latiddo_clock.h"
#include "latiddo_conversation.h"
#include "latiddo_habits_rules.h"
#include "latiddo_lnvs.h"
#include "mcp_server.h"

#define TAG "LatiddoAlarms"

namespace latiddo_alarms {

namespace rules = latiddo_alarm_rules;
namespace habits = latiddo_habits_rules;

namespace {

constexpr const char* kNamespace = "alarms";
constexpr int64_t kUsPerS = 1000000;

// Application task only
std::vector<rules::Alarm> alarms;
enum class Ring : uint8_t { kNone, kRinging, kSnoozed, kMissed };
Ring ring = Ring::kNone;
int ring_minute = 0;          // the alarm's time, for the texts
int64_t ring_start_us = 0;    // this ringing: the crescendo and the 15 min
int64_t next_beep_us = 0;
int64_t snooze_until_us = 0;
int saved_volume = -1;        // the user's volume while the crescendo changes it
int64_t voice_stop_us = 0;    // «Latiddo» stopped it: «cinco minutos más» (self.alarm.snooze) may follow
constexpr int64_t kVoiceSnoozeUs = 3 * 60 * 1000000LL;
esp_timer_handle_t tick_timer = nullptr;
std::function<void()> wake_handler;

std::atomic<uint8_t> ring_flag{0};  // `ring`, for the buttons (any task)

int64_t NowUs() {
    return esp_timer_get_time();
}

void Publish() {
    ring_flag = static_cast<uint8_t>(ring);
}

void Load() {
    nvs_handle_t nvs;
    if (latiddo_lnvs::Open(kNamespace, NVS_READONLY, &nvs) != ESP_OK) {
        return;  // none saved
    }
    std::string text;
    size_t size = 0;
    if (nvs_get_str(nvs, "list", nullptr, &size) == ESP_OK && size > 0 && size <= 256) {
        text.resize(size);
        if (nvs_get_str(nvs, "list", text.data(), &size) == ESP_OK) {
            text.resize(size - 1);
        } else {
            text.clear();
        }
    }
    nvs_close(nvs);
    if (!rules::Deserialize(text, &alarms)) {
        ESP_LOGW(TAG, "The saved alarms are not understood: none");
        alarms.clear();
    }
    ESP_LOGI(TAG, "%u alarms", static_cast<unsigned>(alarms.size()));
}

bool Save(const std::vector<rules::Alarm>& list) {
    nvs_handle_t nvs;
    esp_err_t err = latiddo_lnvs::Open(kNamespace, NVS_READWRITE, &nvs);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Could not open the alarms (%s)", esp_err_to_name(err));
        return false;
    }
    const std::string text = rules::Serialize(list);
    err = text.empty() ? nvs_erase_key(nvs, "list") : nvs_set_str(nvs, "list", text.c_str());
    if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
    if (err == ESP_OK) err = nvs_commit(nvs);
    nvs_close(nvs);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Could not save the alarms (%s)", esp_err_to_name(err));
    }
    return err == ESP_OK;
}

// The 1 s tick: while there are alarms, or one rings / waits / is on screen
void Rearm() {
    const bool want = !alarms.empty() || ring != Ring::kNone;
    const bool running = esp_timer_is_active(tick_timer);
    if (want && !running) {
        esp_timer_start_periodic(tick_timer, kUsPerS);
    } else if (!want && running) {
        esp_timer_stop(tick_timer);
    }
}

// Local day (latiddo_habits_rules::DayNumber) and minute; false without a clock
bool LocalNow(int* day, int* minute) {
    if (!latiddo_clock::IsValid()) {
        return false;
    }
    const time_t t = time(nullptr);
    struct tm tm_local = {};
    localtime_r(&t, &tm_local);
    *day = habits::DayNumber(tm_local.tm_year + 1900, tm_local.tm_mon + 1, tm_local.tm_mday);
    *minute = tm_local.tm_hour * 60 + tm_local.tm_min;
    return true;
}

void SetRingVolume(int volume) {
    auto codec = Board::GetInstance().GetAudioCodec();
    if (saved_volume < 0) {
        saved_volume = codec->output_volume();
        codec->SetVolumeSaved(false);  // not written at every beep; the user's comes back after
    }
    codec->SetOutputVolume(volume);
}

void RestoreVolume() {
    if (saved_volume < 0) {
        return;
    }
    auto codec = Board::GetInstance().GetAudioCodec();
    codec->SetOutputVolume(saved_volume);
    codec->SetVolumeSaved(true);
    saved_volume = -1;
}

void Wake() {
    if (wake_handler) {
        wake_handler();
    }
    auto backlight = Board::GetInstance().GetBacklight();
    if (backlight != nullptr) {
        backlight->RestoreBrightness();
    }
}

// The screen back to standby (only when idle: a conversation has its own)
void ClearScreen(const std::string& notice) {
    auto& app = Application::GetInstance();
    if (app.GetDeviceState() != kDeviceStateIdle) {
        return;
    }
    app.DismissAlert();
    auto display = Board::GetInstance().GetDisplay();
    display->UpdateStatusBar(true);
    if (!notice.empty()) {
        display->ShowNotification(notice);
    }
}

void StartRinging(const char* why) {
    ring = Ring::kRinging;
    ring_start_us = NowUs();
    next_beep_us = ring_start_us;
    ESP_LOGI(TAG, "Alarm %s rings (%s)", habits::TimeText(ring_minute).c_str(), why);
    latiddo_activity::Notify("alarm");
    Wake();
    Application::GetInstance().Alert(rules::RingTitle().c_str(), rules::RingMessage(ring_minute).c_str(), "aviso");
    Publish();
    Rearm();
}

void Stop(const char* how) {
    if (ring == Ring::kNone) {
        return;
    }
    ESP_LOGI(TAG, "Alarm %s stopped (%s)", habits::TimeText(ring_minute).c_str(), how);
    const bool was_on_screen = ring == Ring::kRinging || ring == Ring::kMissed;
    RestoreVolume();
    ring = Ring::kNone;
    Publish();
    Rearm();
    ClearScreen(was_on_screen ? "Alarma parada" : "Alarma quitada por hoy");
}

void Snooze(const char* how) {
    if (ring != Ring::kRinging) {
        return;
    }
    RestoreVolume();
    ring = Ring::kSnoozed;
    snooze_until_us = NowUs() + static_cast<int64_t>(rules::kSnoozeMinutes) * 60 * kUsPerS;
    int day = 0, minute = 0;
    const bool clock = LocalNow(&day, &minute);
    ESP_LOGI(TAG, "Alarm %s snoozed (%s): again in %d min", habits::TimeText(ring_minute).c_str(), how,
             rules::kSnoozeMinutes);
    Publish();
    ClearScreen(clock ? rules::SnoozedText(minute + rules::kSnoozeMinutes) : std::string());
}

// self.alarm.snooze: «cinco minutos más» said while it rang («Latiddo» stopped it a moment ago)
ToolResult VoiceSnooze() {
    const int64_t now = NowUs();
    const bool just_stopped = ring == Ring::kNone && voice_stop_us != 0 && now - voice_stop_us < kVoiceSnoozeUs;
    if (ring != Ring::kRinging && !just_stopped) {
        if (ring == Ring::kSnoozed) {
            return std::string("La alarma ya está pospuesta: vuelve a sonar en unos minutos.");
        }
        return std::unexpected(std::string("No hay ninguna alarma sonando: para cambiar una, usa self.alarm.set."));
    }
    RestoreVolume();
    voice_stop_us = 0;
    ring = Ring::kSnoozed;
    snooze_until_us = now + static_cast<int64_t>(rules::kSnoozeMinutes) * 60 * kUsPerS;
    ESP_LOGI(TAG, "Alarm %s snoozed (voice): again in %d min", habits::TimeText(ring_minute).c_str(),
             rules::kSnoozeMinutes);
    Publish();
    Rearm();
    int day = 0, minute = 0;
    if (!LocalNow(&day, &minute)) {
        return std::string("Vale, cinco minutos más.");
    }
    return "Vale, cinco minutos más: vuelve a sonar a las " + habits::TimeText((minute + rules::kSnoozeMinutes) % 1440) + ".";
}

// Untouched for kRingMinutes: quiet, «sin parar» on screen until a click
void Missed() {
    RestoreVolume();
    ring = Ring::kMissed;
    ESP_LOGI(TAG, "Alarm %s untouched for %d min: stops by itself", habits::TimeText(ring_minute).c_str(),
             rules::kRingMinutes);
    Application::GetInstance().Alert(rules::RingTitle().c_str(), rules::MissedMessage(ring_minute).c_str(), "aviso");
    Publish();
}

void Tick() {
    const int64_t now = NowUs();
    auto& app = Application::GetInstance();
    const bool idle = app.GetDeviceState() == kDeviceStateIdle;
    switch (ring) {
        case Ring::kNone: {
            int day = 0, minute = 0;
            if (!LocalNow(&day, &minute)) {
                break;  // no clock yet
            }
            const int i = rules::Due(alarms, day, minute);
            if (i < 0) {
                break;
            }
            // Also in the travel and the silence modes: an alarm is for waking up
            if (!idle) {
                break;  // talking: as soon as it is over (up to kLateMinutes late)
            }
            alarms[i].rang_day = day;
            ring_minute = alarms[i].minute;
            StartRinging("its time");
            break;
        }
        case Ring::kSnoozed:
            if (now >= snooze_until_us && idle) {
                StartRinging("again after the snooze");
            }
            break;
        case Ring::kRinging:
            if (!idle) {
                Stop("wake word / conversation");  // «Latiddo»: awake (or «cinco minutos más»: VoiceSnooze)
                voice_stop_us = now;
                break;
            }
            if (now - ring_start_us >= static_cast<int64_t>(rules::kRingMinutes) * 60 * kUsPerS) {
                Missed();
                break;
            }
            if (now >= next_beep_us) {
                SetRingVolume(rules::Volume((now - ring_start_us) / 1000));
                app.PlaySound(Lang::Sounds::OGG_LATIDDO_ALARM);  // also in the silence mode: an alarm
                next_beep_us += static_cast<int64_t>(rules::kBeepEverySeconds) * kUsPerS;
                if (next_beep_us <= now) {
                    next_beep_us = now + static_cast<int64_t>(rules::kBeepEverySeconds) * kUsPerS;
                }
                Wake();
            }
            break;
        case Ring::kMissed:
            if (!idle) {
                ring = Ring::kNone;  // a conversation took the screen: «sin parar» is gone
                Publish();
            }
            break;
    }
    Rearm();
}

ToolResult SetAlarm(const std::string& time, const std::string& days) {
    std::vector<rules::Alarm> next = alarms;
    std::string answer;
    if (!rules::Set(&next, time, days, &answer)) {
        return std::unexpected(answer);
    }
    if (rules::Serialize(next) != rules::Serialize(alarms)) {
        if (!Save(next)) {
            return std::unexpected(std::string("No se ha podido guardar la alarma en Latiddo."));
        }
        alarms = next;
        ESP_LOGI(TAG, "Alarms now: %s", rules::Serialize(alarms).c_str());
        Rearm();
    }
    return answer;
}

ToolResult DeleteAlarm(const std::string& time) {
    std::vector<rules::Alarm> next = alarms;
    std::string answer;
    if (!rules::Delete(&next, time, &answer)) {
        return std::unexpected(answer);
    }
    if (!Save(next)) {
        return std::unexpected(std::string("No se ha podido guardar el cambio en Latiddo."));
    }
    alarms = next;
    ESP_LOGI(TAG, "Alarms now: %s", alarms.empty() ? "none" : rules::Serialize(alarms).c_str());
    Rearm();
    return answer;
}

}  // namespace

void Init() {
    if (tick_timer != nullptr) {
        return;
    }
    Load();
    esp_timer_create_args_t args = {};
    // Runs in the esp_timer task: only hand the work over to the application task
    args.callback = [](void*) { Application::GetInstance().Schedule([]() { Tick(); }); };
    args.dispatch_method = ESP_TIMER_TASK;
    args.name = "latiddo_alarms";
    args.skip_unhandled_events = true;
    ESP_ERROR_CHECK(esp_timer_create(&args, &tick_timer));

    auto& mcp = McpServer::GetInstance();
    mcp.AddTool(
        "self.alarm.set",
        "Alarma (despertador que se repite). SIEMPRE este con «alarma» o «despiértame», aunque no diga días: "
        "«pon una alarma a las 7», «despiértame a las 7:30», «alarma todos los días a las 7», «alarma de "
        "lunes a viernes a las 6:30». «Recuérdame» / «recordatorio» (una vez, con texto) es "
        "self.reminder.add. Las alarmas salen en self.timer.list.\n"
        "- time: «HH:MM» en 24 h («7 de la tarde» = 19:00).\n"
        "- days: «todos los días» si no lo dice, «de lunes a viernes», «sábados y domingos» o los días "
        "(«lunes y miércoles»).\n"
        "A la misma hora cambia sus días. Di la frase que devuelve.",
        PropertyList({Property("time", kPropertyTypeString), Property("days", kPropertyTypeString, std::string(""))}),
        [](const PropertyList& properties) -> ToolResult {
            return latiddo_conversation::Closing(
                SetAlarm(properties["time"].value<std::string>(), properties["days"].value<std::string>()));
        });

    mcp.AddTool(
        "self.alarm.delete",
        "Quita una alarma para siempre: «quita la alarma de las 7», «borra todas las alarmas». NUNCA para "
        "parar la que suena («para», «ya estoy despierto»): esa ya se ha parado sola.\n"
        "- time: «HH:MM», o «todas».\n"
        "Di la frase que devuelve.",
        PropertyList({Property("time", kPropertyTypeString)}),
        [](const PropertyList& properties) -> ToolResult {
            return latiddo_conversation::Closing(DeleteAlarm(properties["time"].value<std::string>()));
        });

    mcp.AddTool(
        "self.alarm.snooze",
        "La alarma que estaba sonando, otra vez dentro de 5 minutos: «cinco minutos más», «déjame dormir "
        "un poco más», «pospón la alarma». Di la frase que devuelve.",
        PropertyList(),
        [](const PropertyList& properties) -> ToolResult {
            return latiddo_conversation::Closing(VoiceSnooze(), false);  // back to sleep: no listening after
        });

    Rearm();
}

std::string Summary() {
    return rules::ListText(alarms);
}

void SetWakeHandler(std::function<void()> handler) {
    wake_handler = std::move(handler);
}

bool Ringing() {
    return static_cast<Ring>(ring_flag.load()) == Ring::kRinging;
}

bool HandleClick() {
    const auto r = static_cast<Ring>(ring_flag.load());
    if (r == Ring::kRinging) {
        ring_flag = static_cast<uint8_t>(Ring::kSnoozed);  // a second click is not taken twice
        Application::GetInstance().Schedule([]() { Snooze("click"); });
        return true;
    }
    if (r == Ring::kMissed) {
        ring_flag = static_cast<uint8_t>(Ring::kNone);
        Application::GetInstance().Schedule([]() { Stop("click on «sin parar»"); });
        return true;
    }
    return false;
}

bool HandleSnoozeKey() {
    if (static_cast<Ring>(ring_flag.load()) != Ring::kRinging) {
        return false;
    }
    ring_flag = static_cast<uint8_t>(Ring::kSnoozed);
    Application::GetInstance().Schedule([]() { Snooze("VOL+"); });
    return true;
}

bool HandleStop(const char* how) {
    if (static_cast<Ring>(ring_flag.load()) == Ring::kNone) {
        return false;
    }
    ring_flag = static_cast<uint8_t>(Ring::kNone);
    Application::GetInstance().Schedule([how]() { Stop(how); });
    return true;
}

}  // namespace latiddo_alarms
