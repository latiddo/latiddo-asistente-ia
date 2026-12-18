#include "latiddo_portal.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <variant>

#include <cJSON.h>
#include <esp_app_desc.h>
#include <esp_event.h>
#include <esp_http_server.h>
#include <esp_wifi.h>
#include <esp_log.h>
#include <esp_mac.h>
#include <esp_netif.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <mdns.h>
#include <wifi_manager.h>

#include "application.h"
#include "assets/lang_config.h"
#include "audio_codec.h"
#include "latiddo_activity.h"
#include "latiddo_buttons.h"
#include "latiddo_chat.h"
#include "latiddo_clock.h"
#include "latiddo_face.h"
#include "latiddo_flight.h"
#include "latiddo_focus.h"
#include "latiddo_habits.h"
#include "latiddo_ota.h"
#include "latiddo_wake_rules.h"
#include "latiddo_info_data.h"
#include "latiddo_infos.h"
#include "latiddo_portal_page.h"
#include "latiddo_report.h"
#include "latiddo_claude.h"
#include "latiddo_version.h"
#include "latiddo_power.h"
#include "latiddo_reminders.h"
#include "latiddo_server.h"
#include "latiddo_silence.h"
#include "latiddo_trace.h"
#include "latiddo_tuning.h"
#include "latiddo_zones.h"
#include "latiddo_shopping.h"
#include "latiddo_home.h"
#include "latiddo_telegram.h"
#include "latiddo_textchat.h"
#include "latiddo_textchat_rules.h"
#include "latiddo_websearch.h"
#include "mcp_server.h"

#define TAG "LatiddoPortal"

