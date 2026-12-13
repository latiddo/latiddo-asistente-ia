#include "latiddo_home.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <mdns.h>
#include <nvs.h>
#include <wifi_manager.h>

#include "application.h"
#include "board.h"
#include "display.h"
#include "latiddo_home_rules.h"
#include "latiddo_lnvs.h"
#include "latiddo_version.h"
#include "mcp_server.h"

#define TAG "LatiddoHome"

namespace latiddo_home {

namespace rules = latiddo_home_rules;
namespace ws = latiddo_websearch_rules;
using ws::Failure;

namespace {

constexpr const char* kNamespace = "home";
constexpr uint32_t kTaskStack = 8192;
constexpr int kWaitMs = rules::kTimeoutMs + 2000;
constexpr int kAfterMs = 5000;
constexpr uint32_t kMdnsMs = 1500;
constexpr int64_t kMdnsKeepUs = 10LL * 60 * 1000000;  // a .local name's IP, kept 10 min

std::mutex mutex;
rules::Stored stored;  // under mutex
std::atomic<bool> busy{false};
enum class TestState { kNone, kRunning, kOk, kError };
TestState test_state = TestState::kNone;  // under mutex
std::string test_message;                 // under mutex
// homeassistant.local -> its IP (asked over mDNS: lwIP does not resolve .local names here)
std::string mdns_name;     // under mutex
std::string mdns_ip;       // under mutex
int64_t mdns_at_us = 0;    // under mutex
std::string last_error_json;  // under mutex, "" none

rules::Stored Snapshot() {
    std::lock_guard<std::mutex> lock(mutex);
    return stored;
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
        return;  // nothing saved
    }
    std::lock_guard<std::mutex> lock(mutex);
    stored.url = GetString(nvs, "url");
    stored.token = GetString(nvs, "token");
    nvs_close(nvs);
    ESP_LOGI(TAG, "Home Assistant: %s", stored.Ready() ? rules::HostPort(stored.url).c_str()
                                        : stored.url.empty() ? "not set" : "no token");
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
    put("url", stored.url);
    put("token", stored.token);
    if (err == ESP_OK) err = nvs_commit(nvs);
    nvs_close(nvs);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Could not save the settings (%s)", esp_err_to_name(err));
    }
    return err == ESP_OK;
}

// ---------------------------------------------------------------- the request (as latiddo_websearch)

struct Job {
    SemaphoreHandle_t done = xSemaphoreCreateBinary();
    ws::Request request;
    int status = -1;  // -1: no connection / no answer
    std::string body;
    bool net_failed = false;
    ws::Stage stage = ws::Stage::kOther;
    int native = 0;
    ws::Memory after;
    ~Job() { vSemaphoreDelete(done); }
};

ws::Memory Measure() {
    ws::Memory m;
    m.internal_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    m.internal_block = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
    m.psram_block = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
    return m;
}

ws::Stage StageOf(const NetworkError& e) {
    switch (e.code) {
        case NetworkErrc::DnsFailed: return ws::Stage::kDns;
        case NetworkErrc::TlsFailed: return ws::Stage::kTls;
        case NetworkErrc::Timeout: return ws::Stage::kTimeout;
        default: return ws::Stage::kConnect;
    }
}

void NetFailed(Job* job, const NetworkError& e) {
    job->net_failed = true;
    job->stage = StageOf(e);
    job->native = e.native;
    job->after = Measure();
    ESP_LOGW(TAG, "Network error: %s", e.ToString().c_str());
}

void RequestTask(void* arg) {
    {  // everything destroyed before vTaskDelete (the request holds the token)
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
    }
    vTaskDelete(nullptr);
}

struct Outcome {
    bool ok = false;      // status 200
    std::string body;
    std::string error;    // short, Spanish
    Failure failure = Failure::kNone;
    int code = 0;         // the HTTP status or the native code
    int ms = 0;
};

// A .local address over http: the same address with the IP (asked over mDNS, kept kMdnsKeepUs)
bool Resolve(std::string* url) {
    std::string host;
    if (!rules::MdnsHost(*url, &host)) return true;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (mdns_name == host && !mdns_ip.empty() && esp_timer_get_time() - mdns_at_us < kMdnsKeepUs) {
            *url = rules::WithHost(*url, mdns_ip);
            return true;
        }
    }
    esp_ip4_addr_t addr = {};
    const std::string name = host.substr(0, host.size() - 6);  // mdns_query_a wants it without «.local»
    if (mdns_query_a(name.c_str(), kMdnsMs, &addr) != ESP_OK || addr.addr == 0) {
        ESP_LOGW(TAG, "mDNS: no answer for %s", host.c_str());
        return false;
    }
    char ip[16];
    snprintf(ip, sizeof(ip), IPSTR, IP2STR(&addr));
    {
        std::lock_guard<std::mutex> lock(mutex);
        mdns_name = host;
        mdns_ip = ip;
        mdns_at_us = esp_timer_get_time();
    }
    ESP_LOGI(TAG, "mDNS: %s is %s", host.c_str(), ip);
    *url = rules::WithHost(*url, ip);
    return true;
}

