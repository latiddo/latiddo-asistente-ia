#include "latiddo_silence.h"

#include <atomic>
#include <ctime>
#include <string>

#include <esp_log.h>
#include <esp_timer.h>

#include "latiddo_conversation.h"
#include "latiddo_flight.h"
#include "mcp_server.h"

#define TAG "LatiddoSilence"

namespace latiddo_silence {

namespace {

constexpr int64_t kUsPerMin = 60LL * 1000 * 1000;
std::atomic<int64_t> until_us{0};  // esp_timer_get_time() when it ends; 0: off

// "hasta las 19:30" when the clock is set, else "durante 60 minutos"
std::string EndText(int minutes) {
    time_t end = time(nullptr) + static_cast<time_t>(minutes) * 60;
    struct tm local;
    localtime_r(&end, &local);
    if (local.tm_year < 2025 - 1900) {
        return "durante " + std::to_string(minutes) + (minutes == 1 ? " minuto" : " minutos");
    }
    char buf[8];
    strftime(buf, sizeof(buf), "%H:%M", &local);
    return std::string("hasta las ") + buf;
}

}  // namespace

bool Muted() {
    return Active() || latiddo_flight::Active();
}

bool Active() {
    const int64_t until = until_us.load();
    return until != 0 && esp_timer_get_time() < until;
}

int MinutesLeft() {
    const int64_t left = until_us.load() - esp_timer_get_time();
    if (until_us.load() == 0 || left <= 0) {
        return 0;
    }
    return static_cast<int>((left + kUsPerMin - 1) / kUsPerMin);
}

void Set(int minutes) {
    if (minutes < 1) {
        minutes = 1;
    } else if (minutes > kMaxMinutes) {
        minutes = kMaxMinutes;
    }
    until_us = esp_timer_get_time() + minutes * kUsPerMin;
    ESP_LOGI(TAG, "Silence on: %d min", minutes);
}

void Off() {
    if (until_us.exchange(0) != 0) {
        ESP_LOGI(TAG, "Silence off");
    }
}

bool Toggle() {
    if (Active()) {
        Off();
        return false;
    }
    Set(kDefaultMinutes);
    return true;
}

void RegisterTools() {
    static bool done = false;
    if (done) {
        return;
    }
    done = true;
    auto& mcp = McpServer::GetInstance();

    mcp.AddTool(
        "self.silence.set",
        "Modo silencio: sin pitidos (los avisos salen en pantalla); sigue respondiendo a su nombre. «modo "
        "silencio», «no hagas ruido hasta las 5».\n"
        "- minutes: 60 si no lo dice; «hasta las 17:00» = los minutos desde ahora.\n"
        "Di la frase que devuelve.",
        PropertyList({Property("minutes", kPropertyTypeInteger, kDefaultMinutes, 1, kMaxMinutes)}),
        [](const PropertyList& properties) -> ToolResult {
            const int minutes = properties["minutes"].value<int>();
            Set(minutes);
            latiddo_conversation::CloseAfterAnswer();
            return "Vale, modo silencio " + EndText(minutes) +
                   ". Los avisos saldrán en pantalla, sin pitar.";
        });

    mcp.AddTool(
        "self.silence.off",
        "Quita el modo silencio de Latiddo (vuelven los pitidos). Úsalo para «quita el silencio», "
        "«ya puedes pitar», «desactiva el modo silencio». Devuelve una frase corta: dísela tal "
        "cual.",
        PropertyList(), [](const PropertyList& properties) -> ToolResult {
            if (!Active()) {
                Off();
                return std::string("El modo silencio no estaba puesto.");
            }
            Off();
            latiddo_conversation::CloseAfterAnswer();
            return std::string("Vale, modo silencio quitado.");
        });
}

}  // namespace latiddo_silence
