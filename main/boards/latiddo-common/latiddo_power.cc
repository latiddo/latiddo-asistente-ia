#include "latiddo_power.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <esp_flash.h>
#include <esp_log.h>
#include <esp_lvgl_port.h>
#include <esp_partition.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <sdkconfig.h>

#include "application.h"
#include "assets/lang_config.h"
#include "board.h"
#include "display.h"
#include "backlight.h"
#include "power_save_timer.h"
#include "settings.h"
#include "latiddo_activity.h"
#include "latiddo_battery_level.h"
#include "latiddo_battery_log.h"
#include "latiddo_face.h"
#include "latiddo_clock.h"
#include "latiddo_flight.h"
#include "latiddo_alarms.h"
#include "latiddo_focus.h"
#include "latiddo_reminders.h"
#include "latiddo_silence.h"
#include "latiddo_trace.h"
#include "latiddo_wifi_rules.h"

#define TAG "LatiddoPower"

namespace latiddo_power {

namespace {

using latiddo_battery_level::LowAlerts;

PowerSaveTimer* timer = nullptr;
std::atomic<bool> on_battery_flag{false};
std::atomic<bool> asleep{false};  // the power save's sleep mode (dimmed screen)

// Setting "Con batería, escuchar «Latido»"
constexpr const char* kNvs = "latiddo_power";
constexpr const char* kListenKey = "listen_batt";
std::atomic<bool> listen_on_battery{false};
bool wake_word_off = false;  // we switched the wake word detection off (application task)

// The still face and stopped LVGL while dimmed (freeze_mutex)
std::mutex freeze_mutex;
std::atomic<bool> face_still{false};
bool lvgl_stopped = false;
int refresh_minute = -1;      // stopped LVGL: the minute last drawn
bool refreshing = false;      // LVGL running for a moment to draw the clock
esp_timer_handle_t still_timer = nullptr;
int still_stage = 0;          // 1: make the face still, 2: stop LVGL

// Battery level (Report)
constexpr int kSettleReports = 15;  // the meter's warm-up: no log entry before
constexpr int64_t kConsoleLogEveryUs = 60 * 1000 * 1000;
std::mutex battery_mutex;
Battery battery;
int reports = 0;
int last_mv = -1;

// The voltage during an answer (SagStart / SagStop)
int (*fast_read)() = nullptr;
esp_timer_handle_t sag_timer = nullptr;
std::atomic<int> sag_min{-1};
std::atomic<bool> sagging{false};
std::atomic<int> rest_min{-1};  // the lowest fast reading at rest since the last answer

// «Escucharte siempre mientras habla» (0.6.13; NVS "talk_batt", off by default since 0.6.10)
constexpr const char* kTalkKey = "talk_batt";
std::atomic<bool> talk_over_battery{false};
bool talk_loaded = false;
LowAlerts alerts;
int64_t last_console_us = 0;

// Battery log (battery_mutex)
constexpr uint32_t kLogOffset = 0x10000;  // the gap between phy_init and ota_0 (partitions_16m.csv)
constexpr uint32_t kLogSize = 0x10000;
constexpr esp_partition_subtype_t kLogSubtype = static_cast<esp_partition_subtype_t>(0x40);
std::unique_ptr<latiddo_battery_log::Log> battery_log;
bool log_tried = false;
int64_t last_entry_us = 0;
bool boot_logged = false;  // the first entry after start-up carries the boot mark

latiddo_battery_log::Boot BootReason() {
    using latiddo_battery_log::Boot;
    switch (esp_reset_reason()) {
        case ESP_RST_POWERON:
        case ESP_RST_EXT:
            return Boot::kPowerOn;
        case ESP_RST_SW:
        case ESP_RST_DEEPSLEEP:
        case ESP_RST_USB:
        case ESP_RST_JTAG:
            return Boot::kRestart;
        case ESP_RST_PANIC:
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT:
        case ESP_RST_CPU_LOCKUP:
            return Boot::kFault;
        case ESP_RST_BROWNOUT:
            return Boot::kBrownout;
        default:
            return Boot::kOther;
    }
}

enum class Notice { kNone, kSource, kLow, kEmpty };

bool NormalScreen(DeviceState state) {
    return state == kDeviceStateIdle || state == kDeviceStateListening || state == kDeviceStateSpeaking;
}

// Main task (Application::Schedule). Cable in / out: the top bar for a moment, only on the
// normal screens (standby or a conversation; not the boot, Wi-Fi setup or activation screens,
// where a notification would show as their progress text).
void ShowSource(bool on_battery, int level) {
    if (!NormalScreen(Application::GetInstance().GetDeviceState())) {
        return;
    }
    const std::string text =
        std::string(on_battery ? "Batería " : "Cargando ") + std::to_string(level) + " %";
    Board::GetInstance().GetDisplay()->ShowNotification(text, kSourceNoticeMs);
}

// Main task. Low battery: wake the screen, the message, and one soft beep in standby, by day,
// outside the silence mode.
void ShowWarning(bool empty, int level) {
    auto& app = Application::GetInstance();
    const DeviceState state = app.GetDeviceState();
    if (!NormalScreen(state)) {
        // Not now (e.g. connecting): it may come again with the next report
        std::lock_guard<std::mutex> lock(battery_mutex);
        alerts.Again(empty ? LowAlerts::Alert::kEmpty : LowAlerts::Alert::kLow);
        return;
    }
    const char* text = empty ? "Conéctame al cargador" : "Batería baja";
    latiddo_activity::Notify("low battery");
    Board::GetInstance().GetDisplay()->ShowNotification(text, kWarningMs);
    // 0.6.2: also at night (every notice sounds, except in silence mode)
    const char* why_not = latiddo_silence::Muted()  ? "silence or flight mode"
                        : state != kDeviceStateIdle ? "in a conversation"
                                                    : nullptr;
    if (why_not != nullptr) {
        ESP_LOGI(TAG, "%s (%d %%), %s: no beep", text, level, why_not);
        return;
    }
    ESP_LOGI(TAG, "%s (%d %%): beep", text, level);
    app.PlaySound(Lang::Sounds::OGG_LOW_BATTERY);
}

// ---------------------------------------------------------------- listening, still face, sleep

// The wake word is wanted unless on battery without the setting
bool WakeWordWanted() {
    if (latiddo_flight::Active()) {
        return false;  // no network in flight mode (latiddo_flight switches it off on cable too)
    }
    return !OnBattery() || listen_on_battery.load();
}

// Application task, about every second: the wake word detection off in standby on battery
// (without the setting), and back on when it is wanted again. Only in standby: the conversation
// states are upstream's business (it switches it on again when it goes back to standby).
void ManageListening() {
    auto& app = Application::GetInstance();
    if (app.GetDeviceState() != kDeviceStateIdle) {
        return;
    }
    auto& audio = app.GetAudioService();
    const bool wanted = WakeWordWanted();
    if (!wanted && audio.IsWakeWordRunning()) {
        audio.EnableWakeWordDetection(false);
        wake_word_off = true;
        latiddo_trace::Note(latiddo_trace::Ev::kListening, 0);
        ESP_LOGI(TAG, "On battery: «Latido» not heard (talk with the button)");
    } else if (wanted && wake_word_off) {
        wake_word_off = false;
        if (!audio.IsWakeWordRunning()) {
            audio.EnableWakeWordDetection(true);
            latiddo_trace::Note(latiddo_trace::Ev::kListening, 1);
            ESP_LOGI(TAG, "«Latido» heard again");
        }
    }
}

// lvgl_port_stop / lvgl_port_resume only switch LVGL's timers and its tick esp_timer off / on:
// no LVGL lock (taking it here, with freeze_mutex held, could wait on the LVGL task while that
// task waits on freeze_mutex through WakeUp)
void StopLvgl() {  // freeze_mutex held
    if (lvgl_stopped && !refreshing) {
        return;
    }
    lvgl_port_stop();
    lvgl_stopped = true;
    refreshing = false;
}

void ResumeLvgl() {  // freeze_mutex held
    if (!lvgl_stopped && !refreshing) {
        return;
    }
    lvgl_port_resume();
    lvgl_stopped = false;
    refreshing = false;
}

// esp_timer task: kStillAfterMs after dimming the face stops; a moment later LVGL stops too.
// No light sleep: on the ESP32-S3, ESP-IDF isolates every GPIO in light sleep
// (ESP_SLEEP_GPIO_RESET_WORKAROUND), which on latiddo-waveshare-154 lets the battery hold pin
// (GPIO2) float, so the board powered itself off, and cut the backlight pin (GPIO46).
void StillTimer(void*) {
    std::lock_guard<std::mutex> lock(freeze_mutex);
    if (!asleep.load()) {
        return;
    }
    if (still_stage == 1) {
        face_still = true;  // LatiddoDisplay pauses the GIF on its next tick (250 ms)
        still_stage = 2;
        esp_timer_start_once(still_timer, 700 * 1000);
        return;
    }
    StopLvgl();
    time_t now = time(nullptr);
    struct tm l = {};
    localtime_r(&now, &l);
    refresh_minute = l.tm_min;
    ESP_LOGI(TAG, "Dimmed: face still, display stopped");
}

void Freeze() {
    std::lock_guard<std::mutex> lock(freeze_mutex);
    still_stage = 1;
    if (still_timer != nullptr) {
        esp_timer_stop(still_timer);
        esp_timer_start_once(still_timer, static_cast<uint64_t>(kStillAfterMs) * 1000);
    }
}

void Thaw() {
    std::lock_guard<std::mutex> lock(freeze_mutex);
    if (still_timer != nullptr) {
        esp_timer_stop(still_timer);
    }
    still_stage = 0;
    ResumeLvgl();
    face_still = false;
}

// Main task, every report: with LVGL stopped, run it for a moment when the minute changes so
// the clock of the top bar is drawn
void RefreshTick() {
    std::lock_guard<std::mutex> lock(freeze_mutex);
    if (!asleep.load() || (!lvgl_stopped && !refreshing)) {
        return;
    }
    if (refreshing) {
        StopLvgl();  // drawn: stopped again
        return;
    }
    time_t now = time(nullptr);
    struct tm l = {};
    localtime_r(&now, &l);
    if (l.tm_min != refresh_minute) {
        refresh_minute = l.tm_min;
        lvgl_port_resume();
        lvgl_stopped = false;
        refreshing = true;
    }
}

// ---------------------------------------------------------------- battery log

const esp_partition_t* LogPartition() {
    const esp_partition_t* p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, kLogSubtype, "batlog");
    if (p != nullptr) {
        return p;
    }
    // A partition table flashed before the battery log (only the app was flashed): the same
    // area, which nothing else uses, registered here
    if (esp_partition_register_external(esp_flash_default_chip, kLogOffset, kLogSize, "batlog",
                                        ESP_PARTITION_TYPE_DATA, kLogSubtype, &p) != ESP_OK) {
        return nullptr;
    }
    ESP_LOGI(TAG, "Battery log: area 0x%lx registered (old partition table)", static_cast<unsigned long>(kLogOffset));
    return p;
}

// battery_mutex held
void OpenLog() {
    if (log_tried) {
        return;
    }
    log_tried = true;
    const esp_partition_t* p = LogPartition();
    if (p == nullptr) {
        ESP_LOGW(TAG, "Battery log: no flash area");
        return;
    }
    latiddo_battery_log::Flash f;
    f.size = p->size / latiddo_battery_log::kSectorSize * latiddo_battery_log::kSectorSize;
    f.read = [p](size_t o, void* d, size_t n) { return esp_partition_read(p, o, d, n) == ESP_OK; };
    f.write = [p](size_t o, const void* d, size_t n) { return esp_partition_write(p, o, d, n) == ESP_OK; };
    f.erase_sector = [p](size_t o) {
        return esp_partition_erase_range(p, o, latiddo_battery_log::kSectorSize) == ESP_OK;
    };
    battery_log = std::make_unique<latiddo_battery_log::Log>(std::move(f));
    const size_t n = battery_log->Load();
    ESP_LOGI(TAG, "Battery log: %u entries in flash", static_cast<unsigned>(n));
}

// battery_mutex held; every report: one entry every kIntervalSeconds once the clock is set
void LogEntry(int level, bool charging, bool on_battery, int mv) {
    if (reports < kSettleReports || !latiddo_clock::IsValid()) {
        return;
    }
    const int64_t now_us = esp_timer_get_time();
    if (last_entry_us != 0 &&
        now_us - last_entry_us < static_cast<int64_t>(latiddo_battery_log::kIntervalSeconds) * 1000000) {
        return;
    }
    OpenLog();
    if (battery_log == nullptr) {
        return;
    }
    last_entry_us = now_us;
    latiddo_battery_log::Entry e;
    e.time = static_cast<uint32_t>(time(nullptr));
    e.pct = static_cast<uint8_t>(level);
    e.mv = static_cast<uint16_t>(mv > 0 ? mv : 0);
    e.flags = (charging ? latiddo_battery_log::kCharging : 0) |
              (Application::GetInstance().GetDeviceState() != kDeviceStateIdle ? latiddo_battery_log::kTalking : 0) |
              (on_battery ? latiddo_battery_log::kOnBattery : 0) |
              (asleep.load() ? latiddo_battery_log::kAsleep : 0);
    if (!boot_logged) {
        const latiddo_battery_log::Boot boot = BootReason();
        e.flags |= latiddo_battery_log::BootFlags(boot);
        ESP_LOGI(TAG, "Battery log: start-up mark (%s, reset reason %d)", latiddo_battery_log::BootName(boot),
                 static_cast<int>(esp_reset_reason()));
    }
    if (!battery_log->Append(e)) {
        ESP_LOGW(TAG, "Battery log: write failed");
        return;
    }
    boot_logged = true;
}

}  // namespace