void ForgetMdns() {
    std::lock_guard<std::mutex> lock(mutex);
    mdns_ip.clear();
    mdns_at_us = 0;
}

void Record(const Outcome& o) {
    char json[160];
    snprintf(json, sizeof(json), "{\"up_s\":%lld,\"kind\":\"%s\",\"code\":%d,\"ms\":%d}",
             static_cast<long long>(esp_timer_get_time() / 1000000), ws::FailureId(o.failure), o.code, o.ms);
    std::lock_guard<std::mutex> lock(mutex);
    last_error_json = json;
}

// Any task but the request's own: waits up to kWaitMs. `test`: «Probar» (a 404 means «not a Home Assistant»)
Outcome Run(const rules::Stored& s, ws::Request request, bool test) {
    Outcome o;
    const std::string host = rules::HostPort(s.url);
    auto fail = [&](Failure f, int code) {
        o.failure = f;
        o.code = code;
        o.error = rules::FailText(f, code, host, test);
        if (f != Failure::kBusy) Record(o);
        return o;
    };
    if (!WifiManager::GetInstance().IsConnected()) {
        return fail(Failure::kNoWifi, 0);
    }
    std::string why;
    if (!ws::EnoughMemory(Measure(), &why)) {
        return fail(Failure::kMemory, 0);
    }
    if (!Resolve(&request.url)) {
        return fail(Failure::kDns, 0);
    }
    bool expected = false;
    if (!busy.compare_exchange_strong(expected, true)) {
        return fail(Failure::kBusy, 0);
    }
    auto job = std::make_shared<Job>();
    job->request = std::move(request);
    const int64_t start = esp_timer_get_time();
    auto* arg = new std::shared_ptr<Job>(job);
    if (xTaskCreate(RequestTask, "latiddo_home", kTaskStack, arg, 3, nullptr) != pdPASS) {
        delete arg;
        busy = false;
        return fail(Failure::kMemory, 0);
    }
    const bool answered = xSemaphoreTake(job->done, pdMS_TO_TICKS(kWaitMs)) == pdTRUE;
    o.ms = static_cast<int>((esp_timer_get_time() - start) / 1000);
    if (!answered) {
        ForgetMdns();
        return fail(Failure::kTimeout, 0);  // the task ends by itself later
    }
    if (job->net_failed) {
        ForgetMdns();  // the IP may have changed
        const Failure f = ws::Classify(job->stage, job->native, job->after);
        return fail(f, f == Failure::kTls ? job->native : 0);
    }
    if (job->status != 200) {
        ESP_LOGW(TAG, "Home Assistant: HTTP %d in %d ms", job->status, o.ms);
        return fail(Failure::kHttp, job->status);
    }
    o.ok = true;
    o.body = std::move(job->body);
    return o;
}

void Notice(const std::string& text, int ms) {
    if (auto* display = Board::GetInstance().GetDisplay(); display != nullptr && !text.empty()) {
        display->ShowNotification(text, ms);
    }
}

ToolResult HomeTool(const std::string& text) {
    const rules::Stored s = Snapshot();
    ws::Request request;
    std::string error;
    if (!rules::BuildProcess(s, text, &request, &error)) {
        return std::unexpected(error);
    }
    Notice("Home Assistant...", kWaitMs);
    Outcome o = Run(s, std::move(request), false);
    if (!o.ok) {
        Notice(o.error, kAfterMs);
        return "No se ha podido hablar con Home Assistant (" + o.error + "). Díselo al usuario en una frase.";
    }
    rules::Answer a;
    if (!rules::ParseProcess(o.body, &a, &error)) {
        ESP_LOGW(TAG, "Home Assistant: answer not understood (%u bytes)", static_cast<unsigned>(o.body.size()));
        o.failure = Failure::kAnswer;
        Record(o);
        Notice(error, kAfterMs);
        return "No se ha podido: " + error + ". Díselo al usuario en una frase.";
    }
    // never the words: the kind, the code and the time
    ESP_LOGI(TAG, "Home Assistant: %s%s%s in %d ms", a.kind == rules::Kind::kDone ? "done"
                                                   : a.kind == rules::Kind::kAnswer ? "answer" : "error",
             a.code.empty() ? "" : " ", a.code.c_str(), o.ms);
    Notice(rules::ScreenLine(a), kAfterMs);
    return rules::ToolText(a);
}

