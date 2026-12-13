#include "latiddo_websearch.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

#include <cJSON.h>
#include <ctime>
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
#include "display.h"
#include "latiddo_lnvs.h"
#include "latiddo_server.h"
#include "latiddo_trace.h"
#include "latiddo_version.h"
#include "latiddo_websearch_rules.h"
#include "mcp_server.h"

#define TAG "LatiddoSearch"

namespace latiddo_websearch {

namespace rules = latiddo_websearch_rules;
using rules::Provider;

namespace {

constexpr const char* kNamespace = "websearch";
constexpr uint32_t kTaskStack = 8192;
constexpr size_t kMinInternalHeap = 40 * 1024;
constexpr int kWaitMs = rules::kTimeoutMs + 2000;
constexpr int kSearchingMs = kWaitMs;
constexpr int kAfterMs = 5000;

std::mutex mutex;
Provider provider = Provider::kXiaozhi;
std::string key_tavily;
std::string key_exa;
std::string searxng;
std::atomic<bool> busy{false};
// «Probar» (portal): runs in its own task, the page asks for the state every second
enum class TestState { kNone, kRunning, kOk, kError };
TestState test_state = TestState::kNone;  // under mutex
std::string test_message;                 // under mutex
// «Ver saldo» (0.6.17, Tavily only): its own task like «Probar»; the last balance stays in RAM (a
// restart forgets it), so opening the portal never asks Tavily
enum class UsageState { kNone, kRunning, kOk, kError };
UsageState usage_state = UsageState::kNone;  // under mutex
std::string usage_message;                   // under mutex: the error of the last ask
std::string usage_note;                      // under mutex: «Puedes volver a consultarlo dentro de 40 s.»
bool usage_known = false;                    // under mutex: usage_last holds a balance
rules::Usage usage_last;                     // under mutex
int64_t usage_at_us = 0;                     // under mutex: when usage_last arrived
int64_t usage_asked_us = 0;                  // under mutex: the last ask that reached Tavily (0: none)
int usage_retry_s = -1;                      // under mutex: what Tavily's last 429 asked
uint32_t usage_gen = 0;                      // under mutex: a new or removed Tavily key throws an answer away

// Under the mutex: another key, or none
void ClearUsageLocked() {
    usage_state = UsageState::kNone;
    usage_message.clear();
    usage_note.clear();
    usage_known = false;
    usage_last = rules::Usage();
    usage_at_us = 0;
    usage_asked_us = 0;
    usage_retry_s = -1;
    usage_gen++;
}

struct Settings {
    Provider provider = Provider::kXiaozhi;
    std::string key;
    std::string base;
};

Settings Snapshot() {
    std::lock_guard<std::mutex> lock(mutex);
    Settings s;
    s.provider = provider;
    s.key = provider == Provider::kTavily ? key_tavily : provider == Provider::kExa ? key_exa : "";
    s.base = searxng;
    return s;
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
        return;  // nothing saved: xiaozhi.me
    }
    std::lock_guard<std::mutex> lock(mutex);
    Provider p = Provider::kXiaozhi;
    rules::ParseProvider(GetString(nvs, "provider"), &p);
    key_tavily = GetString(nvs, "k_tavily");
    key_exa = GetString(nvs, "k_exa");
    searxng = GetString(nvs, "searxng");
    nvs_close(nvs);
    // a service without its key or address: xiaozhi.me
    if ((p == Provider::kTavily && key_tavily.empty()) || (p == Provider::kExa && key_exa.empty()) ||
        (p == Provider::kSearxng && searxng.empty())) {
        p = Provider::kXiaozhi;
    }
    provider = p;
    ESP_LOGI(TAG, "Search: %s", rules::ProviderName(provider));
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
    put("provider", rules::ProviderId(provider));
    put("k_tavily", key_tavily);
    put("k_exa", key_exa);
    put("searxng", searxng);
    if (err == ESP_OK) err = nvs_commit(nvs);
    nvs_close(nvs);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Could not save the settings (%s)", esp_err_to_name(err));
    }
    return err == ESP_OK;
}

// ---------------------------------------------------------------- the request