void Init(bool on_battery) {
    if (timer != nullptr) {
        return;
    }
    {
        Settings settings(kNvs, false);
        // 0.6.6: on unless the user switched it off (it was off by default until 0.6.5b)
        listen_on_battery = settings.GetBool(kListenKey, true);
    }
    esp_timer_create_args_t args = {};
    args.callback = StillTimer;
    args.name = "latiddo_still";
    args.dispatch_method = ESP_TIMER_TASK;
    esp_timer_create(&args, &still_timer);

    // No CPU frequency change (-1), dim after kDimSeconds, never power off (-1); no shutdown
    // callback either
    timer = new PowerSaveTimer(-1, kDimSeconds, -1);
    timer->OnEnterSleepMode([]() {
        // In flight mode the calm face of the flight stays (LatiddoDisplay puts it back for
        // "neutral"), dimmed and still, and its countdown is drawn every minute
        const bool flight = latiddo_flight::Active();
        ESP_LOGI(TAG, "Idle on battery: screen dimmed, %s", flight ? "flight face" : "sleepy face");
        asleep = true;
        auto& board = Board::GetInstance();
        auto display = board.GetDisplay();
        display->SetChatMessage("system", "");
        // «En reposo, mostrar» (0.6.14): anything but the plain face, no "sleepy" (the fixed face or
        // the chosen screen, dimmed, as the flight face)
        display->SetEmotion(flight || latiddo_face::GetRest() != latiddo_face_rules::Rest::kFace ? "neutral"
                                                                                                 : "sleepy");
        auto backlight = board.GetBacklight();
        if (backlight != nullptr) {
            backlight->SetBrightness(kDimBrightness);
        }
        Freeze();
    });
    timer->OnExitSleepMode([]() {
        ESP_LOGI(TAG, "Awake: normal face and brightness");
        asleep = false;
        Thaw();  // display running again first
        auto& board = Board::GetInstance();
        auto display = board.GetDisplay();
        display->SetChatMessage("system", "");
        display->SetEmotion("neutral");
        auto backlight = board.GetBacklight();
        if (backlight != nullptr) {
            backlight->RestoreBrightness();
        }
    });
    // A timer or reminder that ends, and every second of a Focus, count as activity
    latiddo_reminders::SetWakeHandler(WakeUp);
    latiddo_focus::SetWakeHandler(WakeUp);
    latiddo_alarms::SetWakeHandler(WakeUp);  // 0.6.27
    on_battery_flag = on_battery;
    timer->SetEnabled(on_battery);
    ESP_LOGI(TAG, "Battery power save ready, %s; «Latido» on battery: %s",
             on_battery ? "on battery" : "on cable: off", listen_on_battery.load() ? "yes" : "no");
}