namespace latiddo_portal {

namespace {

constexpr int kCtrlPort = 32790;          // not the default 32768 of the Wi-Fi setup server
constexpr int kAppWaitMs = 3000;          // work handed to the application task
constexpr size_t kMaxBody = 1024;
constexpr size_t kMaxClaudeStateBody = 2048;  // 0.6.15: the bridge 1.4's snapshot with auto and project (up to 2000 B)
constexpr size_t kMaxReportBody = 6 * 1024;  // «Contar un fallo»: 1000 characters, up to 4 bytes each

std::mutex server_mutex;
httpd_handle_t server = nullptr;
bool mdns_on = false;
std::atomic<bool> alias_on{false};    // we answer to latiddo.local
constexpr uint32_t kAliasQueryMs = 2000;

// ---------------------------------------------------------------- helpers

std::string Ip() {
    return WifiManager::GetInstance().GetIpAddress();
}

// "latiddo-a1b2": the suffix of the Wi-Fi setup network (soft-AP MAC), lower case
std::string OwnName() {
    uint8_t mac[6] = {};
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    char name[24];
    snprintf(name, sizeof(name), "%s-%02x%02x", kAlias, mac[4], mac[5]);
    return name;
}

std::string LocalText(time_t t, const char* format) {
    struct tm tm;
    localtime_r(&t, &tm);
    char buf[32];
    strftime(buf, sizeof(buf), format, &tm);
    return buf;
}

std::string Header(httpd_req_t* req, const char* name) {
    const size_t len = httpd_req_get_hdr_value_len(req, name);
    if (len == 0 || len > 200) {
        return "";
    }
    std::string value(len + 1, '\0');
    if (httpd_req_get_hdr_value_str(req, name, value.data(), value.size()) != ESP_OK) {
        return "";
    }
    value.resize(len);
    return value;
}

// Host header: the robot's IP, latiddo.local or "latiddo" (with or without a port). A missing
// Host (HTTP/1.0) is accepted.
bool HostAllowed(httpd_req_t* req) {
    std::string host = Header(req, "Host");
    if (host.empty()) {
        return true;
    }
    const size_t colon = host.find(':');
    if (colon != std::string::npos) {
        host.resize(colon);
    }
    for (auto& c : host) {
        c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    }
    for (const std::string& name : {std::string(kAlias), OwnName()}) {
        if (host == name || host == name + ".local" || host == name + ".local.") {
            return true;
        }
    }
    return host == Ip();
}

// The DIY (latiddo-proto) or the Waveshare (latiddo-waveshare-154): some settings are one board's
bool IsDiy() {
    return std::strcmp(BOARD_NAME, "latiddo-proto") == 0;
}

esp_err_t SendJson(httpd_req_t* req, const std::string& json, const char* status = "200 OK") {
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, json.c_str(), json.size());
}

std::string Print(cJSON* root) {
    char* text = cJSON_PrintUnformatted(root);
    std::string out = text != nullptr ? text : "{}";
    cJSON_free(text);
    cJSON_Delete(root);
    return out;
}

std::string Result(bool ok, const std::string& text) {
    cJSON* root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", ok);
    cJSON_AddStringToObject(root, ok ? "message" : "error", text.c_str());
    return Print(root);
}

esp_err_t SendError(httpd_req_t* req, const char* status, const std::string& text) {
    return SendJson(req, Result(false, text), status);
}

// The request is for this robot (Host) and, when it changes something, really JSON
bool Check(httpd_req_t* req, bool write) {
    if (!HostAllowed(req)) {
        ESP_LOGW(TAG, "Request refused: Host \"%s\"", Header(req, "Host").c_str());
        SendError(req, "403 Forbidden", "Host no permitido");
        return false;
    }
    if (write && Header(req, "Content-Type").rfind("application/json", 0) != 0) {
        SendError(req, "415 Unsupported Media Type", "Hace falta Content-Type: application/json");
        return false;
    }
    return true;
}

// The request body (false and an answer already sent when it cannot be read)
bool ReadBody(httpd_req_t* req, std::string* body, size_t max = kMaxBody) {
    if (req->content_len == 0 || req->content_len > max) {
        SendError(req, "400 Bad Request", "Cuerpo vacío o demasiado largo");
        return false;
    }
    body->assign(req->content_len, '\0');
    size_t got = 0;
    while (got < body->size()) {
        const int n = httpd_req_recv(req, body->data() + got, body->size() - got);
        if (n == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (n <= 0) {
            SendError(req, "400 Bad Request", "No se pudo leer la petición");
            return false;
        }
        got += static_cast<size_t>(n);
    }
    return true;
}

// The request body as JSON (nullptr and an answer already sent when it is not)
cJSON* ReadJson(httpd_req_t* req, size_t max = kMaxBody) {
    std::string body;
    if (!ReadBody(req, &body, max)) {
        return nullptr;
    }
    cJSON* json = cJSON_Parse(body.c_str());
    if (json == nullptr || !cJSON_IsObject(json)) {
        cJSON_Delete(json);
        SendError(req, "400 Bad Request", "JSON no válido");
        return nullptr;
    }
    return json;
}

std::string String(cJSON* json, const char* name) {
    cJSON* item = cJSON_GetObjectItemCaseSensitive(json, name);
    return cJSON_IsString(item) && item->valuestring != nullptr ? item->valuestring : "";
}

int Int(cJSON* json, const char* name, int fallback) {
    cJSON* item = cJSON_GetObjectItemCaseSensitive(json, name);
    return cJSON_IsNumber(item) ? item->valueint : fallback;
}

// A ToolResult of the voice tools as {"ok":..,"message"/"error":..}
std::string FromTool(const ToolResult& r) {
    if (!r.has_value()) {
        return Result(false, r.error());
    }
    const auto* text = std::get_if<std::string>(&r.value());
    return Result(true, text != nullptr ? *text : "Hecho.");
}

// Work for the application task (reminders, Focus): run there, wait up to kAppWaitMs. The
// result lives in a shared job, so a late run after a timeout writes nowhere dangerous.
struct Job {
    SemaphoreHandle_t done = xSemaphoreCreateBinary();
    std::string out;
    ~Job() { vSemaphoreDelete(done); }
};

bool RunInApp(std::function<std::string()> work, std::string* out) {
    auto job = std::make_shared<Job>();
    Application::GetInstance().Schedule([job, work = std::move(work)]() {
        job->out = work();
        xSemaphoreGive(job->done);
    });
    if (xSemaphoreTake(job->done, pdMS_TO_TICKS(kAppWaitMs)) != pdTRUE) {
        return false;
    }
    *out = job->out;
    return true;
}

esp_err_t SendFromApp(httpd_req_t* req, std::function<std::string()> work) {
    std::string out;
    if (!RunInApp(std::move(work), &out)) {
        return SendError(req, "503 Service Unavailable", "Latiddo está ocupado; prueba otra vez");
    }
    return SendJson(req, out);
}

const char* StateName(DeviceState s) {
    switch (s) {
        case kDeviceStateStarting: return "starting";
        case kDeviceStateWifiConfiguring: return "wifi_setup";
        case kDeviceStateIdle: return "idle";
        case kDeviceStateConnecting: return "connecting";
        case kDeviceStateListening: return "listening";
        case kDeviceStateSpeaking: return "speaking";
        case kDeviceStateNotifying: return "notifying";
        case kDeviceStateUpgrading: return "upgrading";
        case kDeviceStateActivating: return "activating";
        case kDeviceStateAudioTesting: return "audio_test";
        case kDeviceStateFatalError: return "error";
        default: return "unknown";
    }
}

const char* StateText(DeviceState s) {
    switch (s) {
        case kDeviceStateStarting: return "Arrancando";
        case kDeviceStateWifiConfiguring: return "Configurando WiFi";
        case kDeviceStateIdle: return "Reposo";
        case kDeviceStateConnecting: return "Conectando";
        case kDeviceStateListening: return "Escuchando";
        case kDeviceStateSpeaking: return "Hablando";
        case kDeviceStateNotifying: return "Avisando";
        case kDeviceStateUpgrading: return "Actualizando";
        case kDeviceStateActivating: return "Activando";
        case kDeviceStateAudioTesting: return "Prueba de audio";
        case kDeviceStateFatalError: return "Error";
        default: return "—";
    }
}

const char* PhaseName(latiddo_focus::Phase p) {
    switch (p) {
        case latiddo_focus::Phase::kWork: return "work";
        case latiddo_focus::Phase::kWorkDone: return "work_done";
        case latiddo_focus::Phase::kBreak: return "break";
        case latiddo_focus::Phase::kBreakDone: return "break_done";
        default: return "off";
    }
}

void AddFocus(cJSON* parent) {
    const latiddo_focus::View v = latiddo_focus::GetView();
    cJSON* f = cJSON_AddObjectToObject(parent, "focus");
    cJSON_AddBoolToObject(f, "active", v.phase != latiddo_focus::Phase::kOff);
    cJSON_AddStringToObject(f, "phase", PhaseName(v.phase));
    cJSON_AddStringToObject(f, "title", v.title.c_str());
    cJSON_AddStringToObject(f, "prompt", v.prompt.c_str());
    int64_t left = 0;
    if (v.end_us > 0 && v.prompt.empty()) {
        left = (v.end_us - esp_timer_get_time()) / 1000000;
        if (left < 0) {
            left = 0;
        }
    }
    cJSON_AddNumberToObject(f, "left", static_cast<double>(left));
    cJSON_AddNumberToObject(f, "total", static_cast<double>(v.total_us / 1000000));
}

void AddReminder(cJSON* array, const latiddo_reminders::ReminderInfo& r) {
    cJSON* o = cJSON_CreateObject();
    cJSON_AddNumberToObject(o, "id", r.id);
    cJSON_AddNumberToObject(o, "at", static_cast<double>(r.at));
    cJSON_AddStringToObject(o, "date", LocalText(r.at, "%Y-%m-%d").c_str());
    cJSON_AddStringToObject(o, "time", LocalText(r.at, "%H:%M").c_str());
    cJSON_AddStringToObject(o, "text", r.text.c_str());
    cJSON_AddItemToArray(array, o);
}

void AddClock(cJSON* root) {
    const time_t now = time(nullptr);
    const bool valid = latiddo_clock::IsValid();
    cJSON_AddBoolToObject(root, "clock", valid);
    cJSON_AddNumberToObject(root, "now", static_cast<double>(now));
    cJSON_AddStringToObject(root, "date", valid ? LocalText(now, "%Y-%m-%d").c_str() : "");
    cJSON_AddStringToObject(root, "time", valid ? LocalText(now, "%H:%M").c_str() : "");
}

// ---------------------------------------------------------------- handlers

esp_err_t PageHandler(httpd_req_t* req) {
    if (!Check(req, false)) {
        return ESP_OK;
    }
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    return httpd_resp_send(req, reinterpret_cast<const char*>(kLatiddoPortalPage),
                           kLatiddoPortalPageSize);
}

// The portal as an app (0.6.13): its manifest and its icons, for «Añadir a pantalla de inicio» and
// «Crear acceso directo» (the page links them; generated with it by tools/gen_portal.py)
esp_err_t AppFileHandler(httpd_req_t* req) {
    if (!Check(req, false)) {
        return ESP_OK;
    }
    httpd_resp_set_hdr(req, "Cache-Control", "max-age=86400");
    const std::string uri = req->uri;
    if (uri == "/manifest.webmanifest") {
        httpd_resp_set_type(req, "application/manifest+json");
        return httpd_resp_send(req, kLatiddoAppManifest, HTTPD_RESP_USE_STRLEN);
    }
    if (uri == "/icon.svg") {
        httpd_resp_set_type(req, "image/svg+xml");
        return httpd_resp_send(req, kLatiddoAppIconSvg, HTTPD_RESP_USE_STRLEN);
    }
    httpd_resp_set_type(req, "image/png");
    return httpd_resp_send(req, reinterpret_cast<const char*>(kLatiddoAppIconPng), kLatiddoAppIconPngSize);
}

// «Contar un fallo» (0.6.13): POST {"text", "tech"} hands it to Latiddo, which sends it to
// latiddo.com (latiddo_report); GET: how it went, the day's count and what goes (without the text)
esp_err_t ReportPostHandler(httpd_req_t* req) {
    if (!Check(req, true)) {
        return ESP_OK;
    }
    cJSON* json = ReadJson(req, kMaxReportBody);
    if (json == nullptr) {
        return ESP_OK;
    }
    const std::string text = String(json, "text");
    const bool tech = !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(json, "tech"));
    cJSON_Delete(json);
    const std::string why = latiddo_report::Start(text, tech);
    if (!why.empty()) {
        return SendError(req, "409 Conflict", why);
    }
    return SendJson(req, Result(true, "Enviando…"));
}

esp_err_t ReportGetHandler(httpd_req_t* req) {
    if (!Check(req, false)) {
        return ESP_OK;
    }
    return SendJson(req, latiddo_report::StatusJson());
}

void AddClaude(cJSON* root);

// 0.6.32: «Latido» or «Hey Gigi», as the detector names it; «Latido» before the audio starts
std::string WakeWordName() {
    const std::string w = latiddo_wake::PortalName(Application::GetInstance().GetAudioService().GetWakeWords());
    return w.empty() ? std::string("Latido") : w;
}

esp_err_t StatusHandler(httpd_req_t* req) {
    if (!Check(req, false)) {
        return ESP_OK;
    }
    auto& app = Application::GetInstance();
    auto& wifi = WifiManager::GetInstance();
    const DeviceState state = app.GetDeviceState();
    cJSON* root = cJSON_CreateObject();
    // "latiddo-robot": how the Pulse bridge (claude-bridge) tells the robot from a Pulse ("latiddo")
    cJSON_AddStringToObject(root, "device", "latiddo-robot");
    cJSON_AddStringToObject(root, "state", StateName(state));
    cJSON_AddStringToObject(root, "state_text",
                            state == kDeviceStateIdle && latiddo_focus::Active() ? "Focus"
                                                                               : StateText(state));
    cJSON_AddBoolToObject(root, "focus", latiddo_focus::Active());
    cJSON_AddBoolToObject(root, "silence", latiddo_silence::Active());
    cJSON_AddNumberToObject(root, "silence_min", latiddo_silence::MinutesLeft());
    AddClock(root);
    cJSON* w = cJSON_AddObjectToObject(root, "wifi");
    cJSON_AddStringToObject(w, "ssid", wifi.GetSsid().c_str());
    cJSON_AddNumberToObject(w, "rssi", wifi.GetRssi());
    cJSON_AddStringToObject(w, "ip", Ip().c_str());
    {
        // Which access point (0.6.8): with a repeater next to the robot the signal reads «−9 dBm»,
        // that one and not the router; the BSSID and the channel tell them apart
        wifi_ap_record_t ap = {};
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
            char bssid[18];
            snprintf(bssid, sizeof(bssid), "%02x:%02x:%02x:%02x:%02x:%02x", ap.bssid[0], ap.bssid[1], ap.bssid[2],
                     ap.bssid[3], ap.bssid[4], ap.bssid[5]);
            cJSON_AddStringToObject(w, "bssid", bssid);
            cJSON_AddNumberToObject(w, "channel", ap.primary);
        }
    }
    cJSON_AddStringToObject(root, "host", (OwnName() + ".local").c_str());
    cJSON_AddStringToObject(root, "alias", alias_on ? (std::string(kAlias) + ".local").c_str() : "");
    cJSON_AddStringToObject(root, "version", esp_app_get_description()->version);  // Xiaozhi base
    cJSON_AddStringToObject(root, "latiddo_version", LATIDDO_VERSION);
    cJSON* settings = cJSON_AddObjectToObject(root, "settings");
    cJSON_AddBoolToObject(settings, "listen_on_battery", latiddo_power::ListenOnBattery());
#if CONFIG_USE_DEVICE_AEC
    // Ajustes → Batería (0.6.9): only boards that listen while they talk (their echo canceller)
    cJSON_AddBoolToObject(settings, "talk_over_battery", latiddo_power::TalkOver());
#endif
    cJSON_AddStringToObject(settings, "eye_color", latiddo_face::Eyes().id);  // Hoy (0.6.6)
    cJSON_AddStringToObject(settings, "rest", latiddo_face_rules::RestId(latiddo_face::GetRest()));  // 0.6.14
    cJSON_AddStringToObject(settings, "face", latiddo_face::Chosen().c_str());
    // Ajustes → Pantalla y voz: «Latido» sensitivity (1 Baja .. steps Alta) and brightness
    // 0.6.32: the word the assets carry («Latido» or «Hey Gigi»), for every text that names it
    cJSON_AddStringToObject(settings, "wake_word", WakeWordName().c_str());
    cJSON_AddNumberToObject(settings, "wake_sensitivity", latiddo_tuning::Sensitivity());
    cJSON_AddNumberToObject(settings, "wake_steps", latiddo_tuning::kSteps);
    cJSON_AddNumberToObject(settings, "wake_factory", latiddo_tuning::kFactory);
    cJSON_AddNumberToObject(settings, "brightness", latiddo_tuning::Brightness());
    if (IsDiy()) {
        // 0.6.11: the DIY's brightness in three levels, by software; and its buttons, 1 or 3 (the
        // one in use and the one saved, which applies at the next start-up)
        cJSON_AddBoolToObject(settings, "brightness_levels", true);
        cJSON_AddNumberToObject(settings, "buttons", latiddo_tuning::Buttons());
        cJSON_AddNumberToObject(settings, "buttons_saved", latiddo_tuning::SavedButtons());
    } else {
        // 0.6.11: the Waveshare's battery, fitted or not (USB only)
        cJSON_AddBoolToObject(settings, "battery_fitted", latiddo_tuning::HasBattery());
    }
    {
        // Ajustes → General: the time zone ("auto" or an IANA name), the one in use, the city's
        const latiddo_clock::Zone z = latiddo_clock::GetZone();
        cJSON* tz = cJSON_AddObjectToObject(settings, "zone");
        cJSON_AddStringToObject(tz, "setting", z.setting.c_str());
        cJSON_AddStringToObject(tz, "active", z.active.c_str());
        cJSON_AddStringToObject(tz, "label", z.label.c_str());
        cJSON_AddStringToObject(tz, "city", z.city.c_str());
    }
    {
        // Ajustes → Claude: the notices, and Claude Code's state now ("Ahora")
        const latiddo_claude::Settings cs = latiddo_claude::GetSettings();
        cJSON* c = cJSON_AddObjectToObject(settings, "claude");
        cJSON_AddBoolToObject(c, "needs", cs.needs);
        cJSON_AddBoolToObject(c, "sound", cs.sound);
        cJSON_AddBoolToObject(c, "wink", cs.wink);
        cJSON_AddBoolToObject(c, "working", cs.working);
        cJSON_AddBoolToObject(c, "usage", cs.usage);
        cJSON_AddBoolToObject(c, "back", cs.back);
        cJSON_AddBoolToObject(c, "jump", cs.jump);
        cJSON_AddBoolToObject(c, "jump_sound", cs.jump_sound);
        cJSON_AddNumberToObject(c, "night_start", cs.night_start);
        cJSON_AddNumberToObject(c, "night_end", cs.night_end);
        const latiddo_claude::Status ccs = latiddo_claude::GetStatus();
        cJSON* cc = cJSON_AddObjectToObject(root, "cc");
        cJSON_AddStringToObject(cc, "state", ccs.state);
        cJSON_AddNumberToObject(cc, "sessions", ccs.sessions);
        cJSON_AddNumberToObject(cc, "last_event_s", static_cast<double>(ccs.last_event_s));
    }
    cJSON_AddStringToObject(root, "board", BOARD_NAME);
    auto codec = Board::GetInstance().GetAudioCodec();
    cJSON_AddNumberToObject(root, "volume", codec != nullptr ? codec->output_volume() : 0);
    // City and weather of the info screens (latiddo_infos)
    latiddo_infos::City city;
    if (latiddo_infos::GetCity(&city)) {
        cJSON* c = cJSON_AddObjectToObject(root, "city");
        cJSON_AddStringToObject(c, "name", city.name.c_str());
        cJSON_AddNumberToObject(c, "lat", city.lat);
        cJSON_AddNumberToObject(c, "lon", city.lon);
    } else {
        cJSON_AddNullToObject(root, "city");
    }
    latiddo_info_data::Weather wx;
    int64_t age = 0;
    if (latiddo_infos::GetWeather(&wx, &age)) {
        cJSON* o = cJSON_AddObjectToObject(root, "weather");
        cJSON_AddStringToObject(o, "temp", latiddo_info_data::Degrees(wx.temp).c_str());
        cJSON_AddStringToObject(o, "detail", latiddo_info_data::Detail(wx).c_str());
        cJSON_AddNumberToObject(o, "age_s", static_cast<double>(age));
    } else {
        cJSON_AddNullToObject(root, "weather");
    }
    // The battery as latiddo_power keeps it; null when the board does not measure one
    const latiddo_power::Battery battery = latiddo_power::GetBattery();
    if (battery.absent) {
        cJSON* bat = cJSON_AddObjectToObject(root, "battery");  // 0.6.11: «Sin batería · por USB»
        cJSON_AddBoolToObject(bat, "absent", true);
    } else if (battery.known) {
        cJSON* bat = cJSON_AddObjectToObject(root, "battery");
        cJSON_AddNumberToObject(bat, "level", battery.level);
        cJSON_AddBoolToObject(bat, "charging", battery.charging);
        cJSON_AddBoolToObject(bat, "on_battery", battery.on_battery);
        cJSON_AddBoolToObject(bat, "full", battery.full);  // on cable, charged
    } else {
        cJSON_AddNullToObject(root, "battery");
    }
    // Ajustes → Claude: the last data of the bridge and the bridge version published
    AddClaude(root);
    cJSON_AddStringToObject(root, "bridge_latest", latiddo_infos::BridgeLatest().c_str());
    // The AI's server (0.6.20): «Nube» / «Servidor propio» in the header, the details in Avanzado
    latiddo_server::AddStatus(root);
    // Flight mode: the portal only prepares it (in flight mode the Wi-Fi is off)
    cJSON* fl = cJSON_AddObjectToObject(root, "flight");
    cJSON_AddBoolToObject(fl, "active", latiddo_flight::Active());
    cJSON_AddStringToObject(fl, "rhythm", latiddo_flight_rules::RhythmKey(latiddo_flight::GetRhythm()));
    return SendJson(req, Print(root));
}