struct Job {
    SemaphoreHandle_t done = xSemaphoreCreateBinary();
    rules::Request request;
    int status = -1;  // -1: no connection / no answer
    std::string body;
    std::string retry_after;  // the Retry-After header (a 429 of Tavily's balance)
    // when it did not connect or got no status: where it stopped, the native code, the memory then
    bool net_failed = false;
    rules::Stage stage = rules::Stage::kOther;
    int native = 0;
    rules::Memory after;
    ~Job() { vSemaphoreDelete(done); }
};

rules::Memory Measure() {
    rules::Memory m;
    m.internal_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    m.internal_block = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
    m.psram_block = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
    return m;
}

rules::Stage StageOf(const NetworkError& e) {
    switch (e.code) {
        case NetworkErrc::DnsFailed: return rules::Stage::kDns;
        case NetworkErrc::TlsFailed: return rules::Stage::kTls;
        case NetworkErrc::Timeout: return rules::Stage::kTimeout;
        case NetworkErrc::ConnectFailed:
        case NetworkErrc::NetworkUnavailable:
        case NetworkErrc::ServerDisconnected:
        case NetworkErrc::ReceiveFailed:
        case NetworkErrc::TransmitFailed: return rules::Stage::kConnect;
        default: return rules::Stage::kOther;
    }
}

void NetFailed(Job* job, const NetworkError& e) {
    job->net_failed = true;
    job->stage = StageOf(e);
    job->native = e.native;
    job->after = Measure();
    ESP_LOGW(TAG, "Network error: %s (free %u, block %u, PSRAM block %u)", e.ToString().c_str(),
             static_cast<unsigned>(job->after.internal_free), static_cast<unsigned>(job->after.internal_block),
             static_cast<unsigned>(job->after.psram_block));
}

void RequestTask(void* arg) {
    // Everything in this block: vTaskDelete never returns, so what is still alive when it is called is
    // never destroyed. Until 0.6.17 the task's copy of the Job (the whole answer, the request with its
    // key, the semaphore) stayed in RAM after every search.
    {
        std::shared_ptr<Job> job = *static_cast<std::shared_ptr<Job>*>(arg);
        delete static_cast<std::shared_ptr<Job>*>(arg);
        auto network = Board::GetInstance().GetNetwork();
        std::unique_ptr<Http> http = network != nullptr ? network->CreateHttp(0) : nullptr;
        if (http != nullptr) {
            http->SetHeader("User-Agent", "Latiddo/" LATIDDO_VERSION);
            for (const auto& h : job->request.headers) {
                http->SetHeader(h.first, h.second);
            }
            http->SetTimeout(rules::kTimeoutMs);
            if (!job->request.body.empty()) {
                http->SetContent(std::string(job->request.body));
            }
            if (auto opened = http->Open(job->request.method, job->request.url); opened) {
                auto status = http->GetStatusCode();
                job->status = status ? *status : -1;
                if (!status) {
                    NetFailed(job.get(), status.error());
                } else {
                    job->retry_after = http->GetResponseHeader("Retry-After");
                }
                std::vector<char> buf(2048);
                while (job->body.size() < rules::kMaxAnswer) {
                    auto n = http->Read(buf.data(), buf.size());
                    if (!n || *n <= 0) break;
                    job->body.append(buf.data(), static_cast<size_t>(*n));
                }
                if (job->body.size() > rules::kMaxAnswer) job->body.resize(rules::kMaxAnswer);
            } else {
                NetFailed(job.get(), opened.error());
            }
            http->Close();
        }
        http.reset();
        busy = false;
        xSemaphoreGive(job->done);
    }  // the Job goes here unless the caller still holds it (then when the caller is done)
    vTaskDelete(nullptr);
}

struct Outcome {
    bool ok = false;
    std::vector<rules::Result> results;
    std::string error;  // short, for the screen and the model
    rules::Failure failure = rules::Failure::kNone;
    int code = 0;       // the native code or the HTTP status
    int ms = 0;
};

// ---- the last failure: in RAM and in lnvs (survives a power cut), read by /api/debug/events
std::mutex last_mutex;
std::string last_error_json;  // "" none