void TestTask(void* arg) {
    {
        auto* s = static_cast<rules::Stored*>(arg);
        ws::Request request;
        std::string error, text;
        bool ok = false;
        if (!rules::BuildConfig(*s, &request, &error)) {
            text = error;
        } else {
            const Outcome o = Run(*s, std::move(request), true);
            if (o.ok) {
                std::string name, version;
                rules::ParseConfig(o.body, &name, &version);  // not understood: still connected
                text = rules::TestOkText(name, version);
                ok = true;
                ESP_LOGI(TAG, "Home Assistant: test ok in %d ms", o.ms);
            } else {
                const std::string hint = rules::PortalHint(o.failure, o.code);
                text = o.error + (hint.empty() ? "" : ". " + hint);
            }
        }
        delete s;
        std::lock_guard<std::mutex> lock(mutex);
        test_state = ok ? TestState::kOk : TestState::kError;
        test_message = text;
    }
    vTaskDelete(nullptr);
}

}  // namespace

void Init() {
    Load();
    auto tool = std::make_unique<McpTool>(
        "self.home",
        "Controla la casa del usuario con su Home Assistant: luces, enchufes, persianas, clima, escenas… y "
        "pregunta cómo están («apaga la luz del salón», «sube la persiana del dormitorio», «¿está encendida la "
        "luz de la cocina?»). Home Assistant sabe qué dispositivos hay: no inventes nombres.\n"
        "- texto: la orden tal como la diría el usuario, en español, corta y en imperativo (o la pregunta). Una "
        "orden por llamada: si pide dos cosas, haz dos llamadas.\n"
        "Devuelve lo que ha hecho o respondido Home Assistant, o por qué no ha podido: díselo al usuario en una "
        "frase.",
        PropertyList({Property("texto", kPropertyTypeString)}),
        [](const PropertyList& p) -> ToolResult { return HomeTool(p["texto"].value<std::string>()); });
    tool->set_visible([]() {
        std::lock_guard<std::mutex> lock(mutex);
        return stored.Ready();  // without Home Assistant, one tool less for the server
    });
    McpServer::GetInstance().AddTool(std::move(tool));
}

std::string SettingsJson() {
    rules::View v;
    {
        std::lock_guard<std::mutex> lock(mutex);
        v.stored = stored;
        v.test_state = test_state == TestState::kNone      ? ""
                       : test_state == TestState::kRunning ? "running"
                       : test_state == TestState::kOk      ? "ok"
                                                           : "error";
        v.test_message = test_message;
    }
    using Apply = Application::LatiddoApply;
    const Apply apply = Application::GetInstance().LatiddoApplyState();
    v.apply_state = apply == Apply::kNone         ? ""
                    : apply == Apply::kWaiting    ? "waiting"
                    : apply == Apply::kConnecting ? "connecting"
                    : apply == Apply::kDone       ? "done"
                                                  : "failed";
    return rules::PortalJson(v);  // the token masked (tests/home_test.cc)
}

bool Save(const std::string& action, const std::string& url, bool has_url, const std::string& token, bool has_token,
          std::string* message) {
    bool before = false;
    bool now = false;
    bool ok = false;
    {
        std::lock_guard<std::mutex> lock(mutex);
        before = stored.Ready();
        rules::Stored next;
        if (rules::ApplySave(stored, action, url, has_url, token, has_token, &next, message)) {
            const rules::Stored old = stored;
            stored = next;
            ok = SaveLocked();
            if (!ok) {
                stored = old;
                *message = "No se ha podido guardar en Latiddo.";
            } else {
                test_state = TestState::kNone;  // another address or token: the last test says nothing
                test_message.clear();
                mdns_ip.clear();
                ESP_LOGI(TAG, "Home Assistant %s", stored.Ready() ? "set" : stored.url.empty() ? "forgotten" : "without token");
            }
        }
        now = stored.Ready();
    }
    if (before != now) {
        ESP_LOGI(TAG, "self.home %s: connecting to the server again", now ? "offered" : "taken away");
        Application::GetInstance().LatiddoReconnectServer();
    }
    return ok;
}

bool StartTest(std::string* message) {
    rules::Stored s;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (!stored.Ready()) {
            *message = stored.url.empty() ? "Falta la dirección de tu Home Assistant." : "Falta el token de Home Assistant.";
            return false;
        }
        if (test_state == TestState::kRunning) {
            *message = "Ya está probando.";
            return true;
        }
        test_state = TestState::kRunning;
        test_message = "Probando…";
        s = stored;
    }
    auto* arg = new rules::Stored(s);
    if (xTaskCreate(TestTask, "latiddo_hatest", 6144, arg, 2, nullptr) != pdPASS) {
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

std::string LastErrorJson() {
    std::lock_guard<std::mutex> lock(mutex);
    return last_error_json.empty() ? "null" : last_error_json;
}

}  // namespace latiddo_home