// "claude": the last data of the Pulse bridge with the texts of the robot's Claude screen, or null
void AddClaude(cJSON* root) {
    latiddo_info_data::Claude c;
    if (!latiddo_infos::GetClaude(&c)) {
        cJSON_AddNullToObject(root, "claude");
        return;
    }
    const int64_t mono = latiddo_infos::MonoSeconds();
    cJSON* o = cJSON_AddObjectToObject(root, "claude");
    cJSON_AddNumberToObject(o, "session", c.session);
    cJSON_AddNumberToObject(o, "week", c.week);
    if (c.fable >= 0) {
        cJSON_AddNumberToObject(o, "fable", c.fable);
    } else {
        cJSON_AddNullToObject(o, "fable");
    }
    cJSON_AddStringToObject(o, "session_reset", latiddo_info_data::SessionReset(c, mono).c_str());
    cJSON_AddStringToObject(o, "week_reset", c.week_reset.c_str());
    const bool live = latiddo_info_data::Live(c, mono);
    cJSON_AddBoolToObject(o, "live", live);
    cJSON_AddStringToObject(o, "age", live ? "" : latiddo_info_data::Ago(c, mono).c_str());
    cJSON_AddNumberToObject(o, "age_s", static_cast<double>(mono - c.received));
    cJSON_AddNumberToObject(o, "session_left_s", static_cast<double>(latiddo_info_data::SessionLeft(c, mono)));
    cJSON_AddNumberToObject(o, "week_left_s", static_cast<double>(latiddo_info_data::WeekLeft(c, mono)));
    cJSON_AddStringToObject(o, "bridge_version", c.bridge_version.c_str());  // "" not sent
}

esp_err_t TodayHandler(httpd_req_t* req) {
    if (!Check(req, false)) {
        return ESP_OK;
    }
    return SendFromApp(req, []() {
        cJSON* root = cJSON_CreateObject();
        AddClock(root);
        AddClaude(root);
        cJSON* timers = cJSON_AddArrayToObject(root, "timers");
        for (const auto& t : latiddo_reminders::Timers()) {
            cJSON* o = cJSON_CreateObject();
            cJSON_AddNumberToObject(o, "id", t.id);
            cJSON_AddStringToObject(o, "label", t.label.c_str());
            cJSON_AddNumberToObject(o, "seconds", t.seconds);
            cJSON_AddNumberToObject(o, "left", t.left);
            cJSON_AddBoolToObject(o, "due", t.due);
            cJSON_AddItemToArray(timers, o);
        }
        cJSON* ringing = cJSON_AddArrayToObject(root, "ringing");
        for (const auto& r : latiddo_reminders::Ringing()) {
            AddReminder(ringing, r);
        }
        cJSON* reminders = cJSON_AddArrayToObject(root, "reminders");
        for (const auto& r : latiddo_reminders::Reminders()) {
            AddReminder(reminders, r);
        }
        AddFocus(root);
        return Print(root);
    });
}

esp_err_t RemindersGetHandler(httpd_req_t* req) {
    if (!Check(req, false)) {
        return ESP_OK;
    }
    return SendFromApp(req, []() {
        cJSON* root = cJSON_CreateObject();
        AddClock(root);
        cJSON* reminders = cJSON_AddArrayToObject(root, "reminders");
        for (const auto& r : latiddo_reminders::Reminders()) {
            AddReminder(reminders, r);
        }
        cJSON_AddNumberToObject(root, "max", latiddo_reminders::kMaxReminders);
        return Print(root);
    });
}

esp_err_t RemindersPostHandler(httpd_req_t* req) {
    if (!Check(req, true)) {
        return ESP_OK;
    }
    cJSON* json = ReadJson(req);
    if (json == nullptr) {
        return ESP_OK;
    }
    const std::string at = String(json, "date") + " " + String(json, "time");
    const std::string text = String(json, "text");
    cJSON_Delete(json);
    latiddo_activity::Notify("portal: reminder");
    return SendFromApp(req, [at, text]() { return FromTool(latiddo_reminders::Add(text, at)); });
}

esp_err_t RemindersDeleteHandler(httpd_req_t* req) {
    // No Content-Type check: a DELETE from another site always needs a CORS preflight, never
    // allowed here
    if (!Check(req, false)) {
        return ESP_OK;
    }
    const char* slash = strrchr(req->uri, '/');
    const int id = slash != nullptr ? atoi(slash + 1) : 0;
    if (id <= 0) {
        return SendError(req, "400 Bad Request", "Falta el número del recordatorio");
    }
    latiddo_activity::Notify("portal: reminder");
    return SendFromApp(req, [id]() { return FromTool(latiddo_reminders::Delete(id)); });
}

