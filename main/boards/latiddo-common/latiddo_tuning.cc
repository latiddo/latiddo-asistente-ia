#include "latiddo_tuning.h"

#include <atomic>

#include <esp_log.h>
#include <esp_system.h>
#include <esp_timer.h>

#include "backlight.h"
#include "board.h"
#include "settings.h"
#include "engines/afe_audio_engine.h"
#include "latiddo_wake_rules.h"
#include "wake_words/custom_wake_word.h"

#define TAG "LatiddoTuning"

namespace latiddo_tuning {

namespace {

constexpr const char* kNvs = "latiddo_tune";
std::atomic<int> sensitivity{kFactory};      // MultiNet («Latido»)
std::atomic<int> sensitivity_wn{kFactory};   // WakeNet («Hey Gigi», 0.6.32)
std::atomic<int> buttons{1};
std::atomic<bool> has_battery{true};

static_assert(kSteps == latiddo_wake::kSteps && kFactory == latiddo_wake::kFactory, "one scale");

int Clamp(int step) {
    return latiddo_wake::Clamp(step);
}

// the detector the assets gave; before the audio starts, «Latido» (the one of every board so far)
latiddo_wake::Detector Current() {
    return AfeAudioEngine::LatiddoDetector() == 2 ? latiddo_wake::Detector::kWakeNet
                                                  : latiddo_wake::Detector::kMultiNet;
}

}  // namespace

float Threshold(int step) {
    return latiddo_wake::ThresholdShown(Current(), step);
}

const char* WakeWordLog() {
    switch (AfeAudioEngine::LatiddoDetector()) {
        case 1: return "«Latido»";
        case 2: return "«Hey Gigi»";
        default: return "wake word";
    }
}

void Init() {
    using latiddo_wake::Detector;
    Settings s(kNvs, false);
    sensitivity = Clamp(s.GetInt(latiddo_wake::NvsKey(Detector::kMultiNet), kFactory));
    sensitivity_wn = Clamp(s.GetInt(latiddo_wake::NvsKey(Detector::kWakeNet), kFactory));
    // the audio has not started yet: both are left ready, the assets decide which one is used.
    // MultiNet: only a step changed from the factory one overrides the assets' threshold
    if (sensitivity.load() != kFactory) {
        CustomWakeWord::SetThresholdOverride(latiddo_wake::Threshold(Detector::kMultiNet, sensitivity.load()));
    }
    AfeAudioEngine::SetWakeNetThresholdOverride(latiddo_wake::Threshold(Detector::kWakeNet, sensitivity_wn.load()));
    ESP_LOGI(TAG, "Sensitivity: «Latido» %d of %d (threshold %.2f), «Hey Gigi» %d of %d (threshold %.3f)",
             sensitivity.load(), kSteps, latiddo_wake::ThresholdShown(Detector::kMultiNet, sensitivity.load()),
             sensitivity_wn.load(), kSteps, latiddo_wake::ThresholdShown(Detector::kWakeNet, sensitivity_wn.load()));
    // 0.6.11: read once; each board uses the one it has (DIY the buttons, Waveshare the battery)
    buttons = s.GetInt("keys", 1) == 3 ? 3 : 1;
    has_battery = s.GetInt("battery", 1) != 0;
    ESP_LOGI(TAG, "Buttons: %d; battery: %s", buttons.load(), has_battery.load() ? "fitted" : "none");
}

int Sensitivity() {
    return Current() == latiddo_wake::Detector::kWakeNet ? sensitivity_wn.load() : sensitivity.load();
}

void SetSensitivity(int step) {
    step = Clamp(step);
    const auto d = Current();
    {
        Settings s(kNvs, true);
        s.SetInt(latiddo_wake::NvsKey(d), step);
    }
    if (d == latiddo_wake::Detector::kWakeNet) {
        sensitivity_wn = step;
        AfeAudioEngine::SetWakeNetThresholdOverride(latiddo_wake::Threshold(d, step));
    } else {
        sensitivity = step;
        CustomWakeWord::SetThresholdOverride(latiddo_wake::Threshold(d, step));
    }
    ESP_LOGI(TAG, "%s sensitivity %d (threshold %.3f)", WakeWordLog(), step, latiddo_wake::ThresholdShown(d, step));
}

int Brightness() {
    Settings s("display", false);
    const int b = s.GetInt("brightness", kDefaultBrightness);
    return b < kMinBrightness ? kMinBrightness : b > 100 ? 100 : b;
}

void SetBrightness(int percent) {
    percent = percent < kMinBrightness ? kMinBrightness : percent > 100 ? 100 : percent;
    auto backlight = Board::GetInstance().GetBacklight();
    if (backlight != nullptr) {
        backlight->SetBrightness(static_cast<uint8_t>(percent), true);  // saved: RestoreBrightness comes back to it
    }
}

int SavedButtons() {
    Settings s(kNvs, false);
    return s.GetInt("keys", 1) == 3 ? 3 : 1;
}

int Buttons() {
    return buttons.load();
}

void SaveButtons(int n) {
    Settings s(kNvs, true);
    s.SetInt("keys", n == 3 ? 3 : 1);
    ESP_LOGI(TAG, "Buttons: %d (from the next start-up)", n == 3 ? 3 : 1);
}

bool SavedHasBattery() {
    Settings s(kNvs, false);
    return s.GetInt("battery", 1) != 0;
}

bool HasBattery() {
    return has_battery.load();
}

void SaveHasBattery(bool fitted) {
    Settings s(kNvs, true);
    s.SetInt("battery", fitted ? 1 : 0);
    ESP_LOGI(TAG, "Battery: %s (from the next start-up)", fitted ? "fitted" : "none, USB only");
}

void RestartSoon() {
    esp_timer_create_args_t args = {};
    args.callback = [](void*) { esp_restart(); };
    args.name = "latiddo_tune_rst";
    esp_timer_handle_t t = nullptr;
    if (esp_timer_create(&args, &t) == ESP_OK) {
        esp_timer_start_once(t, 2500 * 1000);
    }
}

}  // namespace latiddo_tuning
