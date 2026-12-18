#include "protocol.h"
#include "assets.h"
#include "channel_timeout.h"

#include <esp_log.h>

#define TAG "Protocol"

void Protocol::AddClientCapabilities(cJSON* root, bool include_text_font) {
    auto capability = Assets::GetInstance().text_font_capability();
    auto features = cJSON_AddObjectToObject(root, "features");
    if (features == nullptr) {
        return;
    }
    cJSON_AddBoolToObject(features, "mcp", true);
    cJSON_AddBoolToObject(features, "mcp_20260728", true);
    cJSON_AddBoolToObject(features, "udp_probe", true);
#if CONFIG_USE_SERVER_AEC
    cJSON_AddBoolToObject(features, "aec", true);
#else
    cJSON_AddBoolToObject(features, "aec", false);
#endif
    cJSON_AddBoolToObject(features, "glyph_push", capability.glyph_push);

    if (!include_text_font || !capability.glyph_push) {
        return;
    }
    auto font = cJSON_AddObjectToObject(root, "text_font");
    if (font == nullptr) {
        return;
    }
    cJSON_AddStringToObject(font, "bundle", capability.bundle.c_str());
    cJSON_AddStringToObject(font, "charset", capability.charset.c_str());
    cJSON_AddNumberToObject(font, "size", capability.size);
    cJSON_AddNumberToObject(font, "bpp", capability.bpp);
}

void Protocol::OnIncomingJson(std::function<void(const cJSON* root)> callback) {
    on_incoming_json_ = callback;
}

void Protocol::OnIncomingAudio(
    std::function<void(std::unique_ptr<AudioStreamPacket> packet)> callback) {
    on_incoming_audio_ = callback;
}

void Protocol::OnAudioChannelOpened(std::function<void()> callback) {
    on_audio_channel_opened_ = callback;
}

void Protocol::OnAudioChannelClosed(std::function<void()> callback) {
    on_audio_channel_closed_ = callback;
}

void Protocol::OnNetworkError(std::function<void(const std::string& message)> callback) {
    on_network_error_ = callback;
}

void Protocol::OnConnected(std::function<void()> callback) { on_connected_ = callback; }

void Protocol::OnDisconnected(std::function<void()> callback) { on_disconnected_ = callback; }

void Protocol::SetError(const std::string& message) {
    error_occurred_ = true;
    if (on_network_error_ != nullptr) {
        on_network_error_(message);
    }
}

void Protocol::SetError(const std::string& message, const std::string& detail) {
    if (detail.empty()) {
        SetError(message);
        return;
    }
    SetError(message + "\n" + detail);
}

void Protocol::SendAbortSpeaking(AbortReason reason) {
    std::string message = "{\"session_id\":\"" + session_id_ + "\",\"type\":\"abort\"";
    if (reason == kAbortReasonWakeWordDetected) {
        message += ",\"reason\":\"wake_word_detected\"";
    }
    message += "}";
    SendText(message);
}

void Protocol::SendWakeWordDetected(const std::string& wake_word) {
    std::string json = "{\"session_id\":\"" + session_id_ +
                       "\",\"type\":\"listen\",\"state\":\"detect\",\"text\":\"" + wake_word +
                       "\"}";
    SendText(json);
}

void Protocol::SendDetectText(const std::string& text, const std::string& source) {
    cJSON* root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "session_id", session_id_.c_str());
    cJSON_AddStringToObject(root, "type", "listen");
    cJSON_AddStringToObject(root, "state", "detect");
    cJSON_AddStringToObject(root, "text", text.c_str());  // quotes, backslashes... escaped
    if (!source.empty()) {
        cJSON_AddStringToObject(root, "source", source.c_str());  // 0.6.32
    }
    char* json = cJSON_PrintUnformatted(root);
    if (json != nullptr) {
        SendText(json);
        cJSON_free(json);
    }
    cJSON_Delete(root);
}

void Protocol::SendStartListening(ListeningMode mode) {
    std::string message = "{\"session_id\":\"" + session_id_ + "\"";
    message += ",\"type\":\"listen\",\"state\":\"start\"";
    if (mode == kListeningModeRealtime) {
        message += ",\"mode\":\"realtime\"";
    } else if (mode == kListeningModeAutoStop) {
        message += ",\"mode\":\"auto\"";
    } else {
        message += ",\"mode\":\"manual\"";
    }
    message += "}";
    SendText(message);
}

void Protocol::SendStopListening() {
    std::string message =
        "{\"session_id\":\"" + session_id_ + "\",\"type\":\"listen\",\"state\":\"stop\"}";
    SendText(message);
}

void Protocol::SendMcpMessage(const std::string& payload) {
    std::string message =
        "{\"session_id\":\"" + session_id_ + "\",\"type\":\"mcp\",\"payload\":" + payload + "}";
    SendText(message);
}

bool Protocol::IsTimeout() const {
    const int kTimeoutSeconds = 120;
    (void)kTimeoutSeconds;  // Latiddo (0.6.31): channel_timeout::kTimeoutSeconds, the same 120 s
    auto ms = [](std::chrono::steady_clock::time_point t) {
        return static_cast<int64_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(t.time_since_epoch()).count());
    };
    const int64_t now = ms(std::chrono::steady_clock::now());
    const int64_t last = ms(last_incoming_time_), opened = ms(opened_time_);
    bool timeout = channel_timeout::TimedOut(last, opened, now);
    if (timeout) {
        // Latiddo (0.6.31): a warning, not an error: a channel without talking ends like this
        ESP_LOGW(TAG, "Channel timeout %ld seconds", (long)(channel_timeout::SilentMs(last, opened, now) / 1000));
    }
    return timeout;
}
