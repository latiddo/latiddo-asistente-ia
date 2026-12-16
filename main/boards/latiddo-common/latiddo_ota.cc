#include "latiddo_ota.h"

#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

#include <cJSON.h>
#include <esp_app_format.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <psa/crypto.h>

#include "application.h"
#include "board.h"
#include "display.h"
#include "latiddo_ota_rules.h"
#include "latiddo_version.h"
#include "settings.h"

#define TAG "LatiddoOta"

namespace latiddo_ota {

namespace {

namespace rules = latiddo_ota_rules;

constexpr const char* kNvs = "latiddo_ota";   // "other": the version in the other slot; "try": the
                                                // version just installed, until it starts
constexpr uint32_t kTaskStack = 8192;
constexpr size_t kMaxJson = 16 * 1024;
constexpr size_t kChunk = 4096;

enum class State { kIdle, kChecking, kNone, kAvailable, kDownloading, kDone, kError };

std::mutex mu;
State state = State::kIdle;
std::string error;
std::string latest, date, url, sha256;
std::vector<std::string> notes;
size_t size = 0;
int pct = 0;
std::string rolled_back;                  // the version that did not start (it went back)
std::string other;                        // the version in the other slot, as last known
esp_timer_handle_t confirm_timer = nullptr;

const char* Name(State s) {
    switch (s) {
        case State::kIdle: return "idle";
        case State::kChecking: return "checking";
        case State::kNone: return "none";
        case State::kAvailable: return "available";
        case State::kDownloading: return "downloading";
        case State::kDone: return "done";
        case State::kError: return "error";
    }
    return "idle";
}

void Fail(const std::string& why) {
    ESP_LOGW(TAG, "%s", why.c_str());
    std::lock_guard<std::mutex> lock(mu);
    state = State::kError;
    error = why;
}

void Notify(const std::string& text, int ms = 3000) {
    auto* display = Board::GetInstance().GetDisplay();
    if (display != nullptr) {
        display->ShowNotification(text, ms);
    }
}

std::string LatestUrl() {
    return std::string(rules::kBase) + BOARD_NAME + "/latest.json";
}

// ---------------------------------------------------------------- the check

void CheckTask(void*) {
    auto network = Board::GetInstance().GetNetwork();
    std::unique_ptr<Http> http = network != nullptr ? network->CreateHttp(0) : nullptr;
    if (http == nullptr) {
        Fail("Sin conexión para buscar la actualización.");
        vTaskDelete(nullptr);
        return;
    }
    http->SetHeader("User-Agent", "Latiddo");
    http->SetTimeout(15000);
    if (auto opened = http->Open("GET", LatestUrl()); !opened) {
        Fail("No se pudo conectar con releases.latiddo.com.");
        vTaskDelete(nullptr);
        return;
    }
    auto status = http->GetStatusCode();
    std::string body = http->ReadAll();
    http->Close();
    http.reset();
    if (!status || *status != 200) {
        Fail(status && *status == 404 ? "Todavía no hay actualizaciones publicadas para esta placa."
                                      : "releases.latiddo.com respondió con un error (" +
                                            std::to_string(status ? *status : -1) + ").");
        vTaskDelete(nullptr);
        return;
    }
    if (body.size() > kMaxJson) {
        Fail("latest.json es demasiado grande.");
        vTaskDelete(nullptr);
        return;
    }
    cJSON* root = cJSON_Parse(body.c_str());
    // Two shapes (0.6.8): the app's url / size / sha256 at the top, or in "app" (the release pages'
    // latest.json, with "full", "manifest"...); the notes in "notes" (a list or a text) or "notes_es";
    // "firmware_version" (what the robot will say, «0.6.8») compared when there, «version» shown
    const cJSON* app_obj = cJSON_GetObjectItemCaseSensitive(root, "app");
    const cJSON* where = cJSON_IsObject(app_obj) ? app_obj : root;
    auto text = [](const cJSON* obj, const char* key) {
        const cJSON* v = cJSON_GetObjectItemCaseSensitive(obj, key);
        return cJSON_IsString(v) ? std::string(v->valuestring) : std::string();
    };
    const std::string v = text(root, "version"), app = rules::AppUrl(BOARD_NAME, text(where, "url")),
                      sha = text(where, "sha256");
    const std::string firmware = text(root, "firmware_version");
    const cJSON* sz = cJSON_GetObjectItemCaseSensitive(where, "size");
    const double bytes = cJSON_IsNumber(sz) ? sz->valuedouble : 0;
    std::vector<std::string> lines;
    const cJSON* n = cJSON_GetObjectItemCaseSensitive(root, "notes_es");
    if (!cJSON_IsString(n) && !cJSON_IsArray(n)) {
        n = cJSON_GetObjectItemCaseSensitive(root, "notes");
    }
    if (cJSON_IsArray(n)) {
        const cJSON* item = nullptr;
        cJSON_ArrayForEach(item, n) {
            if (cJSON_IsString(item) && lines.size() < 20) {
                lines.emplace_back(item->valuestring);
            }
        }
    } else if (cJSON_IsString(n)) {
        lines.emplace_back(n->valuestring);
    }
    std::string when = text(root, "date");
    if (when.empty()) {
        when = text(root, "released").substr(0, 10);  // "2026-11-22T18:41:15Z"
    }
    cJSON_Delete(root);
    if (root == nullptr || v.empty() || app.empty() || sha.size() != 64 || bytes <= 0 || bytes > 16e6) {
        Fail("latest.json no es válido.");
        vTaskDelete(nullptr);
        return;
    }
    const bool newer = rules::CompareVersions(firmware.empty() ? v : firmware, LATIDDO_VERSION) > 0;
    ESP_LOGI(TAG, "Published %s (%u B), running %s: %s", v.c_str(), static_cast<unsigned>(bytes), LATIDDO_VERSION,
             newer ? "available" : "nothing new");
    {
        std::lock_guard<std::mutex> lock(mu);
        latest = v;
        date = when;
        url = app;
        sha256 = sha;
        size = static_cast<size_t>(bytes);
        notes = lines;
        error.clear();
        state = newer ? State::kAvailable : State::kNone;
    }
    vTaskDelete(nullptr);
}

// ---------------------------------------------------------------- the update

void UpdateTask(void*) {
    std::string app, want_sha, version;
    size_t want = 0;
    {
        std::lock_guard<std::mutex> lock(mu);
        app = url;
        want_sha = sha256;
        want = size;
        version = latest;
    }
    const esp_partition_t* slot = esp_ota_get_next_update_partition(nullptr);
    auto network = Board::GetInstance().GetNetwork();
    std::unique_ptr<Http> http = network != nullptr ? network->CreateHttp(0) : nullptr;
    char* buffer = static_cast<char*>(heap_caps_malloc(kChunk, MALLOC_CAP_INTERNAL));
    esp_ota_handle_t handle = 0;
    bool begun = false;
    psa_hash_operation_t hash = PSA_HASH_OPERATION_INIT;
    bool wifi_full = false;
    auto wifi_back = [&wifi_full]() {
        if (wifi_full && Application::GetInstance().GetDeviceState() == kDeviceStateIdle) {
            Board::GetInstance().SetPowerSaveLevel(PowerSaveLevel::LOW_POWER);
        }
        wifi_full = false;
    };
    auto stop = [&](const std::string& why) {
        wifi_back();
        if (begun) {
            esp_ota_abort(handle);
        }
        psa_hash_abort(&hash);
        if (buffer != nullptr) {
            heap_caps_free(buffer);
        }
        if (http != nullptr) {
            http->Close();
        }
        Notify("Actualización cancelada");
        Fail(why);
        vTaskDelete(nullptr);
    };
    if (slot == nullptr || http == nullptr || buffer == nullptr) {
        stop("No se pudo preparar la actualización.");
        return;
    }
    if (psa_crypto_init() != PSA_SUCCESS || psa_hash_setup(&hash, PSA_ALG_SHA_256) != PSA_SUCCESS) {
        stop("No se pudo preparar la comprobación SHA-256.");
        return;
    }
    http->SetHeader("User-Agent", "Latiddo");
    http->SetTimeout(20000);
    if (auto opened = http->Open("GET", app); !opened) {
        stop("No se pudo descargar la actualización.");
        return;
    }
    auto status = http->GetStatusCode();
    if (!status || *status != 200) {
        stop("La descarga respondió con un error (" + std::to_string(status ? *status : -1) + ").");
        return;
    }
    const size_t length = http->GetBodyLength();
    if (length != want) {
        stop("El archivo descargado no tiene el tamaño anunciado.");
        return;
    }
    if (length > slot->size) {
        stop("La versión nueva no cabe en este Latiddo: hay que instalarla por USB.");
        return;
    }
    if (esp_ota_begin(slot, OTA_WITH_SEQUENTIAL_WRITES, &handle) != ESP_OK) {
        stop("No se pudo empezar a escribir la actualización.");
        return;
    }
    begun = true;
    ESP_LOGI(TAG, "Updating to %s: %u B into %s (0x%lx)", version.c_str(), static_cast<unsigned>(length), slot->label,
             static_cast<unsigned long>(slot->address));
    // No Wi-Fi power save while it downloads (0.6.8: in standby it is on, and a download once took
    // 142 s instead of 26); back to it at the end (Wifi()) as the application has it in standby
    Board::GetInstance().SetPowerSaveLevel(PowerSaveLevel::PERFORMANCE);
    wifi_full = true;
    size_t total = 0;
    int shown = -1;
    while (total < length) {
        auto got = http->Read(buffer, kChunk);
        if (!got || *got < 0) {
            stop("Se cortó la descarga.");
            return;
        }
        if (*got == 0) {
            break;
        }
        const size_t n = static_cast<size_t>(*got);
        if (total + n > length) {
            stop("El archivo descargado es más largo de lo anunciado.");
            return;
        }
        psa_hash_update(&hash, reinterpret_cast<const uint8_t*>(buffer), n);
        if (esp_ota_write(handle, buffer, n) != ESP_OK) {
            stop("No se pudo escribir la actualización.");
            return;
        }
        total += n;
        const int p = static_cast<int>(total * 100 / length);
        {
            std::lock_guard<std::mutex> lock(mu);
            pct = p;
        }
        if (p / 10 != shown / 10) {
            shown = p;
            Notify("Actualizando " + std::to_string(p) + " %", 4000);
        }
    }
    http->Close();
    heap_caps_free(buffer);
    buffer = nullptr;
    wifi_back();
    if (total != length) {
        stop("La descarga terminó antes de tiempo.");
        return;
    }
    uint8_t digest[32];
    size_t digest_len = 0;
    if (psa_hash_finish(&hash, digest, sizeof(digest), &digest_len) != PSA_SUCCESS || digest_len != 32 ||
        !rules::SameSha256(want_sha, digest)) {
        stop("El SHA-256 no coincide: no se instala.");
        return;
    }
    begun = false;
    if (esp_ota_end(handle) != ESP_OK) {
        Notify("Actualización cancelada");
        Fail("La imagen descargada no es válida: no se instala.");
        vTaskDelete(nullptr);
        return;
    }
    if (esp_ota_set_boot_partition(slot) != ESP_OK) {
        Notify("Actualización cancelada");
        Fail("No se pudo activar la versión nueva.");
        vTaskDelete(nullptr);
        return;
    }
    {
        Settings s(kNvs, true);
        s.SetString("other", LATIDDO_VERSION);
        s.SetString("try", version);
    }
    {
        std::lock_guard<std::mutex> lock(mu);
        state = State::kDone;
        pct = 100;
    }
    ESP_LOGI(TAG, "Update to %s written and checked: restarting", version.c_str());
    Notify("Actualizado: reiniciando", 3000);
    vTaskDelay(pdMS_TO_TICKS(2500));
    esp_restart();
}

// The other slot holds an app that can be started (Back)
bool OtherValid(const esp_partition_t** out) {
    const esp_partition_t* p = esp_ota_get_next_update_partition(nullptr);
    if (p == nullptr) {
        return false;
    }
    esp_app_desc_t desc;
    if (esp_ota_get_partition_description(p, &desc) != ESP_OK) {
        return false;
    }
    esp_ota_img_states_t st;
    if (esp_ota_get_state_partition(p, &st) == ESP_OK && st != ESP_OTA_IMG_VALID && st != ESP_OTA_IMG_UNDEFINED) {
        return false;  // the one that did not start, or never finished
    }
    if (out != nullptr) {
        *out = p;
    }
    return true;
}

bool Busy() {
    return state == State::kChecking || state == State::kDownloading || state == State::kDone;
}

}  // namespace

void Init() {
    static bool done = false;  // the portal's Start: once is enough
    if (done) {
        return;
    }
    done = true;
    std::string tried, other_version;
    {
        Settings s(kNvs, false);
        tried = s.GetString("try", "");
        other_version = s.GetString("other", "");
    }
    std::string back;
    if (!tried.empty()) {
        if (tried == LATIDDO_VERSION) {
            ESP_LOGI(TAG, "Updated to %s (the other slot: %s)", tried.c_str(), other_version.c_str());
        } else {
            // the new one did not start: the bootloader went back to this one
            ESP_LOGW(TAG, "%s did not start: back to %s", tried.c_str(), LATIDDO_VERSION);
            back = tried;
            other_version = tried;
        }
        Settings w(kNvs, true);
        w.SetString("try", "");
        w.SetString("other", other_version);
    }
    std::lock_guard<std::mutex> lock(mu);
    rolled_back = back;
    other = other_version;
}

namespace {

int64_t ready_ms = -1;  // when the audio service and the screen were up (rules::ReadyAt)

bool Pending() {
    const esp_partition_t* running = esp_ota_get_running_partition();
    esp_ota_img_states_t st;
    return running != nullptr && esp_ota_get_state_partition(running, &st) == ESP_OK &&
           st == ESP_OTA_IMG_PENDING_VERIFY;
}

void ConfirmTick(void*) {
    const int64_t now = esp_timer_get_time() / 1000;
    switch (rules::KeepNewApp(Pending(), ready_ms, now, kConfirmMs)) {
        case rules::Keep::kNow:
            if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
                ESP_LOGI(TAG, "%s confirmed: it stays", LATIDDO_VERSION);
            }
            break;
        case rules::Keep::kWait:  // only with a clock gone wrong: once more, the rest of the wait
            esp_timer_start_once(confirm_timer, static_cast<uint64_t>(kConfirmMs) * 1000);
            break;
        case rules::Keep::kNothing:
            break;
    }
}

}  // namespace