void Record(const Settings& s, const Outcome& o, const rules::Memory& mem) {
    latiddo_trace::Note(latiddo_trace::Ev::kSearchFail, static_cast<int32_t>(o.failure));
    latiddo_trace::Note(latiddo_trace::Ev::kSearchCode, o.code);
    const time_t now = time(nullptr);
    cJSON* root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "utc", now > 1735689600 ? static_cast<double>(now) : 0);
    cJSON_AddNumberToObject(root, "up_s", static_cast<double>(esp_timer_get_time() / 1000000));
    cJSON_AddStringToObject(root, "provider", rules::ProviderId(s.provider));
    cJSON_AddStringToObject(root, "kind", rules::FailureId(o.failure));
    char code[16];
    snprintf(code, sizeof(code), o.failure == rules::Failure::kHttp ? "%d" : "0x%X", o.code);
    cJSON_AddStringToObject(root, "code", code);
    cJSON_AddStringToObject(root, "text", o.error.c_str());
    cJSON_AddNumberToObject(root, "ms", o.ms);
    cJSON_AddNumberToObject(root, "internal_free", static_cast<double>(mem.internal_free));
    cJSON_AddNumberToObject(root, "internal_block", static_cast<double>(mem.internal_block));
    cJSON_AddNumberToObject(root, "psram_block", static_cast<double>(mem.psram_block));
    char* text = cJSON_PrintUnformatted(root);
    std::string json = text != nullptr ? text : "";
    cJSON_free(text);
    cJSON_Delete(root);
    ESP_LOGW(TAG, "Search failed: %s", json.c_str());
    std::lock_guard<std::mutex> lock(last_mutex);
    last_error_json = json;
    nvs_handle_t nvs;
    if (!json.empty() && latiddo_lnvs::Open(kNamespace, NVS_READWRITE, &nvs) == ESP_OK) {
        if (nvs_set_str(nvs, "last_err", json.c_str()) == ESP_OK) {
            nvs_commit(nvs);
        }
        nvs_close(nvs);
    }
}

void LoadLastError() {
    nvs_handle_t nvs;
    if (latiddo_lnvs::Open(kNamespace, NVS_READONLY, &nvs) != ESP_OK) {
        return;
    }
    std::string json = GetString(nvs, "last_err");
    nvs_close(nvs);
    std::lock_guard<std::mutex> lock(last_mutex);
    last_error_json = json;
}

// Any task but the request's own: waits up to kWaitMs
Outcome Run(const Settings& s, const std::string& query) {
    Outcome o;
    rules::Memory mem = Measure();
    auto fail = [&](rules::Failure f, int code, const std::string& text) {
        o.failure = f;
        o.code = code;
        o.error = text.empty() ? rules::FailText(s.provider, f, code) : text;
        if (f != rules::Failure::kBusy) {
            Record(s, o, mem);
        }
        return o;
    };
    auto job = std::make_shared<Job>();
    std::string error;
    if (!rules::BuildRequest(s.provider, s.base, s.key, query, &job->request, &error)) {
        o.error = error;  // a missing key or address: the settings, not the network
        return o;
    }
    if (!WifiManager::GetInstance().IsConnected()) {
        return fail(rules::Failure::kNoWifi, 0, "");
    }
    std::string why;
    if (!rules::EnoughMemory(mem, &why)) {
        return fail(rules::Failure::kMemory, 0, why);
    }
    bool expected = false;
    if (!busy.compare_exchange_strong(expected, true)) {
        return fail(rules::Failure::kBusy, 0, "");
    }
    const int64_t start = esp_timer_get_time();
    auto* arg = new std::shared_ptr<Job>(job);
    if (xTaskCreate(RequestTask, "latiddo_search", kTaskStack, arg, 3, nullptr) != pdPASS) {
        delete arg;
        busy = false;
        mem = Measure();
        return fail(rules::Failure::kMemory, 0, "Latiddo no tiene memoria libre ahora (no pudo crear la tarea)");
    }
    const bool answered = xSemaphoreTake(job->done, pdMS_TO_TICKS(kWaitMs)) == pdTRUE;
    o.ms = static_cast<int>((esp_timer_get_time() - start) / 1000);
    if (!answered) {
        mem = Measure();
        return fail(rules::Failure::kTimeout, 0, "");  // the task ends by itself later
    }
    if (job->net_failed) {
        mem = job->after;
        return fail(rules::Classify(job->stage, job->native, job->after), job->native, "");
    }
    if (job->status != 200) {
        ESP_LOGW(TAG, "%s: HTTP %d in %d ms", rules::ProviderName(s.provider), job->status, o.ms);
        return fail(rules::Failure::kHttp, job->status, "");
    }
    if (!rules::ParseResults(s.provider, job->body, &o.results, &error)) {
        ESP_LOGW(TAG, "%s: answer not understood (%u bytes)", rules::ProviderName(s.provider),
                 static_cast<unsigned>(job->body.size()));
        return fail(rules::Failure::kAnswer, 0, error);
    }
    o.ok = true;
    ESP_LOGI(TAG, "%s: %u results in %d ms (%u bytes)", rules::ProviderName(s.provider),
             static_cast<unsigned>(o.results.size()), o.ms, static_cast<unsigned>(job->body.size()));
    return o;
}