// {"action": dismiss | talk | vol_up | vol_down | volume ("value" 0-100, "beep") | silence_on |
//  silence_off | focus_start ("minutes", "break_minutes") | focus_stop | face ("face": one of
//  latiddo_face_rules::kFaces, for latiddo_face::kShowMs; 0.6.6)}
esp_err_t ActionHandler(httpd_req_t* req) {
    if (!Check(req, true)) {
        return ESP_OK;
    }
    cJSON* json = ReadJson(req);
    if (json == nullptr) {
        return ESP_OK;
    }
    const std::string action = String(json, "action");
    int work = Int(json, "minutes", latiddo_focus::kDefaultWorkMinutes);
    int pause = Int(json, "break_minutes", 0);  // 0: a fifth of the block (latiddo_focus)
    const int value = Int(json, "value", -1);    // "volume": 0-100
    const bool beep = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json, "beep"));
    const std::string face = String(json, "face");
    cJSON_Delete(json);
    ESP_LOGI(TAG, "Action: %s", action.c_str());
    latiddo_activity::Notify("portal: action");

    if (action == "dismiss") {
        const bool done = latiddo_buttons::Quiet();
        return SendJson(req, Result(true, done ? "Hecho." : "No había nada que callar."));
    }
    if (action == "talk") {
        latiddo_infos::Close();  // an info screen would take the click as "next"
        latiddo_buttons::MainClick();
        return SendJson(req, Result(true, "Hecho."));
    }
    if (action == "vol_up" || action == "vol_down") {
        const int v = latiddo_buttons::Volume(action == "vol_up" ? latiddo_buttons::kVolumeStep
                                                                 : -latiddo_buttons::kVolumeStep);
        return SendJson(req, Result(true, "Volumen " + std::to_string(v) + " %"));
    }
    if (action == "volume") {
        // Ajustes → Pantalla y voz: the slider, at once while it moves; a short beep when let go (a
        // test the user asked for: also in silence mode)
        if (value < 0 || value > 100) {
            return SendError(req, "400 Bad Request", "Volumen fuera de rango (0-100)");
        }
        const int v = latiddo_buttons::SetVolume(value);
        if (beep) {
            Application::GetInstance().Schedule([]() {
                if (Application::GetInstance().GetDeviceState() == kDeviceStateIdle) {
                    Application::GetInstance().PlaySound(Lang::Sounds::OGG_POPUP);
                }
            });
        }
        return SendJson(req, Result(true, "Volumen " + std::to_string(v) + " %"));
    }
    if (action == "silence_on" || action == "silence_off") {
        latiddo_buttons::Silence(action == "silence_on");
        return SendJson(req, Result(true, action == "silence_on"
                                              ? "Silencio durante " +
                                                    std::to_string(latiddo_silence::kDefaultMinutes) +
                                                    " min."
                                              : std::string("Silencio quitado.")));
    }
    if (action == "focus_start") {
        // The same limits as self.focus.start
        if (work < 1 || work > latiddo_focus::kMaxWorkMinutes || pause < 0 ||
            pause > latiddo_focus::kMaxBreakMinutes) {
            return SendError(req, "400 Bad Request", "Duración del Focus fuera de rango");
        }
        return SendFromApp(req, [work, pause]() {
            return FromTool(latiddo_focus::Start(work, pause));
        });
    }
    if (action == "focus_stop") {
        return SendFromApp(req, []() { return FromTool(latiddo_focus::Off()); });
    }
    if (action == "face") {
        // «Cara: …» of Hoy (0.6.6): only when the robot's face is free for it
        if (!latiddo_face::IsFace(face)) {
            return SendError(req, "400 Bad Request", "Cara desconocida: " + face);
        }
        if (latiddo_face::Fixed()) {
            // «Cara fija» (0.6.14): the new fixed face, even when busy (it comes back to it in
            // standby)
            latiddo_face::SetRest(latiddo_face_rules::Rest::kFixed, face);
            const bool now = !latiddo_flight::Active() && !latiddo_focus::Active() &&
                             Application::GetInstance().GetDeviceState() == kDeviceStateIdle;
            if (now) {
                latiddo_power::WakeUp();
                latiddo_face::Request(face);
            }
            return SendJson(req, Result(true, now ? "Esta cara se queda fija."
                                                  : "Guardada: la pondrá al quedar en reposo."));
        }
        if (latiddo_flight::Active()) {
            return SendJson(req, Result(false, "Ahora no: está en modo viaje."));
        }
        if (latiddo_focus::Active()) {
            return SendJson(req, Result(false, "Ahora no: está en un Focus."));
        }
        if (Application::GetInstance().GetDeviceState() != kDeviceStateIdle) {
            return SendJson(req, Result(false, "Ahora no: está ocupado. Prueba en un momento."));
        }
        latiddo_power::WakeUp();  // the dimmed screen first
        latiddo_face::Request(face);
        return SendJson(req, Result(true, "Latiddo pone esa cara unos segundos."));
    }
    return SendError(req, "400 Bad Request", "Acción desconocida: " + action);
}

// The Pulse bridge's JSON (latiddo_info_data::ParseClaude); not activity (it comes every few
// minutes by itself)
// Claude Code's hooks through the bridge: {"event", "state", "sid", "ts", "bridge_version"},
// the same JSON as the Pulse's /claude-state (latiddo_claude::ApplyState); from the bridge 1.4 also
// "auto" and "project", and its snapshot up to 2 KB
esp_err_t ClaudeStatePostHandler(httpd_req_t* req) {
    if (!Check(req, true)) {
        return ESP_OK;
    }
    std::string body;
    if (!ReadBody(req, &body, kMaxClaudeStateBody)) {
        return ESP_OK;
    }
    std::string error;
    if (!latiddo_claude::ApplyState(body, &error)) {
        return SendError(req, "400 Bad Request", error);
    }
    return SendJson(req, Result(true, "Estado de Claude Code recibido"));
}

esp_err_t ClaudePostHandler(httpd_req_t* req) {
    if (!Check(req, true)) {
        return ESP_OK;
    }
    std::string body;
    if (!ReadBody(req, &body)) {
        return ESP_OK;
    }
    std::string error;
    if (!latiddo_infos::SetClaude(body, &error)) {
        return SendError(req, "400 Bad Request", error);
    }
    return SendJson(req, Result(true, "Datos de Claude recibidos"));
}

esp_err_t ClaudeGetHandler(httpd_req_t* req) {
    if (!Check(req, false)) {
        return ESP_OK;
    }
    cJSON* root = cJSON_CreateObject();
    AddClaude(root);
    cJSON* data = cJSON_DetachItemFromObject(root, "claude");
    cJSON_AddItemToObject(root, "data", data);
    return SendJson(req, Print(root));
}

// {"name":"Madrid","lat":40.4168,"lon":-3.7038}; {"name":""}: no city
esp_err_t CityPostHandler(httpd_req_t* req) {
    if (!Check(req, true)) {
        return ESP_OK;
    }
    cJSON* json = ReadJson(req);
    if (json == nullptr) {
        return ESP_OK;
    }
    latiddo_infos::City city;
    city.name = String(json, "name");
    cJSON* lat = cJSON_GetObjectItemCaseSensitive(json, "lat");
    cJSON* lon = cJSON_GetObjectItemCaseSensitive(json, "lon");
    const bool numbers = cJSON_IsNumber(lat) && cJSON_IsNumber(lon);
    if (numbers) {
        city.lat = lat->valuedouble;
        city.lon = lon->valuedouble;
    }
    cJSON_Delete(json);
    if (city.name.empty()) {
        latiddo_infos::ClearCity();
        return SendJson(req, Result(true, "Ciudad quitada"));
    }
    std::string error;
    if (!numbers || !latiddo_infos::SetCity(city, &error)) {
        return SendError(req, "400 Bad Request", numbers ? error : "Faltan «lat» y «lon»");
    }
    return SendJson(req, Result(true, "Ciudad guardada: " + city.name));
}

// The battery log of the last 24 h; {"entries":[]} on boards that do not measure a battery
esp_err_t BatteryLogHandler(httpd_req_t* req) {
    if (!Check(req, false)) {
        return ESP_OK;
    }
    return SendJson(req, latiddo_power::BatteryLogJson());
}

