#include "latiddo_clock.h"

#include <atomic>
#include <cstdio>
#include <mutex>
#include <cstdlib>
#include <ctime>
#include <utility>
#include <sys/time.h>

#include <esp_log.h>
#include <esp_netif_sntp.h>

#include "application.h"
#include "latiddo_zones.h"
#include "settings.h"

#define TAG "LatiddoClock"

namespace latiddo_clock {

namespace {

std::atomic<bool> sntp_started{false};

constexpr const char* kNvs = "latiddo_clock";
std::mutex zone_mutex;          // the zone below
std::string zone_setting = "auto";
std::string city_zone;          // IANA of the weather city
bool city_has_offset = false;
int city_offset = 0;
std::string applied_rule;       // the TZ rule set now
Zone zone_view;

std::string OffsetLabel(int s) {
    char buf[16];
    const int a = s < 0 ? -s : s;
    snprintf(buf, sizeof(buf), "UTC%c%02d:%02d", s < 0 ? '-' : '+', a / 3600, a % 3600 / 60);
    return buf;
}

// zone_mutex held: works out the rule and sets TZ when it changed
void ApplyLocked(const char* why) {
    Zone z;
    z.setting = zone_setting;
    z.city = city_zone;
    std::string rule;
    const latiddo_zones::Zone* chosen = nullptr;
    if (zone_setting != "auto") {
        chosen = latiddo_zones::Find(zone_setting);
    } else if (!city_zone.empty()) {
        chosen = latiddo_zones::Find(city_zone);
        if (chosen == nullptr && city_has_offset) {
            rule = latiddo_zones::FixedOffset(city_offset);  // not in the list: by its offset
            z.label = OffsetLabel(city_offset) + " (" + city_zone + ")";
        }
    }
    if (rule.empty()) {
        if (chosen == nullptr) {
            chosen = latiddo_zones::Find(latiddo_zones::kDefault);
        }
        rule = chosen->posix;
        z.active = chosen->iana;
        z.label = chosen->label;
    }
    zone_view = z;
    if (rule == applied_rule) {
        return;
    }
    applied_rule = rule;
    setenv("TZ", rule.c_str(), 1);
    tzset();
    ESP_LOGI(TAG, "Time zone %s (%s): %s, TZ %s", z.active.empty() ? city_zone.c_str() : z.active.c_str(),
             zone_setting == "auto" ? "automatic" : "chosen", why, rule.c_str());
}

// lwIP calls this from its own task (small stack): only hand the log over to the main task.
void OnSntpSync(struct timeval* tv) {
    (void)tv;
    Application::GetInstance().Schedule([]() { Log("SNTP"); });
}

}  // namespace

void Init() {
    setenv("TZ", kTimeZone, 1);
    tzset();
    std::lock_guard<std::mutex> lock(zone_mutex);
    Settings s(kNvs, false);
    zone_setting = s.GetString("tz", "auto");
    city_zone = s.GetString("city_tz", "");
    city_offset = s.GetInt("city_off", 0);
    city_has_offset = s.GetInt("city_has", 0) != 0;
    if (zone_setting != "auto" && latiddo_zones::Find(zone_setting) == nullptr) {
        zone_setting = "auto";
    }
    applied_rule = kTimeZone;
    ApplyLocked("start-up");
}

Zone GetZone() {
    std::lock_guard<std::mutex> lock(zone_mutex);
    return zone_view;
}

bool SetZone(const std::string& setting, std::string* error) {
    if (setting != "auto" && latiddo_zones::Find(setting) == nullptr) {
        *error = "Zona horaria desconocida: " + setting;
        return false;
    }
    {
        Settings s(kNvs, true);
        s.SetString("tz", setting);
    }
    // TZ in the application task, the one that reads the clock most (status bar, reminders)
    Application::GetInstance().Schedule([setting]() {
        std::lock_guard<std::mutex> lock(zone_mutex);
        zone_setting = setting;
        ApplyLocked("portal");
    });
    return true;
}

void OnCityZone(const std::string& iana, bool has_offset, int offset_s) {
    {
        std::lock_guard<std::mutex> lock(zone_mutex);
        if (iana == city_zone && has_offset == city_has_offset && offset_s == city_offset) {
            return;
        }
    }
    {
        Settings s(kNvs, true);
        s.SetString("city_tz", iana);
        s.SetInt("city_off", offset_s);
        s.SetInt("city_has", has_offset ? 1 : 0);
    }
    Application::GetInstance().Schedule([iana, has_offset, offset_s]() {
        std::lock_guard<std::mutex> lock(zone_mutex);
        city_zone = iana;
        city_has_offset = has_offset;
        city_offset = offset_s;
        ApplyLocked("the weather city");
    });
}

void StartSntp() {
    if (sntp_started.exchange(true)) {
        return;
    }
    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG(kSntpServer);
    config.sync_cb = OnSntpSync;
    esp_err_t err = esp_netif_sntp_init(&config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SNTP start failed: %s", esp_err_to_name(err));
        sntp_started = false;  // try again on the next connection
        return;
    }
    ESP_LOGI(TAG, "SNTP started (%s, TZ %s)", kSntpServer, kTimeZone);
}

bool IsValid() {
    time_t now = time(nullptr);
    struct tm tm_now;
    localtime_r(&now, &tm_now);
    return tm_now.tm_year >= 2025 - 1900;
}

NetworkEventCallback WithSntp(NetworkEventCallback callback) {
    return [callback = std::move(callback)](NetworkEvent event, const std::string& data) {
        if (event == NetworkEvent::Connected) {
            StartSntp();
        }
        if (callback) {
            callback(event, data);
        }
    };
}

void Log(const char* source) {
    time_t now = time(nullptr);
    struct tm local, utc;
    localtime_r(&now, &local);
    gmtime_r(&now, &utc);
    char local_str[32], utc_str[24];
    strftime(local_str, sizeof(local_str), "%Y-%m-%d %H:%M:%S %Z", &local);
    strftime(utc_str, sizeof(utc_str), "%Y-%m-%d %H:%M:%S", &utc);
    ESP_LOGI(TAG, "%s: local %s, UTC %s", source, local_str, utc_str);
}

}  // namespace latiddo_clock