std::atomic<int> wifi_asked{-1};

void NoteWifiAsked(int level) {
    wifi_asked.store(level);
}

// The level last asked, set again (the board's SetPowerSaveLevel works out the one to set)
void ReapplyWifi() {
    const int asked = wifi_asked.load();
    if (asked >= 0) {
        Application::GetInstance().Schedule([asked]() {
            Board::GetInstance().SetPowerSaveLevel(static_cast<PowerSaveLevel>(asked));
        });
    }
}

std::mutex portal_mutex;
latiddo_wifi_rules::PortalWindow portal_window;
esp_timer_handle_t portal_timer = nullptr;

void PortalRequest() {
    if (!Present()) {
        return;  // no battery: the Wi-Fi never saves
    }
    const int64_t now = esp_timer_get_time() / 1000;
    bool opened = false;
    {
        std::lock_guard<std::mutex> lock(portal_mutex);
        opened = portal_window.Request(now);
        if (portal_timer == nullptr) {
            const esp_timer_create_args_t args = {
                .callback = [](void*) { ReapplyWifi(); },  // the window closed: LOW_POWER again on battery
                .arg = nullptr,
                .dispatch_method = ESP_TIMER_TASK,
                .name = "portal_wifi",
                .skip_unhandled_events = true,
            };
            esp_timer_create(&args, &portal_timer);
        }
        if (portal_timer != nullptr) {
            esp_timer_stop(portal_timer);
            esp_timer_start_once(portal_timer, latiddo_wifi_rules::PortalWindow::kSeconds * 1000000LL + 500000);
        }
    }
    if (opened && OnBattery()) {
        ESP_LOGI(TAG, "Portal open: Wi-Fi without power save for 2 min");
        ReapplyWifi();
    }
}