// {"listen_on_battery": true|false} | {"claude": {...}} | {"wake_sensitivity": 1-9} |
// {"brightness": 10-100} | {"tz": "auto" | IANA name} | {"eye_color": cyan|amber|green|pink|white} |
// {"talk_over_battery": true|false} (0.6.9) | {"buttons": 1|3} (DIY, 0.6.11) |
// {"battery_fitted": true|false} (Waveshare, 0.6.11). The last two restart the robot.
esp_err_t SettingsPostHandler(httpd_req_t* req) {
    if (!Check(req, true)) {
        return ESP_OK;
    }
    cJSON* json = ReadJson(req);
    if (json == nullptr) {
        return ESP_OK;
    }
    // Ajustes → Avanzado (0.6.20): the AI's server, by the address of its OTA. "" back to
    // xiaozhi.me (restarts); another one waits for a click on Latiddo (latiddo_server). The
    // answer carries "server" as /api/status, with the number of this request.
    const cJSON* server = cJSON_GetObjectItemCaseSensitive(json, "server");
    if (cJSON_IsString(server)) {
        const std::string url = server->valuestring;
        cJSON_Delete(json);
        std::string message;
        if (!latiddo_server::Request(url, &message)) {
            return SendError(req, "400 Bad Request", message);
        }
        cJSON* root = cJSON_CreateObject();
        cJSON_AddBoolToObject(root, "ok", true);
        cJSON_AddStringToObject(root, "message", message.c_str());
        latiddo_server::AddStatus(root);
        return SendJson(req, Print(root));
    }
    // «Reintentar ahora» (0.6.30): the check at start-up that fails, at once (at most one every 10 s)
    if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json, "server_retry"))) {
        cJSON_Delete(json);
        std::string message;
        if (!latiddo_server::RequestRetry(&message)) {
            return SendError(req, "400 Bad Request", message);
        }
        cJSON* root = cJSON_CreateObject();
        cJSON_AddBoolToObject(root, "ok", true);
        cJSON_AddStringToObject(root, "message", message.c_str());
        latiddo_server::AddStatus(root);
        return SendJson(req, Print(root));
    }
    const cJSON* keys = cJSON_GetObjectItemCaseSensitive(json, "buttons");
    if (cJSON_IsNumber(keys)) {
        const int n = keys->valueint;
        cJSON_Delete(json);
        if (!IsDiy()) {
            return SendError(req, "400 Bad Request", "Esta placa tiene sus botones fijos");
        }
        if (n != 1 && n != 3) {
            return SendError(req, "400 Bad Request", "Botones: 1 o 3");
        }
        latiddo_tuning::SaveButtons(n);
        if (n == latiddo_tuning::Buttons()) {
            return SendJson(req, Result(true, n == 3 ? "Botones: 3." : "Botones: 1."));
        }
        latiddo_tuning::RestartSoon();
        return SendJson(req, Result(true, std::string(n == 3 ? "Botones: 3." : "Botones: 1.") +
                                              " Latiddo se reinicia para aplicarlo."));
    }
    const cJSON* fitted = cJSON_GetObjectItemCaseSensitive(json, "battery_fitted");
    if (cJSON_IsBool(fitted)) {
        const bool on = cJSON_IsTrue(fitted);
        cJSON_Delete(json);
        if (IsDiy()) {
            return SendError(req, "400 Bad Request", "Este ajuste es de la Waveshare");
        }
        latiddo_tuning::SaveHasBattery(on);
        if (on == latiddo_tuning::HasBattery()) {
            return SendJson(req, Result(true, on ? "Batería: sí." : "Sin batería · por USB."));
        }
        latiddo_tuning::RestartSoon();
        return SendJson(req, Result(true, std::string(on ? "Batería: sí." : "Sin batería · por USB.") +
                                              " Latiddo se reinicia para aplicarlo."));
    }
    const cJSON* wake = cJSON_GetObjectItemCaseSensitive(json, "wake_sensitivity");
    if (cJSON_IsNumber(wake)) {
        const int step = wake->valueint;
        cJSON_Delete(json);
        if (step < 1 || step > latiddo_tuning::kSteps) {
            return SendError(req, "400 Bad Request", "La sensibilidad va de 1 a 9");
        }
        latiddo_tuning::SetSensitivity(step);
        return SendJson(req, Result(true, step == latiddo_tuning::kFactory ? "Sensibilidad de fábrica."
                                                                           : "Sensibilidad guardada."));
    }
    const cJSON* bright = cJSON_GetObjectItemCaseSensitive(json, "brightness");
    if (cJSON_IsNumber(bright)) {
        const int value = bright->valueint;
        cJSON_Delete(json);
        if (value < latiddo_tuning::kMinBrightness || value > 100) {
            return SendError(req, "400 Bad Request", "El brillo va de 10 a 100");
        }
        Application::GetInstance().Schedule([value]() { latiddo_tuning::SetBrightness(value); });
        return SendJson(req, Result(true, "Brillo guardado."));
    }
    // {"rest": "claude"} or {"rest": "fixed", "face": "happy"}: «En reposo, mostrar» (0.6.14)
    const cJSON* rest = cJSON_GetObjectItemCaseSensitive(json, "rest");
    if (cJSON_IsString(rest)) {
        const int i = latiddo_face_rules::RestIndex(rest->valuestring);
        const std::string face = String(json, "face");
        cJSON_Delete(json);
        if (i < 0) {
            return SendError(req, "400 Bad Request", "Opción desconocida");
        }
        const latiddo_face_rules::RestOption& o = latiddo_face_rules::kRests[i];
        if (!latiddo_face::SetRest(o.rest, face)) {
            return SendError(req, "400 Bad Request", "Cara desconocida: " + face);
        }
        latiddo_power::WakeUp();  // to see it
        return SendJson(req, Result(true, std::string("En reposo: ") + o.name + "."));
    }
    const cJSON* eye = cJSON_GetObjectItemCaseSensitive(json, "eye_color");
    if (cJSON_IsString(eye)) {
        const std::string id = eye->valuestring;
        cJSON_Delete(json);
        if (!latiddo_face::SetEyes(id)) {
            return SendError(req, "400 Bad Request", "Color de ojos desconocido");
        }
        latiddo_power::WakeUp();  // to see them
        return SendJson(req, Result(true, std::string("Ojos: ") + latiddo_face::Eyes().name + ". Guardado en Latiddo."));
    }
    const cJSON* tz = cJSON_GetObjectItemCaseSensitive(json, "tz");
    if (cJSON_IsString(tz)) {
        const std::string setting = tz->valuestring;
        cJSON_Delete(json);
        std::string error;
        if (!latiddo_clock::SetZone(setting, &error)) {
            return SendError(req, "400 Bad Request", error.c_str());
        }
        return SendJson(req, Result(true, "Zona horaria guardada."));
    }
    // {"claude": {"needs": true, ...}}: the Claude notices (only the keys sent change)
    const cJSON* claude = cJSON_GetObjectItemCaseSensitive(json, "claude");
    if (cJSON_IsObject(claude)) {
        latiddo_claude::Settings s = latiddo_claude::GetSettings();
        int changed = 0;
        auto take = [&](const char* key, bool* field) {
            const cJSON* v = cJSON_GetObjectItemCaseSensitive(claude, key);
            if (cJSON_IsBool(v)) {
                *field = cJSON_IsTrue(v);
                changed++;
            }
        };
        take("needs", &s.needs);
        take("sound", &s.sound);
        take("wink", &s.wink);
        take("working", &s.working);
        take("usage", &s.usage);
        take("back", &s.back);
        take("jump", &s.jump);
        take("jump_sound", &s.jump_sound);
        bool bad = false;
        auto take_minute = [&](const char* key, int* field) {
            const cJSON* v = cJSON_GetObjectItemCaseSensitive(claude, key);
            if (cJSON_IsNumber(v)) {
                if (v->valueint < 0 || v->valueint >= 24 * 60) {
                    bad = true;
                    return;
                }
                *field = v->valueint;
                changed++;
            }
        };
        take_minute("night_start", &s.night_start);
        take_minute("night_end", &s.night_end);
        cJSON_Delete(json);
        if (bad) {
            return SendError(req, "400 Bad Request", "La hora va de 00:00 a 23:59");
        }
        if (changed == 0) {
            return SendError(req, "400 Bad Request", "Ningún ajuste de Claude conocido");
        }
        latiddo_claude::SetSettings(s);
        return SendJson(req, Result(true, "Guardado."));
    }
    const cJSON* talk = cJSON_GetObjectItemCaseSensitive(json, "talk_over_battery");
    if (cJSON_IsBool(talk)) {
        const bool on = cJSON_IsTrue(talk);
        cJSON_Delete(json);
        latiddo_power::SetTalkOver(on);
        return SendJson(req, Result(true, on ? "Te escuchará siempre mientras habla."
                                             : "Mientras habla no te escuchará."));
    }
    cJSON* listen = cJSON_GetObjectItemCaseSensitive(json, "listen_on_battery");
    const bool known = cJSON_IsBool(listen);
    const bool on = cJSON_IsTrue(listen);
    cJSON_Delete(json);
    if (!known) {
        return SendError(req, "400 Bad Request", "Falta «listen_on_battery» (true o false) o «claude»");
    }
    latiddo_power::SetListenOnBattery(on);
    const std::string w = "«" + WakeWordName() + "»";
    return SendJson(req, Result(true, on ? "Con batería escuchará " + w + "."
                                         : "Con batería no escuchará " + w + ": háblale con el botón."));
}

// ---------------------------------------------------------------- habits and flight mode

// {"clock", "max", "streak", "complete", "timer": {id, left} | null,
//  "habits": [{id, name, days, kind, goal, unit, remind, time, until, schedule, goal_text, today, amount, done,
//  skipped}]}
std::string HabitsJson() {
    namespace rules = latiddo_habits_rules;
    const latiddo_habits::Snapshot s = latiddo_habits::Get();
    cJSON* root = cJSON_CreateObject();
    AddClock(root);
    cJSON_AddNumberToObject(root, "max", latiddo_habits::kMaxHabits);
    cJSON_AddNumberToObject(root, "streak", s.streak);
    cJSON_AddBoolToObject(root, "complete", s.counted);
    if (s.timer_id != 0) {
        cJSON* t = cJSON_AddObjectToObject(root, "timer");
        cJSON_AddNumberToObject(t, "id", s.timer_id);
        cJSON_AddNumberToObject(t, "left", s.timer_left_s);
    } else {
        cJSON_AddNullToObject(root, "timer");
    }
    rules::State st;
    st.progress = s.amounts;
    cJSON* list = cJSON_AddArrayToObject(root, "habits");
    for (const auto& h : s.habits) {
        cJSON* o = cJSON_CreateObject();
        cJSON_AddNumberToObject(o, "id", h.id);
        cJSON_AddStringToObject(o, "name", h.name.c_str());
        cJSON_AddNumberToObject(o, "days", h.days);
        cJSON_AddStringToObject(o, "kind", h.kind == rules::Kind::kAmount ? "amount"
                                           : h.kind == rules::Kind::kTimer ? "timer" : "check");
        cJSON_AddNumberToObject(o, "goal", h.goal);
        cJSON_AddStringToObject(o, "unit", h.unit.c_str());
        cJSON_AddStringToObject(o, "time", rules::TimeText(h.minute).c_str());
        cJSON_AddStringToObject(o, "remind", h.remind == rules::Remind::kSpread ? "spread"
                                             : h.remind == rules::Remind::kNone   ? "none"
                                                                                  : "once");
        cJSON_AddStringToObject(o, "until", rules::TimeText(h.until).c_str());
        cJSON_AddStringToObject(o, "schedule", rules::ScheduleText(h).c_str());
        cJSON_AddStringToObject(o, "goal_text", rules::GoalText(h).c_str());
        const bool today = std::find(s.today.begin(), s.today.end(), h.id) != s.today.end();
        cJSON_AddBoolToObject(o, "today", today);
        cJSON_AddNumberToObject(o, "amount", rules::Amount(st, h.id));
        cJSON_AddBoolToObject(o, "done", rules::IsDone(h, st));
        // «hoy no» today
        cJSON_AddBoolToObject(o, "skipped", today && !rules::IsDone(h, st) &&
                                                std::find(s.skipped.begin(), s.skipped.end(), h.id) != s.skipped.end());
        cJSON_AddItemToArray(list, o);
    }
    return Print(root);
}

