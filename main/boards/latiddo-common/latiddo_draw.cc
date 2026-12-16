#include "latiddo_draw.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <string>

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>

#include "application.h"
#include "board.h"
#include "display.h"
#include "latiddo_draw_rules.h"
#include "latiddo_flight.h"
#include "latiddo_textchat.h"
#include "mcp_server.h"

#define TAG "LatiddoDraw"

namespace latiddo_draw {

namespace {

namespace rules = latiddo_draw_rules;

std::mutex mutex;
latiddo_draw_ui::Fonts fonts{};
bool have_fonts = false;
std::shared_ptr<rules::Drawing> pending;  // from the tool, for the next tick
std::atomic<bool> shown{false};
std::atomic<bool> click{false};

// LVGL task only (Tick)
lv_obj_t* canvas = nullptr;
uint8_t* buffer = nullptr;
int64_t shown_us = 0;
int64_t busy_us = 0;   // the last moment Latiddo was talking (or waiting to)
bool spoke = false;    // it has talked since this drawing came

void Hide(const char* why) {
    if (canvas != nullptr) {
        lv_obj_delete(canvas);
        canvas = nullptr;
    }
    if (buffer != nullptr) {
        heap_caps_free(buffer);
        buffer = nullptr;
    }
    shown = false;
    ESP_LOGI(TAG, "Drawing off (%s), %d s on screen", why, (int)((esp_timer_get_time() - shown_us) / 1000000));
}

bool Show(const rules::Drawing& d) {
    const size_t bytes = rules::kSize * rules::kSize * 2;
    if (buffer == nullptr) {
        buffer = static_cast<uint8_t*>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (buffer == nullptr) {
            ESP_LOGW(TAG, "No PSRAM for the drawing (%u B)", (unsigned)bytes);
            return false;
        }
    }
    const size_t internal_before = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    if (canvas == nullptr) {
        canvas = lv_canvas_create(lv_layer_top());
        lv_canvas_set_buffer(canvas, buffer, rules::kSize, rules::kSize, LV_COLOR_FORMAT_RGB565);
        lv_obj_remove_flag(canvas, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(canvas, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_center(canvas);
    }
    lv_obj_move_foreground(canvas);
    lv_layer_t layer;
    lv_canvas_init_layer(canvas, &layer);
    latiddo_draw_ui::Paint(&layer, d, fonts);
    lv_canvas_finish_layer(canvas, &layer);
    shown = true;
    ESP_LOGI(TAG, "Drawing on: %u primitives; internal RAM free %u B (%d B for it), PSRAM %u B",
             (unsigned)d.prims.size(), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (int)internal_before - (int)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)bytes);
    return true;
}

constexpr const char* kToolName = "self.screen.draw";

ToolResult DrawTool(const std::string& tipo, const std::string& datos, const std::string& titulo) {
    if (latiddo_textchat::Private()) {
        ESP_LOGI(TAG, "Telegram turn: «%s» not drawn (nothing of it at home)", tipo.c_str());
        latiddo_textchat::NotDone(kToolName);  // 0.6.31: no «🔧 dibujo» under the answer
        return rules::NotDrawnReply(rules::NotDrawn::kTelegram);
    }
    if (latiddo_flight::Active() || Application::GetInstance().GetDeviceState() == kDeviceStateWifiConfiguring) {
        latiddo_textchat::NotDone(kToolName);
        return rules::NotDrawnReply(rules::NotDrawn::kNotNow);
    }
    rules::Drawing d;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (!have_fonts) {
            latiddo_textchat::NotDone(kToolName);
            return rules::NotDrawnReply(rules::NotDrawn::kNoScreen);
        }
    }
    {
        // the fonts' metrics are LVGL's: under its lock
        DisplayLockGuard lock(Board::GetInstance().GetDisplay());
        d = rules::Layout(tipo, datos, titulo, latiddo_draw_ui::MakeMetrics(fonts));
    }
    ESP_LOGI(TAG, "self.screen.draw %s «%s» «%s»: %s", tipo.c_str(), datos.c_str(), titulo.c_str(),
             d.error.empty() ? "ok" : d.error.c_str());
    const std::string reply = rules::Reply(d);
    if (d.error.empty()) {
        std::lock_guard<std::mutex> lock(mutex);
        pending = std::make_shared<rules::Drawing>(std::move(d));
    } else {
        latiddo_textchat::NotDone(kToolName);  // nothing drawn: no «🔧 dibujo»
    }
    return reply;
}

}  // namespace

void SetFonts(const latiddo_draw_ui::Fonts& f) {
    std::lock_guard<std::mutex> lock(mutex);
    fonts = f;
    have_fonts = f.small != nullptr && f.medium != nullptr && f.large != nullptr;
}

void RegisterTools() {
    auto tool = std::make_unique<McpTool>(
        kToolName,
        "Dibuja en pantalla mientras explicas, solo si ayuda; textos cortos. tipo: triangulo «3;4;5», angulos "
        "«agudo;recto;obtuso;llano», fraccion «3/4», barras «A:3;B:5», tiempo «1492:Colón», pasos «A;B;C», "
        "formula «E=mc²».",
        PropertyList({Property("tipo", kPropertyTypeString), Property("datos", kPropertyTypeString),
                      Property("titulo", kPropertyTypeString, std::string(""))}),
        [](const PropertyList& p) -> ToolResult {
            return DrawTool(p["tipo"].value<std::string>(), p["datos"].value<std::string>(),
                            p["titulo"].value<std::string>());
        });
    // Offered by Telegram too: hidden there (a test of 0.6.31), the server sent the whole answer
    // twice, the second time with words glued; the AI gets NotDrawnReply instead
    McpServer::GetInstance().AddTool(std::move(tool));
}

bool HandleClick() {
    if (!shown.load()) {
        return false;
    }
    click = true;  // the next tick takes it away
    ESP_LOGI(TAG, "Click: the drawing goes, nothing else");
    return true;
}

bool Tick(bool allowed, bool* woke) {
    *woke = false;
    std::shared_ptr<rules::Drawing> next;
    {
        std::lock_guard<std::mutex> lock(mutex);
        next.swap(pending);
    }
    const int64_t now = esp_timer_get_time();
    if (next) {
        if (!allowed) {
            ESP_LOGI(TAG, "Drawing not shown: another screen is on");
        } else if (Show(*next)) {
            shown_us = busy_us = now;
            spoke = false;
            click = false;
            *woke = true;
            return true;
        }
    }
    if (canvas == nullptr) {
        click = false;
        return false;
    }
    if (click.exchange(false)) {
        Hide("click");
        return false;
    }
    if (!allowed) {
        Hide("another screen");
        return false;
    }
    const DeviceState state = Application::GetInstance().GetDeviceState();
    if (state == kDeviceStateSpeaking) {
        spoke = true;
        busy_us = now;
    } else if (!spoke && state != kDeviceStateIdle) {
        busy_us = now;  // still waiting for the answer that goes with it
    }
    if (now - busy_us >= (int64_t)kAfterSpeakingMs * 1000) {
        Hide("the answer is over");
        return false;
    }
    if (now - shown_us >= (int64_t)kMaxMs * 1000) {
        Hide("60 s");
        return false;
    }
    return true;
}

}  // namespace latiddo_draw