void Notice(const std::string& text, int ms) {
    if (auto* display = Board::GetInstance().GetDisplay(); display != nullptr && !text.empty()) {
        display->ShowNotification(text, ms);
    }
}

ToolResult SearchTool(const std::string& query) {
    const Settings s = Snapshot();
    if (s.provider == Provider::kXiaozhi) {
        return std::unexpected(std::string("Latiddo no busca por su cuenta: usa la búsqueda del servidor."));
    }
    Notice("Buscando en internet...", kSearchingMs);
    const Outcome o = Run(s, query);
    if (!o.ok) {
        Notice(o.error, kAfterMs);
        return "No se ha podido buscar en internet (" + o.error + "). Díselo al usuario en una frase.";
    }
    const std::string source = rules::SourceLine(o.results);
    Notice(source.empty() ? std::string("Sin resultados") : source, kAfterMs);
    return rules::ToolText(query, o.results);
}

}  // namespace

void Init() {
    Load();
    LoadLastError();
    auto tool = std::make_unique<McpTool>(
        "self.web.search",
        "Busca en internet con el buscador que el usuario ha puesto en Latiddo. Úsalo para lo que no sabes o "
        "cambia con el tiempo: noticias, resultados, horarios, precios, datos recientes («¿quién ganó ayer?», "
        "«¿a qué hora abre el Prado?», «busca en internet…»). Es la búsqueda en internet de este aparato: no "
        "uses otra.\n"
        "- query: solo lo que hay que buscar, corto y claro, en el idioma del usuario. Nunca una dirección web.\n"
        "Devuelve hasta 3 resultados resumidos: cuéntaselo al usuario en una o dos frases, sin leer direcciones. "
        "Si no hay resultados o falla, díselo.",
        PropertyList({Property("query", kPropertyTypeString)}),
        [](const PropertyList& p) -> ToolResult { return SearchTool(p["query"].value<std::string>()); });
    tool->set_visible([]() {
        std::lock_guard<std::mutex> lock(mutex);
        return provider != Provider::kXiaozhi;  // with xiaozhi.me the server searches by itself
    });
    McpServer::GetInstance().AddTool(std::move(tool));
}

std::string LastErrorJson() {
    std::lock_guard<std::mutex> lock(last_mutex);
    return last_error_json.empty() ? "null" : last_error_json;
}

