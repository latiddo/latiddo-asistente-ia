// The wake word (0.6.32): «Latido» (MultiNet) or «Hey Gigi» (WakeNet9l), whichever the assets
// carry; one app for both (afe_audio_engine.cc picks the detector from srmodels.bin). Pure rules,
// tested on the PC (tests/wake_test.cc):
//   - the name shown and sent to the server: ESP-SR names a WakeNet word from its model info
//     ("wakenet9l_tts2h18_Heygigi_3_…" -> "Heygigi"); Latiddo shows and sends «Hey Gigi". MultiNet
//     already gives the text of its command («Latido»);
//   - the sensitivity, 1 (Baja) .. 9 (Alta) with 5 = factory, on the scale of each detector, each
//     saved under its own NVS key (changing the word does not carry the other's step over).
#pragma once

#include <cctype>
#include <string>
#include <string_view>
#include <vector>

namespace latiddo_wake {

enum class Detector { kNone, kMultiNet, kWakeNet };

constexpr int kSteps = 9;
constexpr int kFactory = 5;

inline int Clamp(int step) {
    return step < 1 ? 1 : step > kSteps ? kSteps : step;
}

// "Heygigi", "heygigi", "hey gigi", "Hey_Gigi" -> "Hey Gigi"; anything else as it is
inline std::string DisplayName(std::string_view raw) {
    std::string norm;
    for (char c : raw) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (c == ' ' || c == '_' || c == '-' || c == ',') continue;
        norm += static_cast<char>(std::tolower(u));
    }
    if (norm == "heygigi") return "Hey Gigi";
    return std::string(raw);
}

// The word the portal and the texts use: the first one the detector has; empty if none (no
// models: talk with the button)
inline std::string PortalName(const std::vector<std::string>& words) {
    for (const auto& w : words) {
        if (!w.empty()) return DisplayName(w);
    }
    return "";
}

// MultiNet («Latido»): Baja (1) .. Alta (9); the factory step (5) is the assets' 0.07
constexpr float kMultiNetThresholds[kSteps] = {0.20f, 0.15f, 0.12f, 0.09f, 0.07f, 0.06f, 0.05f, 0.04f, 0.03f};

// WakeNet («Hey Gigi»): a higher threshold hears less. ESP-SR takes 0.4 .. 0.9999; the factory
// step (5) is 0, «the model's own» (0.587 / 0.595 for wn9l_heygigi), so it is never overridden
// with a number of ours. Steps 1-4 softened after the Waveshare test of 18/12 (0.80, 0.73 and 0.67
// did not hear «Hey Gigi» at 1 m; 0.63 did): small steps above the model's, so that Baja still hears
// it at 1 m said clearly. 6-9 as first set (more sensitive: up to each one).
constexpr float kWakeNetThresholds[kSteps] = {0.64f, 0.62f, 0.61f, 0.60f, 0.0f, 0.55f, 0.51f, 0.47f, 0.43f};
// The strictest step that still has to hear «Hey Gigi» at 1 m (0.63 did on 18/12)
constexpr float kWakeNetBajaMax = 0.64f;

// The threshold for a step. WakeNet: 0 = leave the model's own (the factory step). MultiNet: always
// a number (its factory step is the assets' 0.07, so setting it puts the factory back at once)
inline float Threshold(Detector d, int step) {
    step = Clamp(step);
    if (d == Detector::kWakeNet) return kWakeNetThresholds[step - 1];
    if (d == Detector::kMultiNet) return kMultiNetThresholds[step - 1];
    return 0.0f;
}

// For the log: the number in effect (the factory one when there is no override)
inline float ThresholdShown(Detector d, int step) {
    const float t = Threshold(d, step);
    if (t > 0) return t;
    return d == Detector::kWakeNet ? 0.587f : kMultiNetThresholds[kFactory - 1];
}

// Each detector its own step: "wake" (MultiNet, since 0.6.6) and "wake_wn" (WakeNet, 0.6.32)
inline const char* NvsKey(Detector d) {
    return d == Detector::kWakeNet ? "wake_wn" : "wake";
}

}  // namespace latiddo_wake