bool PortalAwake() {
    std::lock_guard<std::mutex> lock(portal_mutex);
    return portal_window.Awake(esp_timer_get_time() / 1000);
}

void SetOnBattery(bool on_battery) {
    if (timer == nullptr || on_battery_flag.exchange(on_battery) == on_battery) {
        return;
    }
    ESP_LOGI(TAG, "%s", on_battery ? "On battery: power save on" : "On cable: power save off");
    latiddo_trace::Note(latiddo_trace::Ev::kOnBattery, on_battery ? 1 : 0);
    timer->SetEnabled(on_battery);  // off: also back to normal brightness and face
    // The Wi-Fi power save follows the source (0.6.14): the level last asked, set again
    ReapplyWifi();
}

bool Present() {
    return timer != nullptr;
}

bool OnBattery() {
    return timer != nullptr && on_battery_flag.load();
}

bool ListenOnBattery() {
    return listen_on_battery.load();
}

void SetFastMillivolts(int (*read)()) {
    fast_read = read;
}

bool SagStart() {
    if (fast_read == nullptr || !Present()) {
        return false;
    }
    const int rest = rest_min.exchange(-1);
    if (rest > 0) {
        latiddo_trace::Note(latiddo_trace::Ev::kBatteryRestMin, rest);
    }
    sagging = true;
    if (sag_timer == nullptr) {
        esp_timer_create_args_t args = {};
        args.callback = [](void*) {
            const int mv = fast_read();
            if (mv <= 0) {
                return;
            }
            int cur = sag_min.load();
            while ((cur < 0 || mv < cur) && !sag_min.compare_exchange_weak(cur, mv)) {
            }
        };
        args.name = "latiddo_sag";
        if (esp_timer_create(&args, &sag_timer) != ESP_OK) {
            sag_timer = nullptr;
            return false;
        }
    }
    sag_min = -1;
    esp_timer_stop(sag_timer);
    return esp_timer_start_periodic(sag_timer, static_cast<uint64_t>(kSagMs) * 1000) == ESP_OK;
}

