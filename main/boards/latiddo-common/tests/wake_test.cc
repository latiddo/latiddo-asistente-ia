// Unit tests of the wake word rules (latiddo_wake_rules.h, 0.6.32), on the PC. Standard library only.
//
//   g++ -std=c++20 -I.. wake_test.cc -o wake_test && ./wake_test

#include <cstdio>
#include <string>
#include <vector>

#include "latiddo_wake_rules.h"

namespace {

int failures = 0;
int checks = 0;

void Expect(bool ok, const std::string& what) {
    checks++;
    if (!ok) failures++;
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
}

}  // namespace

int main() {
    using namespace latiddo_wake;

    // the name: what ESP-SR gives for wn9l_heygigi, and other spellings
    Expect(DisplayName("Heygigi") == "Hey Gigi", "«Heygigi» (ESP-SR, wn9l_heygigi) -> «Hey Gigi»");
    Expect(DisplayName("heygigi") == "Hey Gigi", "«heygigi» -> «Hey Gigi»");
    Expect(DisplayName("hey gigi") == "Hey Gigi", "«hey gigi» -> «Hey Gigi»");
    Expect(DisplayName("Hey_Gigi") == "Hey Gigi", "«Hey_Gigi» -> «Hey Gigi»");
    Expect(DisplayName("Hey, Gigi") == "Hey Gigi", "«Hey, Gigi» -> «Hey Gigi»");
    Expect(DisplayName("Latido") == "Latido", "«Latido» (MultiNet) stays");
    Expect(DisplayName("Hi,ESP") == "Hi,ESP", "an unknown word stays as it is");
    Expect(DisplayName("") == "", "an empty word stays empty");
    Expect(DisplayName("Heygigix") == "Heygigix", "a longer word is not taken for «Hey Gigi»");

    // the word for the portal
    Expect(PortalName({"Latido"}) == "Latido", "portal: «Latido»");
    Expect(PortalName({"Heygigi"}) == "Hey Gigi", "portal: «Hey Gigi»");
    Expect(PortalName({"", "Heygigi"}) == "Hey Gigi", "portal: the first word that is not empty");
    Expect(PortalName({}) == "", "portal: no detector -> empty");

    // the scales: 9 steps, factory 5, Alta hears more (a lower threshold)
    for (int s = 1; s < kSteps; s++) {
        Expect(kMultiNetThresholds[s - 1] > kMultiNetThresholds[s], "MultiNet: step " + std::to_string(s) +
               " stricter than " + std::to_string(s + 1));
    }
    Expect(Threshold(Detector::kMultiNet, kFactory) == 0.07f, "MultiNet: the factory step is the assets' 0.07");
    Expect(Threshold(Detector::kWakeNet, kFactory) == 0.0f, "WakeNet: the factory step leaves the model's own");
    for (int s = 1; s <= kSteps; s++) {
        const float t = Threshold(Detector::kWakeNet, s);
        if (s == kFactory) continue;
        Expect(t >= 0.4f && t <= 0.9999f, "WakeNet: step " + std::to_string(s) + " inside ESP-SR's 0.4 .. 0.9999");
    }
    for (int s = 1; s < kSteps; s++) {
        const float a = ThresholdShown(Detector::kWakeNet, s), b = ThresholdShown(Detector::kWakeNet, s + 1);
        Expect(a > b, "WakeNet: step " + std::to_string(s) + " stricter than " + std::to_string(s + 1) +
               " (with the model's 0.587 at 5)");
    }
    // 18/12 on the Waveshare: 0.67 and above did not hear «Hey Gigi» at 1 m, 0.63 did
    Expect(Threshold(Detector::kWakeNet, 1) <= kWakeNetBajaMax, "WakeNet: Baja (1) no stricter than 0.64, so it hears at 1 m");
    Expect(Threshold(Detector::kWakeNet, 1) - 0.587f < 0.06f, "WakeNet: from Baja to the factory step, less than 0.06");
    for (int s = 1; s < kFactory - 1; s++) {
        const float gap = Threshold(Detector::kWakeNet, s) - Threshold(Detector::kWakeNet, s + 1);
        Expect(gap > 0 && gap <= 0.02f + 1e-6f, "WakeNet: step " + std::to_string(s) + " -> " + std::to_string(s + 1) +
               " goes down at most 0.02");
    }
    Expect(Threshold(Detector::kWakeNet, 6) == 0.55f && Threshold(Detector::kWakeNet, 9) == 0.43f, "WakeNet: 6-9 as before (0.55 .. 0.43)");
    Expect(Threshold(Detector::kWakeNet, 0) == Threshold(Detector::kWakeNet, 1), "a step below 1 is 1");
    Expect(Threshold(Detector::kWakeNet, 12) == Threshold(Detector::kWakeNet, 9), "a step above 9 is 9");
    Expect(Threshold(Detector::kNone, 3) == 0.0f, "no detector: no threshold");

    // each detector its own NVS key, the MultiNet one as before 0.6.32
    Expect(std::string(NvsKey(Detector::kMultiNet)) == "wake", "MultiNet: NVS «wake» (as before)");
    Expect(std::string(NvsKey(Detector::kWakeNet)) == "wake_wn", "WakeNet: NVS «wake_wn»");

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