esp_err_t HabitsGetHandler(httpd_req_t* req) {
    if (!Check(req, false)) {
        return ESP_OK;
    }
    return SendJson(req, HabitsJson());
}

// {"action":"save","id":0|n,"name","days":0-127,"kind":"check"|"amount"|"timer","goal","unit",
//  "remind":"once"|"spread"|"none","time":"HH:MM","until":"HH:MM"} |
// {"action":"done","id","done":bool} |
// {"action":"add","id","amount":±1} |
// {"action":"skip","id","skip":bool}: «Hoy no» (true) or taken away (false)
esp_err_t HabitsPostHandler(httpd_req_t* req) {
    namespace rules = latiddo_habits_rules;
    if (!Check(req, true)) {
        return ESP_OK;
    }
    cJSON* json = ReadJson(req);
    if (json == nullptr) {
        return ESP_OK;
    }
    const std::string action = String(json, "action");
    rules::Habit h;
    h.id = Int(json, "id", 0);
    h.name = String(json, "name");
    h.days = Int(json, "days", rules::kAllDays);
    const std::string kind = String(json, "kind");
    h.kind = kind == "amount" ? rules::Kind::kAmount : kind == "timer" ? rules::Kind::kTimer : rules::Kind::kCheck;
    h.goal = Int(json, "goal", 1);
    h.unit = String(json, "unit");
    const std::string remind = String(json, "remind");
    h.remind = remind == "spread" ? rules::Remind::kSpread
             : remind == "none"   ? rules::Remind::kNone
                                  : rules::Remind::kOnce;
    const bool time_ok = rules::ParseTime(String(json, "time"), &h.minute);
    const std::string until = String(json, "until");
    if (!until.empty()) {
        rules::ParseTime(until, &h.until);
    }
    const cJSON* done = cJSON_GetObjectItemCaseSensitive(json, "done");
    const bool mark = !cJSON_IsFalse(done);
    const int amount = Int(json, "amount", 1);
    const bool skip = !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(json, "skip"));
    cJSON_Delete(json);
    latiddo_activity::Notify("portal: habit");
    if (action == "save") {
        if (!time_ok && h.remind != rules::Remind::kNone) {
            return SendJson(req, Result(false, "La hora no es válida (HH:MM)"));
        }
        return SendJson(req, FromTool(latiddo_habits::Save(h)));
    }
    if (action == "done") {
        return SendJson(req, FromTool(latiddo_habits::SetDone(h.id, mark, "portal")));
    }
    if (action == "add") {
        return SendJson(req, FromTool(latiddo_habits::AddAmount(h.id, amount, "portal")));
    }
    if (action == "skip") {
        return SendJson(req, FromTool(latiddo_habits::Skip(h.id, skip, "portal")));
    }
    return SendError(req, "400 Bad Request", "Acción desconocida: " + action);
}

esp_err_t HabitsDeleteHandler(httpd_req_t* req) {
    if (!Check(req, false)) {
        return ESP_OK;
    }
    const char* slash = strrchr(req->uri, '/');
    const int id = slash != nullptr ? atoi(slash + 1) : 0;
    if (id <= 0) {
        return SendError(req, "400 Bad Request", "Falta el número del hábito");
    }
    latiddo_activity::Notify("portal: habit");
    return SendJson(req, FromTool(latiddo_habits::Delete(id)));
}

// ---------------------------------------------------------------- shopping list and search (0.6.16)

esp_err_t ShoppingGetHandler(httpd_req_t* req) {
    if (!Check(req, false)) {
        return ESP_OK;
    }
    return SendJson(req, latiddo_shopping::PortalJson());
}

// latiddo_shopping::Portal's actions; the answer: {"ok","message"|"error","list":{...}}
esp_err_t ShoppingPostHandler(httpd_req_t* req) {
    if (!Check(req, true)) {
        return ESP_OK;
    }
    cJSON* json = ReadJson(req);
    if (json == nullptr) {
        return ESP_OK;
    }
    const std::string action = String(json, "action");
    const int id = Int(json, "id", 0);
    const bool flag = !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(json, "bought"));
    std::string text = String(json, "text");
    if (text.empty()) {
        text = String(json, "name");
    }
    std::string store = String(json, "store");
    if (store.empty()) {
        store = String(json, "from");
    }
    const std::string to = String(json, "to");
    cJSON_Delete(json);
    if (action == "store_delete" && store.empty()) {
        store = text;  // the page's «×» sends {"name"} (0.6.16: it read only "store" and never deleted)
    }
    latiddo_activity::Notify("portal: shopping");
    std::string message;
    const bool ok = latiddo_shopping::Portal(action, id, flag, text, store, to, &message);
    std::string out = Result(ok, message);
    out.pop_back();  // the list too, so the page draws it at once
    out += ",\"list\":" + latiddo_shopping::PortalJson() + "}";
    return SendJson(req, out);
}

esp_err_t WebsearchGetHandler(httpd_req_t* req) {
    if (!Check(req, false)) {
        return ESP_OK;
    }
    return SendJson(req, latiddo_websearch::SettingsJson());
}

// {"action":"save","provider",("key"),("searxng")} | {"action":"forget","provider"} | {"action":"test"} |
// {"action":"usage"} (0.6.17: Tavily's balance)
esp_err_t WebsearchPostHandler(httpd_req_t* req) {
    if (!Check(req, true)) {
        return ESP_OK;
    }
    cJSON* json = ReadJson(req);
    if (json == nullptr) {
        return ESP_OK;
    }
    const std::string action = String(json, "action");
    const std::string provider = String(json, "provider");
    const bool has_key = cJSON_IsString(cJSON_GetObjectItemCaseSensitive(json, "key"));
    const std::string key = String(json, "key");
    const bool has_searxng = cJSON_IsString(cJSON_GetObjectItemCaseSensitive(json, "searxng"));
    const std::string searxng = String(json, "searxng");
    cJSON_Delete(json);
    std::string message;
    bool ok = false;
    if (action == "test") {
        ok = latiddo_websearch::StartTest(&message);  // at once: the page asks GET /api/websearch for the result
    } else if (action == "usage") {
        ok = latiddo_websearch::StartUsage(&message);  // the same: "usage" in GET /api/websearch
    } else {
        ok = latiddo_websearch::Save(action, provider, key, has_key, searxng, has_searxng, &message);
    }
    std::string out = Result(ok, message);
    out.pop_back();
    out += ",\"settings\":" + latiddo_websearch::SettingsJson() + "}";
    return SendJson(req, out);
}

esp_err_t HomeGetHandler(httpd_req_t* req) {
    if (!Check(req, false)) {
        return ESP_OK;
    }
    return SendJson(req, latiddo_home::SettingsJson());
}

// Home Assistant (0.6.21): {"action":"save",("url"),("token")} | {"action":"forget"} | {"action":"test"}.
// The token comes in here only: it never goes out again (SettingsJson masks it)
esp_err_t HomePostHandler(httpd_req_t* req) {
    if (!Check(req, true)) {
        return ESP_OK;
    }
    cJSON* json = ReadJson(req);
    if (json == nullptr) {
        return ESP_OK;
    }
    const std::string action = String(json, "action");
    const bool has_url = cJSON_IsString(cJSON_GetObjectItemCaseSensitive(json, "url"));
    const std::string url = String(json, "url");
    const bool has_token = cJSON_IsString(cJSON_GetObjectItemCaseSensitive(json, "token"));
    std::string token = String(json, "token");
    cJSON_Delete(json);
    std::string message;
    const bool ok = action == "test" ? latiddo_home::StartTest(&message)  // at once: GET /api/home for the result
                                     : latiddo_home::Save(action, url, has_url, token, has_token, &message);
    token.assign(token.size(), ' ');  // not left in the freed RAM
    std::string out = Result(ok, message);
    out.pop_back();
    out += ",\"settings\":" + latiddo_home::SettingsJson() + "}";
    return SendJson(req, out);
}

// Telegram (0.6.23): GET /api/telegram, the settings (the token masked), its state and «Averiguar mi ID»
esp_err_t TelegramGetHandler(httpd_req_t* req) {
    if (!Check(req, false)) {
        return ESP_OK;
    }
    return SendJson(req, latiddo_telegram::SettingsJson());
}

// {"action":"save",("token"),("ids"),("reminders")} | {"action":"forget"} | {"action":"test"} |
// {"action":"learn"}. The token comes in here only: it never goes out again (SettingsJson masks it)
esp_err_t TelegramPostHandler(httpd_req_t* req) {
    if (!Check(req, true)) {
        return ESP_OK;
    }
    cJSON* json = ReadJson(req);
    if (json == nullptr) {
        return ESP_OK;
    }
    const std::string action = String(json, "action");
    const bool has_token = cJSON_IsString(cJSON_GetObjectItemCaseSensitive(json, "token"));
    std::string token = String(json, "token");
    const bool has_ids = cJSON_IsString(cJSON_GetObjectItemCaseSensitive(json, "ids"));
    const std::string ids = String(json, "ids");
    const cJSON* rem = cJSON_GetObjectItemCaseSensitive(json, "reminders");
    const bool has_reminders = cJSON_IsBool(rem);
    const bool reminders = cJSON_IsTrue(rem);
    cJSON_Delete(json);
    std::string message;
    const bool ok = action == "test"     ? latiddo_telegram::StartTest(&message)  // at once: GET for the result
                    : action == "learn"  ? latiddo_telegram::StartLearn(&message)
                    : action == "notice" ? latiddo_telegram::SendTestNotice(&message)  // 0.6.25 (D11)
                                         : latiddo_telegram::Save(action, token, has_token, ids, has_ids, reminders,
                                                                  has_reminders, &message);
    token.assign(token.size(), ' ');  // not left in the freed RAM
    std::string out = Result(ok, message);
    out.pop_back();
    out += ",\"settings\":" + latiddo_telegram::SettingsJson() + "}";
    return SendJson(req, out);
}

