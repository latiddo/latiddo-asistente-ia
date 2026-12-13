#include "latiddo_server.h"

#include <atomic>
#include <mutex>

#include <esp_log.h>
#include <esp_timer.h>
#include <nvs.h>
#include <ota_url.h>

#include "board.h"
#include "display.h"
#include "latiddo_activity.h"
#include "latiddo_flight.h"
#include "latiddo_game.h"
#include "latiddo_server_rules.h"
#include "latiddo_tuning.h"
#include "settings.h"

#define TAG "LatiddoServer"

namespace latiddo_server {

namespace rules = latiddo_server_rules;

namespace {

constexpr const char* kNamespace = "wifi";  // Ota::GetCheckVersionUrl and esp-wifi-connect
constexpr const char* kKey = "ota_url";

std::mutex mutex;
bool loaded = false;
std::string url_in_use;  // this start-up's own server ("" xiaozhi.me)
rules::Confirmation confirmation;

// -1 not known yet, 0 failed, 1 fine
std::atomic<int> check_ok{-1};
std::atomic<int> channel_ok{-1};
std::atomic<int> protocol{0};  // 0 not known, 1 MQTT, 2 WebSocket

int64_t NowS() {
    return esp_timer_get_time() / 1000000;
}

void LoadLocked() {
    if (loaded) {
        return;
    }
    loaded = true;
    Settings settings(kNamespace, false);
    const std::string url = settings.GetString(kKey);
    url_in_use = !url.empty() && wifi_config::IsValidOtaUrl(url) ? url : "";
    ESP_LOGI(TAG, "Server: %s%s", rules::HeaderLabel(!url_in_use.empty()),
             url_in_use.empty() ? "" : (" · " + rules::HostPort(url_in_use)).c_str());
}

// wifi.ota_url = url ("" erases it); with its commit (Settings::EraseKey has none)
bool Save(const std::string& url) {
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(kNamespace, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        if (url.empty()) {
            err = nvs_erase_key(nvs, kKey);
            if (err == ESP_ERR_NVS_NOT_FOUND) {
                err = ESP_OK;
            }
        } else {
            err = nvs_set_str(nvs, kKey, url.c_str());
        }
        if (err == ESP_OK) {
            err = nvs_commit(nvs);
        }
        nvs_close(nvs);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Saving the server failed: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

void Notice(const std::string& text) {
    Board::GetInstance().GetDisplay()->ShowNotification(text, 4000);
}

}  // namespace

bool Custom() {
    std::lock_guard<std::mutex> lock(mutex);
    LoadLocked();
    return !url_in_use.empty();
}

const char* ServiceName() {
    return rules::ServiceName(Custom());
}

void NoteCheck(bool ok) {
    check_ok = ok ? 1 : 0;
}

void NoteProtocol(bool mqtt) {
    protocol = mqtt ? 1 : 2;
}

void NoteChannel(bool ok) {
    channel_ok = ok ? 1 : 0;
}

bool Request(const std::string& raw, std::string* message) {
    const std::string url = rules::Trim(raw);
    if (url.empty()) {
        return Reset(message);
    }
    if (const std::string why = rules::Reject(url); !why.empty()) {
        *message = why;
        return false;
    }
    if (!wifi_config::IsValidOtaUrl(url)) {
        *message = "Esa dirección no vale como OTA (tiene que ser http:// o https://, sin espacios ni acentos).";
        return false;
    }
    if (latiddo_game::Active()) {
        *message = "Latiddo está jugando a «Reflejos»: prueba cuando acabe.";
        return false;
    }
    if (latiddo_flight::TakesKeys()) {
        *message = "Latiddo está en modo viaje: prueba cuando salga.";
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(mutex);
        LoadLocked();
        if (url == url_in_use) {
            *message = "Latiddo ya usa ese servidor.";
            return false;
        }
        confirmation.Tick(NowS());
        if (!confirmation.Start(url, NowS())) {
            *message = "Ya hay un cambio esperando en Latiddo.";
            return false;
        }
    }
    ESP_LOGI(TAG, "Change to %s asked from the portal: waiting %d s for the click", rules::HostPort(url).c_str(),
             rules::kConfirmSeconds);
    latiddo_activity::Notify("server change");  // wakes the dimmed screen for the question
    *message = "Confírmalo en Latiddo: un clic en su botón (tienes " + std::to_string(rules::kConfirmSeconds) +
               " s).";
    return true;
}

bool Reset(std::string* message) {
    {
        std::lock_guard<std::mutex> lock(mutex);
        LoadLocked();
        confirmation.Cancel();  // a change waiting on the screen goes too
        if (url_in_use.empty()) {
            // a wifi.ota_url not valid (ignored at start-up) goes too, quietly
            Save("");
            *message = "Latiddo ya usa xiaozhi.me.";
            return true;
        }
    }
    if (!Save("")) {
        *message = "No se ha podido guardar. Prueba otra vez.";
        return false;
    }
    ESP_LOGI(TAG, "Back to xiaozhi.me from the portal: restarting");
    Notice("Vuelvo a xiaozhi.me");
    latiddo_tuning::RestartSoon();
    *message = "Vuelve a xiaozhi.me. Latiddo se reinicia para aplicarlo.";
    return true;
}

bool HandleClick() {
    std::string url;
    {
        std::lock_guard<std::mutex> lock(mutex);
        confirmation.Tick(NowS());
        if (!confirmation.Accept(&url)) {
            return false;
        }
    }
    if (!Save(url)) {
        Notice("No se ha podido guardar");
        return true;
    }
    ESP_LOGI(TAG, "Change to %s confirmed on Latiddo: restarting", rules::HostPort(url).c_str());
    Notice("Servidor cambiado. Me reinicio");
    latiddo_tuning::RestartSoon();
    return true;
}

bool HandleDoubleClick() {
    {
        std::lock_guard<std::mutex> lock(mutex);
        confirmation.Tick(NowS());
        if (!confirmation.Cancel()) {
            return false;
        }
    }
    ESP_LOGI(TAG, "Change cancelled on Latiddo");
    Notice("Servidor sin cambiar");
    return true;
}

bool Pending() {
    std::lock_guard<std::mutex> lock(mutex);
    confirmation.Tick(NowS());
    return confirmation.pending();
}

View GetView() {
    std::lock_guard<std::mutex> lock(mutex);
    const int64_t now = NowS();
    if (confirmation.Tick(now)) {
        ESP_LOGI(TAG, "Change not confirmed in %d s: cancelled", rules::kConfirmSeconds);
    }
    View v;
    v.pending = confirmation.pending();
    if (v.pending) {
        v.host = rules::HostPort(confirmation.url());
        v.local = rules::IsLocalHost(v.host);
        v.left_s = confirmation.SecondsLeft(now);
    }
    return v;
}

void AddStatus(cJSON* root) {
    std::lock_guard<std::mutex> lock(mutex);
    LoadLocked();
    const int64_t now = NowS();
    confirmation.Tick(now);
    const bool custom = !url_in_use.empty();
    cJSON* s = cJSON_AddObjectToObject(root, "server");
    if (s == nullptr) {
        return;
    }
    cJSON_AddBoolToObject(s, "custom", custom);
    cJSON_AddStringToObject(s, "label", rules::HeaderLabel(custom));  // the portal's header
    cJSON_AddStringToObject(s, "service", custom ? "Servidor propio" : "xiaozhi.me");
    if (custom) {
        const std::string host = rules::HostPort(url_in_use);
        // never a "user:password@" in it (the field shows it; the robot keeps it as saved)
        cJSON_AddStringToObject(s, "url", rules::StripUserInfo(url_in_use).c_str());
        cJSON_AddStringToObject(s, "host", host.c_str());
        cJSON_AddBoolToObject(s, "local", rules::IsLocalHost(host));
    }
    const int p = protocol.load();
    cJSON_AddStringToObject(s, "protocol", p == 1 ? "mqtt" : p == 2 ? "websocket" : "");
    // ok: the last OTA check and the last voice channel (a network error after it: false); not
    // there while neither is known yet
    const int check = check_ok.load();
    const int channel = channel_ok.load();
    if (check == 0 || channel == 0) {
        cJSON_AddBoolToObject(s, "ok", false);
    } else if (check == 1) {
        cJSON_AddBoolToObject(s, "ok", true);
    }
    cJSON_AddBoolToObject(s, "pending", confirmation.pending());
    cJSON_AddNumberToObject(s, "left", confirmation.SecondsLeft(now));
    cJSON_AddNumberToObject(s, "request", confirmation.seq());
    cJSON_AddStringToObject(s, "result", rules::ResultName(confirmation.result()));
}

}  // namespace latiddo_server
