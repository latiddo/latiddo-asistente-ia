#include "latiddo_tuning.h"

#include <atomic>

#include <esp_log.h>
#include <esp_system.h>
#include <esp_timer.h>

#include "backlight.h"
#include "board.h"
#include "settings.h"
#include "wake_words/custom_wake_word.h"

#define TAG "LatiddoTuning"

namespace latiddo_tuning {

namespace {

constexpr const char* kNvs = "latiddo_tune";
std::atomic<int> sensitivity{kFactory};
std::atomic<int> buttons{1};
std::atomic<bool> has_battery{true};

// Baja (1) .. Alta (9); the factory step (5) is the assets' 0.07
constexpr float kThresholds[kSteps] = {0.20f, 0.15f, 0.12f, 0.09f, 0.07f, 0.06f, 0.05f, 0.04f, 0.03f};

int Clamp(int step) {
    return step < 1 ? 1 : step > kSteps ? kSteps : step;
}

}  // namespace

float Threshold(int step) {
    return kThresholds[Clamp(step) - 1];
}

void Init() {
    Settings s(kNvs, false);
    sensitivity = Clamp(s.GetInt("wake", kFactory));
    // only a step changed from the factory one overrides the assets' threshold
    if (sensitivity.load() != kFactory) {
        CustomWakeWord::SetThresholdOverride(Threshold(sensitivity.load()));
    }
    ESP_LOGI(TAG, "«Latido» sensitivity %d of %d (threshold %.2f)", sensitivity.load(), kSteps,
             Threshold(sensitivity.load()));
    // 0.6.11: read once; each board uses the one it has (DIY the buttons, Waveshare the battery)
    buttons = s.GetInt("keys", 1) == 3 ? 3 : 1;
    has_battery = s.GetInt("battery", 1) != 0;
    ESP_LOGI(TAG, "Buttons: %d; battery: %s", buttons.load(), has_battery.load() ? "fitted" : "none");
}

int Sensitivity() {
    return sensitivity.load();
}

void SetSensitivity(int step) {
    step = Clamp(step);
    {
        Settings s(kNvs, true);
        s.SetInt("wake", step);
    }
    sensitivity = step;
    CustomWakeWord::SetThresholdOverride(Threshold(step));
    ESP_LOGI(TAG, "«Latido» sensitivity %d (threshold %.2f)", step, Threshold(step));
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