// {"action":"rhythm","rhythm":"4-6"|"5-5"|"box"|"4-7-8"}: the breathing's rhythm of the travel mode.
// Since 0.6.3 the travel mode is turned on from the robot only (5 clicks, its menu): no Wi-Fi needed.
esp_err_t FlightPostHandler(httpd_req_t* req) {
    if (!Check(req, true)) {
        return ESP_OK;
    }
    cJSON* json = ReadJson(req);
    if (json == nullptr) {
        return ESP_OK;
    }
    const std::string action = String(json, "action");
    const std::string key = String(json, "rhythm");
    cJSON_Delete(json);
    if (action != "rhythm") {
        return SendError(req, "400 Bad Request", "Acción desconocida: " + action);
    }
    latiddo_flight_rules::Rhythm rhythm = latiddo_flight_rules::Rhythm::k46;
    if (!latiddo_flight_rules::ParseRhythm(key, &rhythm)) {
        return SendError(req, "400 Bad Request", "Ritmo de respiración desconocido: " + key);
    }
    latiddo_flight::SetRhythm(rhythm);
    return SendJson(req, Result(true, std::string("Respiración: ") + latiddo_flight_rules::RhythmName(rhythm) + "."));
}

// The diagnostic diary (latiddo_trace): what happened around the last conversations
// {"setting", "active", "label", "city", "zones": [{"id", "label"}, ...]}
esp_err_t ZonesHandler(httpd_req_t* req) {
    if (!Check(req, false)) {
        return ESP_OK;
    }
    const latiddo_clock::Zone z = latiddo_clock::GetZone();
    cJSON* root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "setting", z.setting.c_str());
    cJSON_AddStringToObject(root, "active", z.active.c_str());
    cJSON_AddStringToObject(root, "label", z.label.c_str());
    cJSON_AddStringToObject(root, "city", z.city.c_str());
    cJSON* list = cJSON_AddArrayToObject(root, "zones");
    size_t count = 0;
    const latiddo_zones::Zone* all = latiddo_zones::All(&count);
    for (size_t i = 0; i < count; i++) {
        cJSON* o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "id", all[i].iana);
        cJSON_AddStringToObject(o, "label", all[i].label);
        cJSON_AddItemToArray(list, o);
    }
    return SendJson(req, Print(root));
}

// The update by Wi-Fi (latiddo_ota, 0.6.7): GET its state; POST {"action": "check" | "update" | "back"}
esp_err_t OtaGetHandler(httpd_req_t* req) {
    if (!Check(req, false)) {
        return ESP_OK;
    }
    return SendJson(req, latiddo_ota::StatusJson());
}

esp_err_t OtaPostHandler(httpd_req_t* req) {
    if (!Check(req, true)) {
        return ESP_OK;
    }
    cJSON* json = ReadJson(req);
    if (json == nullptr) {
        return ESP_OK;
    }
    const std::string action = String(json, "action");
    cJSON_Delete(json);
    latiddo_activity::Notify("portal: update");
    std::string why;
    bool ok = false;
    if (action == "check") {
        ok = latiddo_ota::Check(&why);
    } else if (action == "update") {
        ok = latiddo_ota::Update(&why);
    } else if (action == "back") {
        ok = latiddo_ota::Back(&why);
    } else {
        return SendError(req, "400 Bad Request", "Acción desconocida: " + action);
    }
    return SendJson(req, Result(ok, ok ? (action == "check"    ? "Buscando…"
                                          : action == "update" ? "Descargando la versión nueva…"
                                                               : "Volviendo a la versión anterior…")
                                       : why));
}

esp_err_t DebugEventsHandler(httpd_req_t* req) {
    if (!Check(req, false)) {
        return ESP_OK;
    }
    std::string out = latiddo_trace::Json();
    out.pop_back();  // 0.6.16: the last failed web search, to read without USB
    out += ",\"websearch_last_error\":" + latiddo_websearch::LastErrorJson();
    out += ",\"home_last_error\":" + latiddo_home::LastErrorJson();  // 0.6.21: Home Assistant
    out += ",\"telegram_last_error\":" + latiddo_telegram::LastErrorJson() + "}";  // 0.6.23
    return SendJson(req, out);
}

esp_err_t ChatPostHandler(httpd_req_t* req) {
    if (!Check(req, true)) {
        return ESP_OK;
    }
    cJSON* json = ReadJson(req);
    if (json == nullptr) {
        return ESP_OK;
    }
    const std::string text = String(json, "text");
    // 0.6.29: {"end":true} «Terminar» the conversation with the AI, {"clear":true} «🗑 Borrar» it (and
    // the history): {"ok", "reply"}
    const bool end = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json, "end"));
    const bool clear = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json, "clear"));
    cJSON_Delete(json);
    if (end || clear) {
        latiddo_activity::Notify("portal: chat");
        return SendFromApp(req, [clear]() {
            const std::string reply = clear ? latiddo_textchat::ClearByUser() : latiddo_textchat::EndByUser(true);
            cJSON* root = cJSON_CreateObject();
            cJSON_AddBoolToObject(root, "ok", reply == latiddo_textchat_rules::kClearedText ||
                                                  reply == latiddo_textchat_rules::kEndedText);
            cJSON_AddStringToObject(root, "reply", reply.c_str());
            return Print(root);
        });
    }
    if (latiddo_textchat_rules::Chars(text) > latiddo_textchat_rules::kMaxChars) {  // characters, not bytes
        return SendError(req, "400 Bad Request", "Mensaje demasiado largo");
    }
    latiddo_activity::Notify("portal: chat");
    return SendFromApp(req, [text]() {
        const latiddo_chat::Reply r = latiddo_chat::Handle(text);
        cJSON* root = cJSON_CreateObject();
        cJSON_AddStringToObject(root, "reply", r.text.c_str());
        if (r.action.empty()) {
            cJSON_AddNullToObject(root, "action");
        } else {
            cJSON_AddStringToObject(root, "action", r.action.c_str());
        }
        if (r.need.empty()) {
            cJSON_AddNullToObject(root, "need");
        } else {
            cJSON_AddStringToObject(root, "need", r.need.c_str());
        }
        if (r.ai != 0) {
            // 0.6.28: sent to the AI: the page waits for this turn in GET /api/chat ("ai")
            cJSON_AddNumberToObject(root, "ai", r.ai);
            cJSON_AddNumberToObject(root, "boot", latiddo_textchat::Boot());
        }
        return Print(root);
    });
}

esp_err_t ChatGetHandler(httpd_req_t* req) {
    if (!Check(req, false)) {
        return ESP_OK;
    }
    return SendFromApp(req, []() {
        cJSON* root = cJSON_CreateObject();
        cJSON* list = cJSON_AddArrayToObject(root, "messages");
        for (const auto& m : latiddo_chat::History()) {
            cJSON* o = cJSON_CreateObject();
            cJSON_AddStringToObject(o, "from", m.sys ? "sys" : m.mine ? "me" : "bot");  // sys: 0.6.29
            cJSON_AddStringToObject(o, "text", m.text.c_str());
            cJSON_AddNumberToObject(o, "at", static_cast<double>(m.at));
            cJSON_AddItemToArray(list, o);
        }
        latiddo_textchat::AddStatus(root);  // 0.6.28: the chat with the AI (on, busy, the last turn)
        return Print(root);
    });
}

// ---------------------------------------------------------------- server

void StartMdns() {
    if (mdns_on) {
        return;
    }
    if (mdns_init() != ESP_OK) {
        ESP_LOGW(TAG, "mDNS could not start: only http://<IP>");
        return;
    }
    const std::string name = OwnName();
    mdns_hostname_set(name.c_str());
    mdns_instance_name_set("Latiddo");
    mdns_service_add(nullptr, "_http", "_tcp", kPort, nullptr, 0);
    mdns_on = true;
}

// latiddo.local as well, when no other device answers to it (asked over mDNS first). A task of
// its own: the query waits up to kAliasQueryMs.
void AddAlias() {
    xTaskCreate([](void*) {
        esp_ip4_addr_t other = {};
        const esp_err_t r = mdns_query_a(kAlias, kAliasQueryMs, &other);
        esp_netif_ip_info_t info = {};
        esp_netif_t* sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
        if (r == ESP_OK) {
            ESP_LOGI(TAG, "%s.local is taken (" IPSTR "): only %s.local", kAlias, IP2STR(&other),
                     OwnName().c_str());
        } else if (sta != nullptr && esp_netif_get_ip_info(sta, &info) == ESP_OK && info.ip.addr != 0) {
            mdns_ip_addr_t addr = {};
            addr.addr.type = ESP_IPADDR_TYPE_V4;
            addr.addr.u_addr.ip4 = info.ip;
            addr.next = nullptr;
            if (mdns_delegate_hostname_add(kAlias, &addr) == ESP_OK) {
                alias_on = true;
                ESP_LOGI(TAG, "Also %s.local (no other robot answers to it)", kAlias);
            }
        }
        vTaskDelete(nullptr);
    }, "latiddo_alias", 4096, nullptr, 3, nullptr);
}

void RemoveAlias() {
    if (alias_on.exchange(false)) {
        mdns_delegate_hostname_remove(kAlias);
    }
}