int SagStop() {
    if (sag_timer != nullptr) {
        esp_timer_stop(sag_timer);
    }
    sagging = false;
    return sag_min.exchange(-1);
}

bool TalkOver() {
    if (!talk_loaded) {
        Settings settings(kNvs, false);
        talk_over_battery = settings.GetBool(kTalkKey, false);
        talk_loaded = true;
    }
    return talk_over_battery.load();
}

void SetTalkOver(bool on) {
    {
        Settings settings(kNvs, true);
        settings.SetBool(kTalkKey, on);
    }
    talk_over_battery = on;
    talk_loaded = true;
    ESP_LOGI(TAG, "Setting: listening while it talks %s", on ? "always" : "never");
}

void SetListenOnBattery(bool on) {
    {
        Settings settings(kNvs, true);
        settings.SetBool(kListenKey, on);
    }
    listen_on_battery = on;
    ESP_LOGI(TAG, "Setting: «Latido» on battery %s", on ? "on" : "off");
    Application::GetInstance().Schedule([]() { ManageListening(); });
}

bool FaceStill() {
    return face_still.load();
}

bool Dimmed() {
    return asleep.load();
}

void Report(int level, bool charging, bool on_battery, int millivolts, bool full) {
    SetOnBattery(on_battery);
    // the lowest fast reading at rest (0.6.13: noted at the next answer's SagStart)
    if (fast_read != nullptr && timer != nullptr && !sagging.load() &&
        Application::GetInstance().GetDeviceState() == kDeviceStateIdle) {
        const int mv = fast_read();
        int cur = rest_min.load();
        while (mv > 0 && (cur < 0 || mv < cur) && !rest_min.compare_exchange_weak(cur, mv)) {
        }
    }
    Notice notice = Notice::kNone;
    {
        std::lock_guard<std::mutex> lock(battery_mutex);
        const bool source_changed = battery.known && battery.on_battery != on_battery;
        battery.known = true;
        battery.level = level;
        battery.charging = charging;
        battery.on_battery = on_battery;
        battery.full = full && !on_battery && !charging;
        battery.millivolts = millivolts;
        last_mv = millivolts;
        if (reports < kSettleReports) {
            reports++;
        }
        const LowAlerts::Alert alert =
            alerts.Update(level, on_battery, millivolts, esp_timer_get_time() / 1000000);
        if (source_changed) {
            notice = Notice::kSource;
        } else if (alert == LowAlerts::Alert::kLow) {
            notice = Notice::kLow;
        } else if (alert == LowAlerts::Alert::kEmpty) {
            notice = Notice::kEmpty;
        }
        const int64_t now = esp_timer_get_time();
        if (last_console_us == 0 || now - last_console_us >= kConsoleLogEveryUs || source_changed) {
            last_console_us = now;
            ESP_LOGI(TAG, "Battery %d mV -> %d %%, %s%s", millivolts, level,
                     on_battery ? "on battery" : charging ? "charging" : "on cable",
                     alerts.rising() ? " (voltage rising)" : "");
        }
        LogEntry(level, charging, on_battery, millivolts);
    }
    switch (notice) {
        case Notice::kSource:
            Application::GetInstance().Schedule([on_battery, level]() { ShowSource(on_battery, level); });
            break;
        case Notice::kLow:
        case Notice::kEmpty: {
            const bool empty = notice == Notice::kEmpty;
            Application::GetInstance().Schedule([empty, level]() { ShowWarning(empty, level); });
            break;
        }
        case Notice::kNone:
            break;
    }
    if (timer != nullptr) {
        Application::GetInstance().Schedule([]() { ManageListening(); });
        RefreshTick();
    }
}