void OnStarted(bool audio_started, bool display_started) {
    Init();  // what the last update left, with or without Wi-Fi
    if (!Pending() || confirm_timer != nullptr) {
        return;
    }
    ready_ms = rules::ReadyAt(audio_started, display_started, esp_timer_get_time() / 1000);
    if (ready_ms < 0) {
        ESP_LOGW(TAG, "%s is new but the %s did not start: not confirmed (a restart goes back)", LATIDDO_VERSION,
                 audio_started ? "screen" : "audio");
        return;
    }
    esp_timer_create_args_t args = {};
    args.callback = ConfirmTick;
    args.name = "latiddo_ota";
    if (esp_timer_create(&args, &confirm_timer) == ESP_OK) {
        esp_timer_start_once(confirm_timer, static_cast<uint64_t>(kConfirmMs) * 1000);
        ESP_LOGI(TAG, "%s is new: confirmed in %d s if it keeps working (with or without Wi-Fi)", LATIDDO_VERSION,
                 kConfirmMs / 1000);
    }
}

bool Check(std::string* why) {
    {
        std::lock_guard<std::mutex> lock(mu);
        if (Busy()) {
            *why = "Ya hay una búsqueda o una actualización en marcha.";
            return false;
        }
        state = State::kChecking;
        error.clear();
    }
    if (xTaskCreate(CheckTask, "latiddo_otack", kTaskStack, nullptr, 2, nullptr) != pdPASS) {
        std::lock_guard<std::mutex> lock(mu);
        state = State::kIdle;
        *why = "No hay memoria para buscar ahora.";
        return false;
    }
    return true;
}