std::string SettingsJson() {
    std::lock_guard<std::mutex> lock(mutex);
    cJSON* root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "provider", rules::ProviderId(provider));
    cJSON* list = cJSON_AddArrayToObject(root, "providers");
    for (Provider p : {Provider::kXiaozhi, Provider::kTavily, Provider::kExa, Provider::kSearxng}) {
        cJSON* o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "id", rules::ProviderId(p));
        // 0.6.20: with the user's own server the first one is «Tu servidor» (it searches, if it can)
        cJSON_AddStringToObject(o, "name", p == Provider::kXiaozhi && latiddo_server::Custom() ? "Tu servidor"
                                                                                                : rules::ProviderName(p));
        const std::string& key = p == Provider::kTavily ? key_tavily : key_exa;
        cJSON_AddStringToObject(o, "key", rules::NeedsKey(p) ? rules::MaskKey(key).c_str() : "");
        cJSON_AddItemToArray(list, o);
    }
    cJSON_AddStringToObject(root, "searxng", searxng.c_str());
    if (test_state != TestState::kNone) {
        cJSON* t = cJSON_AddObjectToObject(root, "test");
        cJSON_AddStringToObject(t, "state", test_state == TestState::kRunning ? "running"
                                            : test_state == TestState::kOk    ? "ok"
                                                                               : "error");
        cJSON_AddStringToObject(t, "message", test_message.c_str());
    }
    // «Ver saldo» (0.6.17): only numbers and the plan's name
    if (usage_state != UsageState::kNone) {
        cJSON* u = cJSON_AddObjectToObject(root, "usage");
        cJSON_AddStringToObject(u, "state", usage_state == UsageState::kRunning ? "running"
                                            : usage_state == UsageState::kOk    ? "ok"
                                                                                 : "error");
        if (usage_state == UsageState::kError && !usage_message.empty()) {
            cJSON_AddStringToObject(u, "message", usage_message.c_str());
        }
        if (!usage_note.empty()) {
            cJSON_AddStringToObject(u, "note", usage_note.c_str());
        }
        if (usage_known) {  // the last balance, also under a later error
            cJSON_AddNumberToObject(u, "age_s", static_cast<double>((esp_timer_get_time() - usage_at_us) / 1000000));
            if (!usage_last.plan.empty()) {
                cJSON_AddStringToObject(u, "plan", usage_last.plan.c_str());
            }
            auto count = [u](const char* name, long v) {
                if (v >= 0) cJSON_AddNumberToObject(u, name, static_cast<double>(v));
            };
            count("plan_used", usage_last.plan_used);
            count("plan_limit", usage_last.plan_limit);
            count("key_used", usage_last.key_used);
            count("key_limit", usage_last.key_limit);  // none: no limit of its own
            count("paygo_used", usage_last.paygo_used);
            count("paygo_limit", usage_last.paygo_limit);
        }
    }
    // After a save that offers or takes away self.web.search: the reconnection (portal «Aplicando…»)
    using Apply = Application::LatiddoApply;
    const Apply apply = Application::GetInstance().LatiddoApplyState();
    if (apply != Apply::kNone) {
        cJSON_AddStringToObject(cJSON_AddObjectToObject(root, "apply"), "state",
                                apply == Apply::kWaiting      ? "waiting"
                                : apply == Apply::kConnecting ? "connecting"
                                : apply == Apply::kDone       ? "done"
                                                              : "failed");
    }
    char* text = cJSON_PrintUnformatted(root);
    std::string out = text != nullptr ? text : "{}";
    cJSON_free(text);
    cJSON_Delete(root);
    return out;
}

namespace {
bool SaveUnderLock(const std::string& action, Provider p, const std::string& key, bool has_key,
                   const std::string& base, bool has_searxng, std::string* message) {
    if (action == "forget") {
        if (p == Provider::kTavily) {
            key_tavily.clear();
            ClearUsageLocked();
        }
        if (p == Provider::kExa) key_exa.clear();
        if (p == Provider::kSearxng) searxng.clear();
        if (provider == p) provider = Provider::kXiaozhi;
        *message = std::string("Quitado. Busca ") + latiddo_server::ServiceName() + " si no eliges otro.";
        return SaveLocked();
    }
    if (action != "save") {
        *message = "Acción desconocida.";
        return false;
    }
    std::string clean;
    if (has_key && rules::NeedsKey(p) && !key.empty()) {
        if (!rules::CleanKey(key, &clean, message)) {
            return false;
        }
        if (p == Provider::kTavily && clean != key_tavily) {
            ClearUsageLocked();  // another key: another balance
        }
        (p == Provider::kTavily ? key_tavily : key_exa) = clean;
    }
    if (has_searxng && p == Provider::kSearxng) {
        if (!rules::CleanBaseUrl(base, &clean, message)) {
            return false;
        }
        searxng = clean;
    }
    if ((p == Provider::kTavily && key_tavily.empty()) || (p == Provider::kExa && key_exa.empty())) {
        *message = std::string("Falta la clave de ") + rules::ProviderName(p) + ".";
        return false;
    }
    if (p == Provider::kSearxng && searxng.empty()) {
        *message = "Falta la dirección de tu SearXNG.";
        return false;
    }
    provider = p;
    ESP_LOGI(TAG, "Search set to %s", rules::ProviderName(p));
    *message = std::string("Guardado: busca ") +
               (p == Provider::kXiaozhi ? latiddo_server::ServiceName() : rules::ProviderName(p)) + ".";
    return SaveLocked();
}
}  // namespace