Battery GetBattery() {
    std::lock_guard<std::mutex> lock(battery_mutex);
    return battery;
}

void InitNoBattery() {
    {
        std::lock_guard<std::mutex> lock(battery_mutex);
        battery = Battery{};
        battery.absent = true;
    }
    ESP_LOGI(TAG, "No battery (setting): USB only, no power save");
}

std::string BatterySentence() {
    const Battery b = GetBattery();
    if (b.absent) {
        return "No tengo batería: funciono por USB.";
    }
    if (!b.known) {
        return "No puedo saber mi batería.";
    }
    const std::string pct = std::to_string(b.level) + " %";
    if (b.charging) {
        return "Estoy cargando, voy por el " + pct + ".";
    }
    if (!b.on_battery) {
        if (b.full) {
            return "Estoy con el cable y la batería está cargada (" + pct + ").";
        }
        return "Estoy con el cable, la batería está al " + pct + ".";
    }
    std::string text = "Me queda un " + pct + ".";
    if (b.level <= kLowLevel) {
        text += " Conéctame al cargador pronto.";
    }
    return text;
}

std::string BatteryLogJson() {
    std::vector<latiddo_battery_log::Entry> entries;
    {
        std::lock_guard<std::mutex> lock(battery_mutex);
        if (battery.known) {
            OpenLog();
        }
        if (battery_log != nullptr) {
            const uint32_t now = static_cast<uint32_t>(time(nullptr));
            entries = battery_log->Since(now > latiddo_battery_log::kDaySeconds ? now - latiddo_battery_log::kDaySeconds : 0);
        }
    }
    const latiddo_battery_log::Summary s = latiddo_battery_log::Analyse(entries, kLowLevel, kEmptyLevel);
    std::string out;
    out.reserve(64 + entries.size() * 28);
    char buf[64];
    snprintf(buf, sizeof(buf), "{\"interval\":%d,\"entries\":[", latiddo_battery_log::kIntervalSeconds);
    out += buf;
    for (size_t i = 0; i < entries.size(); i++) {
        const auto& e = entries[i];
        snprintf(buf, sizeof(buf), "%s[%lu,%u,%u,%u]", i ? "," : "", static_cast<unsigned long>(e.time),
                 static_cast<unsigned>(e.pct), static_cast<unsigned>(e.mv), static_cast<unsigned>(e.flags));
        out += buf;
    }
    auto t = [](uint32_t v) { return v ? std::to_string(v) : std::string("null"); };
    const char* reason = latiddo_battery_log::BootName(s.off_reason);
    out += "],\"crossed_15\":" + t(s.crossed_low) + ",\"crossed_5\":" + t(s.crossed_empty) +
           ",\"last_off\":" + t(s.last_off) + ",\"back_on\":" + t(s.back_on) + ",\"off_reason\":" +
           (reason[0] ? "\"" + std::string(reason) + "\"" : std::string("null")) + "}";
    return out;
}

void WakeUp() {
    if (timer != nullptr) {
        timer->WakeUp();
    }
}

}  // namespace latiddo_power