bool Update(std::string* why) {
    const esp_partition_t* slot = esp_ota_get_next_update_partition(nullptr);
    {
        std::lock_guard<std::mutex> lock(mu);
        if (state != State::kAvailable) {
            *why = Busy() ? "Ya hay una actualización en marcha." : "Primero busca la actualización.";
            return false;
        }
        if (slot == nullptr || size > slot->size) {
            *why = "La versión nueva no cabe en este Latiddo: hay que instalarla por USB.";
            return false;
        }
        state = State::kDownloading;
        pct = 0;
        error.clear();
    }
    if (xTaskCreate(UpdateTask, "latiddo_ota", kTaskStack, nullptr, 2, nullptr) != pdPASS) {
        std::lock_guard<std::mutex> lock(mu);
        state = State::kAvailable;
        *why = "No hay memoria para actualizar ahora.";
        return false;
    }
    return true;
}

bool Back(std::string* why) {
    const esp_partition_t* p = nullptr;
    std::string to;
    {
        std::lock_guard<std::mutex> lock(mu);
        if (Busy()) {
            *why = "Hay una actualización en marcha.";
            return false;
        }
        to = other;
    }
    if (to.empty() || to == rolled_back || !OtherValid(&p)) {
        *why = "No hay otra versión guardada a la que volver.";
        return false;
    }
    if (esp_ota_set_boot_partition(p) != ESP_OK) {
        *why = "No se pudo activar la otra versión.";
        return false;
    }
    {
        Settings s(kNvs, true);
        s.SetString("other", LATIDDO_VERSION);
        s.SetString("try", "");
    }
    {
        std::lock_guard<std::mutex> lock(mu);
        state = State::kDone;
    }
    ESP_LOGI(TAG, "Back to %s (%s): restarting", to.c_str(), p->label);
    Notify("Volviendo a la " + to + ": reiniciando", 3000);
    esp_timer_create_args_t args = {};
    args.callback = [](void*) { esp_restart(); };
    args.name = "latiddo_back";
    esp_timer_handle_t t = nullptr;
    if (esp_timer_create(&args, &t) == ESP_OK) {
        esp_timer_start_once(t, 2500 * 1000);
    }
    return true;
}