// The Wi-Fi drops and returns in the trace log (0.6.14): the portal said «Sin conexión» for a
// minute and the log could not tell whether the Wi-Fi had dropped. Registered once, on the first
// connection (the default event loop exists by then).
void WatchWifi() {
    static bool done = false;
    if (done) {
        return;
    }
    done = true;
    esp_event_handler_register(
        WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED,
        [](void*, esp_event_base_t, int32_t, void* data) {
            const auto* d = static_cast<const wifi_event_sta_disconnected_t*>(data);
            latiddo_trace::Note(latiddo_trace::Ev::kWifiLost, d != nullptr ? d->reason : 0);
        },
        nullptr);
    esp_event_handler_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP,
        [](void*, esp_event_base_t, int32_t, void*) {
            latiddo_trace::Note(latiddo_trace::Ev::kWifiBack, WifiManager::GetInstance().GetRssi());
        },
        nullptr);
}

// A portal request: the Wi-Fi awake, then its own handler (in user_ctx)
esp_err_t FromPortal(httpd_req_t* req) {
    latiddo_power::PortalRequest();
    return reinterpret_cast<esp_err_t (*)(httpd_req_t*)>(req->user_ctx)(req);
}

void Start() {
    WatchWifi();
    latiddo_ota::Init();         // once: what the last update left (it went back?)
    std::lock_guard<std::mutex> lock(server_mutex);
    StartMdns();
    if (server != nullptr) {
        return;
    }
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = kPort;
    config.ctrl_port = kCtrlPort;
    config.max_uri_handlers = 40;  // 36 in use (0.6.23)
    config.max_open_sockets = 5;
    config.lru_purge_enable = true;
    config.stack_size = 6144;
    config.uri_match_fn = httpd_uri_match_wildcard;
    if (httpd_start(&server, &config) != ESP_OK) {
        ESP_LOGE(TAG, "HTTP server could not start");
        server = nullptr;
        return;
    }
    const httpd_uri_t uris[] = {
        {.uri = "/", .method = HTTP_GET, .handler = PageHandler, .user_ctx = nullptr},
        {.uri = "/manifest.webmanifest", .method = HTTP_GET, .handler = AppFileHandler, .user_ctx = nullptr},
        {.uri = "/icon.svg", .method = HTTP_GET, .handler = AppFileHandler, .user_ctx = nullptr},
        {.uri = "/icon-192.png", .method = HTTP_GET, .handler = AppFileHandler, .user_ctx = nullptr},
        {.uri = "/api/status", .method = HTTP_GET, .handler = StatusHandler, .user_ctx = nullptr},
        {.uri = "/api/today", .method = HTTP_GET, .handler = TodayHandler, .user_ctx = nullptr},
        {.uri = "/api/reminders", .method = HTTP_GET, .handler = RemindersGetHandler,
         .user_ctx = nullptr},
        {.uri = "/api/reminders", .method = HTTP_POST, .handler = RemindersPostHandler,
         .user_ctx = nullptr},
        {.uri = "/api/reminders/*", .method = HTTP_DELETE, .handler = RemindersDeleteHandler,
         .user_ctx = nullptr},
        {.uri = "/api/action", .method = HTTP_POST, .handler = ActionHandler, .user_ctx = nullptr},
        {.uri = "/api/chat", .method = HTTP_POST, .handler = ChatPostHandler, .user_ctx = nullptr},
        {.uri = "/api/chat", .method = HTTP_GET, .handler = ChatGetHandler, .user_ctx = nullptr},
        {.uri = "/api/claude", .method = HTTP_POST, .handler = ClaudePostHandler, .user_ctx = nullptr},
        {.uri = "/api/claude", .method = HTTP_GET, .handler = ClaudeGetHandler, .user_ctx = nullptr},
        {.uri = "/api/city", .method = HTTP_POST, .handler = CityPostHandler, .user_ctx = nullptr},
        {.uri = "/api/battery/log", .method = HTTP_GET, .handler = BatteryLogHandler, .user_ctx = nullptr},
        {.uri = "/api/settings", .method = HTTP_POST, .handler = SettingsPostHandler, .user_ctx = nullptr},
        {.uri = "/api/claude-state", .method = HTTP_POST, .handler = ClaudeStatePostHandler, .user_ctx = nullptr},
        {.uri = "/api/habits", .method = HTTP_GET, .handler = HabitsGetHandler, .user_ctx = nullptr},
        {.uri = "/api/habits", .method = HTTP_POST, .handler = HabitsPostHandler, .user_ctx = nullptr},
        {.uri = "/api/habits/*", .method = HTTP_DELETE, .handler = HabitsDeleteHandler, .user_ctx = nullptr},
        {.uri = "/api/flight", .method = HTTP_POST, .handler = FlightPostHandler, .user_ctx = nullptr},
        {.uri = "/api/debug/events", .method = HTTP_GET, .handler = DebugEventsHandler, .user_ctx = nullptr},
        {.uri = "/api/zones", .method = HTTP_GET, .handler = ZonesHandler, .user_ctx = nullptr},
        {.uri = "/api/ota", .method = HTTP_GET, .handler = OtaGetHandler, .user_ctx = nullptr},
        {.uri = "/api/ota", .method = HTTP_POST, .handler = OtaPostHandler, .user_ctx = nullptr},
        {.uri = "/api/report", .method = HTTP_POST, .handler = ReportPostHandler, .user_ctx = nullptr},
        {.uri = "/api/report", .method = HTTP_GET, .handler = ReportGetHandler, .user_ctx = nullptr},
        {.uri = "/api/shopping", .method = HTTP_GET, .handler = ShoppingGetHandler, .user_ctx = nullptr},
        {.uri = "/api/shopping", .method = HTTP_POST, .handler = ShoppingPostHandler, .user_ctx = nullptr},
        {.uri = "/api/websearch", .method = HTTP_GET, .handler = WebsearchGetHandler, .user_ctx = nullptr},
        {.uri = "/api/websearch", .method = HTTP_POST, .handler = WebsearchPostHandler, .user_ctx = nullptr},
        {.uri = "/api/home", .method = HTTP_GET, .handler = HomeGetHandler, .user_ctx = nullptr},
        {.uri = "/api/home", .method = HTTP_POST, .handler = HomePostHandler, .user_ctx = nullptr},
        {.uri = "/api/telegram", .method = HTTP_GET, .handler = TelegramGetHandler, .user_ctx = nullptr},
        {.uri = "/api/telegram", .method = HTTP_POST, .handler = TelegramPostHandler, .user_ctx = nullptr},
    };
    for (const auto& u : uris) {
        // The portal's requests keep the Wi-Fi without power save for 2 min (0.6.14,
        // latiddo_power::PortalRequest); the bridge's (its hooks and usage) do not
        const bool bridge = u.method == HTTP_POST &&
                            (std::strcmp(u.uri, "/api/claude") == 0 || std::strcmp(u.uri, "/api/claude-state") == 0);
        httpd_uri_t w = u;
        if (!bridge) {
            w.user_ctx = reinterpret_cast<void*>(u.handler);
            w.handler = FromPortal;
        }
        httpd_register_uri_handler(server, &w);
    }
    ESP_LOGI(TAG, "Portal: http://%s.local and http://%s (page %u bytes gzip)", OwnName().c_str(),
             Ip().c_str(), static_cast<unsigned>(kLatiddoPortalPageSize));
    AddAlias();
}

void Stop() {
    std::lock_guard<std::mutex> lock(server_mutex);
    if (server == nullptr) {
        return;
    }
    httpd_stop(server);
    server = nullptr;
    RemoveAlias();
    ESP_LOGI(TAG, "Portal stopped");
}

}  // namespace

NetworkEventCallback WithPortal(NetworkEventCallback callback) {
    return [callback = std::move(callback)](NetworkEvent event, const std::string& data) {
        if (event == NetworkEvent::Disconnected || event == NetworkEvent::WifiConfigModeEnter) {
            Stop();  // before esp-wifi-connect starts its setup server on the same port
        }
        if (callback) {
            callback(event, data);
        }
        if (event == NetworkEvent::Connected) {
            Start();
        }
    };
}

std::string Hostname() {
    return OwnName();
}

std::string Address() {
    const std::string ip = Ip();
    if (server == nullptr || ip.empty()) {
        return "";
    }
    std::string out = "http://" + OwnName() + ".local";
    if (alias_on) {
        out += ", http://" + std::string(kAlias) + ".local";
    }
    return out + " y http://" + ip;
}

void RegisterTools() {
    McpServer::GetInstance().AddTool(
        "self.portal.address",
        "Dice la dirección de la página web de Latiddo en la red de casa (su portal: recordatorios, "
        "Focus, volumen...) y su IP, y la enseña en la pantalla con un código QR para abrirla desde el "
        "móvil. Úsalo cuando el usuario pregunte «¿cuál es tu dirección?», «¿cuál es tu IP?», «¿cómo "
        "abro tu página?» o «¿dónde está tu web?». Devuelve la frase: dísela al usuario tal cual (la "
        "IP con sus puntos).",
        PropertyList(), [](const PropertyList& properties) -> ToolResult {
            const std::string ip = Ip();
            if (server == nullptr || ip.empty()) {
                return std::string("Ahora no estoy conectado a la red de casa, así que mi página "
                                   "no está disponible.");
            }
            ESP_LOGI(TAG, "Address asked: %s", Address().c_str());
            std::string names = "http://" + OwnName() + ".local";
            if (alias_on) {
                names = "http://" + std::string(kAlias) + ".local o " + names;
            }
            // 0.6.18: the QR with the IP on screen too (by the IP it also opens on battery)
            latiddo_infos::ShowPortal(ip, OwnName() + ".local", latiddo_infos::kPortalMs);
            return "Abre en el navegador " + names + " o, si no funciona, http://" + ip +
                   ". Te lo enseño en la pantalla con un código QR para el móvil.";
        });
}

}  // namespace latiddo_portal