bool Save(const std::string& action, const std::string& provider_id, const std::string& key, bool has_key,
          const std::string& base, bool has_searxng, std::string* message) {
    Provider p;
    if (!rules::ParseProvider(provider_id, &p)) {
        *message = "Buscador desconocido.";
        return false;
    }
    bool offered_before = false;
    bool offered_now = false;
    bool ok = false;
    {
        std::lock_guard<std::mutex> lock(mutex);
        offered_before = provider != Provider::kXiaozhi;
        ok = SaveUnderLock(action, p, key, has_key, base, has_searxng, message);
        offered_now = provider != Provider::kXiaozhi;
    }
    if (offered_before != offered_now) {
        // self.web.search is offered or taken away: the server reads the tools only when it connects
        // (0.6.16, seen on the DIY: after choosing Tavily the AI still had no search until a restart)
        ESP_LOGI(TAG, "self.web.search %s: connecting to the server again", offered_now ? "offered" : "taken away");
        Application::GetInstance().LatiddoReconnectServer();
    }
    return ok;
}

namespace {
void TestTask(void* arg) {
    {  // destroyed before vTaskDelete (0.6.17: the results and the texts stayed in RAM after each «Probar»)
        auto* s = static_cast<Settings*>(arg);
        const Outcome o = Run(*s, "Latiddo");
        delete s;
        std::string text = o.error;
        if (o.ok) {
            char secs[16];
            snprintf(secs, sizeof(secs), "%d,%d", o.ms / 1000, (o.ms % 1000) / 100);
            text = "Funciona: " + std::to_string(o.results.size()) +
                   (o.results.size() == 1 ? " resultado" : " resultados") + " en " + secs + " s";
        }
        std::lock_guard<std::mutex> lock(mutex);
        test_state = o.ok ? TestState::kOk : TestState::kError;
        test_message = text;
    }
    vTaskDelete(nullptr);
}

// ---- «Ver saldo» (0.6.17): GET api.tavily.com/usage with the saved Tavily key, never recorded in
// the search diary (last_err), never the key in the log or in /api
struct UsageOutcome {
    bool ok = false;
    bool asked = false;  // the request went out: it counts for Tavily's 10 every 10 minutes
    rules::Usage usage;
    std::string error;
    int retry_after_s = -1;
    int ms = 0;
};

UsageOutcome RunUsage(const std::string& key) {
    UsageOutcome o;
    auto job = std::make_shared<Job>();
    if (!rules::BuildUsageRequest(key, &job->request, &o.error)) {
        return o;
    }
    if (!WifiManager::GetInstance().IsConnected()) {
        o.error = rules::FailText(Provider::kTavily, rules::Failure::kNoWifi, 0);
        return o;
    }
    std::string why;
    if (!rules::EnoughMemory(Measure(), &why)) {
        o.error = why;
        return o;
    }
    bool expected = false;
    if (!busy.compare_exchange_strong(expected, true)) {
        o.error = "Latiddo está buscando: prueba en unos segundos";
        return o;
    }
    const int64_t start = esp_timer_get_time();
    auto* arg = new std::shared_ptr<Job>(job);
    if (xTaskCreate(RequestTask, "latiddo_usage", kTaskStack, arg, 3, nullptr) != pdPASS) {
        delete arg;
        busy = false;
        o.error = "Latiddo no tiene memoria libre ahora (no pudo crear la tarea)";
        return o;
    }
    o.asked = true;
    const bool answered = xSemaphoreTake(job->done, pdMS_TO_TICKS(kWaitMs)) == pdTRUE;
    o.ms = static_cast<int>((esp_timer_get_time() - start) / 1000);
    if (!answered) {
        o.error = rules::FailText(Provider::kTavily, rules::Failure::kTimeout, 0);
        ESP_LOGW(TAG, "Tavily usage: no answer in %d ms", o.ms);
        return o;
    }
    if (job->net_failed) {
        o.error = rules::FailText(Provider::kTavily, rules::Classify(job->stage, job->native, job->after), job->native);
        return o;
    }
    if (job->status != 200) {
        o.retry_after_s = rules::ParseRetryAfter(job->retry_after);
        o.error = rules::UsageErrorText(job->status, o.retry_after_s);
        ESP_LOGW(TAG, "Tavily usage: HTTP %d in %d ms (Retry-After %d)", job->status, o.ms, o.retry_after_s);
        return o;
    }
    if (!rules::ParseUsage(job->body, &o.usage, &o.error)) {
        ESP_LOGW(TAG, "Tavily usage: answer not understood (%u bytes)", static_cast<unsigned>(job->body.size()));
        return o;
    }
    o.ok = true;
    ESP_LOGI(TAG, "Tavily usage: %s in %d ms", rules::UsageLog(o.usage).c_str(), o.ms);
    return o;
}

struct UsageArg {
    std::string key;
    uint32_t gen = 0;
};

void UsageTask(void* arg) {
    {  // destroyed before vTaskDelete: the copy of the key too
        std::unique_ptr<UsageArg> a(static_cast<UsageArg*>(arg));
        const UsageOutcome o = RunUsage(a->key);
        std::lock_guard<std::mutex> lock(mutex);
        if (a->gen == usage_gen) {  // else the key changed meanwhile: this answer is not about it
            if (o.asked) {
                usage_asked_us = esp_timer_get_time();
            }
            if (o.ok) {
                usage_last = o.usage;
                usage_known = true;
                usage_at_us = usage_asked_us;
                usage_retry_s = -1;
                usage_message.clear();
            } else {
                usage_message = o.error;
                usage_retry_s = o.retry_after_s;
            }
            usage_state = o.ok ? UsageState::kOk : UsageState::kError;
        }
    }
    vTaskDelete(nullptr);
}
}  // namespace