std::string StatusJson() {
    const esp_partition_t* running = esp_ota_get_running_partition();
    const esp_partition_t* next = esp_ota_get_next_update_partition(nullptr);
    esp_ota_img_states_t st;
    const bool pending = running != nullptr && esp_ota_get_state_partition(running, &st) == ESP_OK &&
                         st == ESP_OTA_IMG_PENDING_VERIFY;
    const bool other_ok = OtherValid(nullptr);
    cJSON* root = cJSON_CreateObject();
    std::lock_guard<std::mutex> lock(mu);
    cJSON_AddStringToObject(root, "state", Name(state));
    cJSON_AddStringToObject(root, "current", LATIDDO_VERSION);
    cJSON_AddStringToObject(root, "board", BOARD_NAME);
    cJSON_AddStringToObject(root, "latest", latest.c_str());
    cJSON_AddStringToObject(root, "date", date.c_str());
    cJSON* n = cJSON_AddArrayToObject(root, "notes");
    for (const auto& line : notes) {
        cJSON_AddItemToArray(n, cJSON_CreateString(line.c_str()));
    }
    cJSON_AddNumberToObject(root, "size", static_cast<double>(size));
    cJSON_AddNumberToObject(root, "pct", pct);
    cJSON_AddStringToObject(root, "error", error.c_str());
    cJSON_AddStringToObject(root, "slot", running != nullptr ? running->label : "");
    cJSON_AddNumberToObject(root, "slot_size", next != nullptr ? static_cast<double>(next->size) : 0);
    cJSON_AddBoolToObject(root, "pending", pending);
    if (rolled_back.empty()) {
        cJSON_AddNullToObject(root, "rolled_back");
    } else {
        cJSON_AddStringToObject(root, "rolled_back", rolled_back.c_str());
    }
    if (other.empty() || other == rolled_back || !other_ok) {
        cJSON_AddNullToObject(root, "previous");
    } else {
        cJSON_AddStringToObject(root, "previous", other.c_str());
    }
    char* out = cJSON_PrintUnformatted(root);
    std::string json = out != nullptr ? out : "{}";
    cJSON_free(out);
    cJSON_Delete(root);
    return json;
}

}  // namespace latiddo_ota