bool StartTest(std::string* message) {
    const Settings s = Snapshot();
    if (s.provider == Provider::kXiaozhi) {
        *message = latiddo_server::Custom() ? "Busca tu servidor: aquí no hay nada que probar."
                                            : "Con xiaozhi.me busca el servidor: aquí no hay nada que probar.";
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (test_state == TestState::kRunning) {
            *message = "Ya está probando.";
            return true;
        }
        test_state = TestState::kRunning;
        test_message = "Probando…";
    }
    auto* arg = new Settings(s);
    // waits for Run (up to kWaitMs) and keeps the result; the request itself has its own task
    if (xTaskCreate(TestTask, "latiddo_wstest", 6144, arg, 2, nullptr) != pdPASS) {
        delete arg;
        std::lock_guard<std::mutex> lock(mutex);
        test_state = TestState::kError;
        test_message = "Latiddo no tiene memoria libre ahora";
        *message = test_message;
        return false;
    }
    *message = "Probando…";
    return true;
}

bool StartUsage(std::string* message) {
    UsageArg* arg = nullptr;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (key_tavily.empty()) {
            *message = "Falta la clave de Tavily.";
            return false;
        }
        if (usage_state == UsageState::kRunning) {
            *message = "Consultando el saldo…";
            return true;
        }
        const int since = usage_asked_us == 0 ? -1 : static_cast<int>((esp_timer_get_time() - usage_asked_us) / 1000000);
        int wait = 0;
        if (!rules::UsageMayAsk(since, usage_retry_s, &wait)) {
            // Tavily allows 10 every 10 minutes: the last balance (or error) stays, with when to ask again
            usage_note = "Puedes volver a consultarlo dentro de " + rules::WaitText(wait) + ".";
            ESP_LOGI(TAG, "Tavily usage: asked %d s ago, not again for %d s", since, wait);
            *message = usage_note;
            return true;
        }
        usage_state = UsageState::kRunning;
        usage_note.clear();
        arg = new UsageArg{key_tavily, usage_gen};
    }
    // waits for the request (up to kWaitMs) and keeps the balance; the request has its own task
    if (xTaskCreate(UsageTask, "latiddo_wsusage", 6144, arg, 2, nullptr) != pdPASS) {
        delete arg;
        std::lock_guard<std::mutex> lock(mutex);
        usage_state = UsageState::kError;
        usage_message = "Latiddo no tiene memoria libre ahora";
        *message = usage_message;
        return false;
    }
    *message = "Consultando el saldo…";
    return true;
}

}  // namespace latiddo_websearch
