#ifndef LATIDDO_WIFI_RULES_H
#define LATIDDO_WIFI_RULES_H

#include <cstdint>

// The Wi-Fi power save of the Latiddo boards (0.6.14). Plain C++, tested on the PC
// (tests/battery_test.cc). Levels as upstream's PowerSaveLevel: 0 LOW_POWER (WIFI_PS_MAX_MODEM,
// the radio wakes about once a second: answers 0.4-2 s late, and the portal could lose the robot
// for a minute, 3 Dec 09:52), 1 BALANCED, 2 PERFORMANCE (no power save).
namespace latiddo_wifi_rules {

constexpr int kLowPower = 0;
constexpr int kPerformance = 2;

// The level to set for the one upstream (or Latiddo) asks: LOW_POWER only on battery and with
// the portal quiet; on cable, and always on a board without a battery (the DIY by default), or
// while the portal asks (PortalWindow), no power save. Other levels as asked.
inline int Effective(int asked, bool battery_board, bool on_battery, bool portal = false) {
    if (asked == kLowPower && !(battery_board && on_battery && !portal)) {
        return kPerformance;
    }
    return asked;
}

// The portal open (0.6.14): with LOW_POWER on battery the portal lost the robot now and then
// («Sin conexión»). Each request of the portal (not the bridge's) keeps the Wi-Fi without power
// save for kSeconds more. Times in ms (monotonic).
class PortalWindow {
public:
    static constexpr int64_t kSeconds = 120;

    // A request at now: true if the window was closed (the power save has to change now)
    bool Request(int64_t now) {
        const bool was = Awake(now);
        last_ = now;
        return !was;
    }
    bool Awake(int64_t now) const { return last_ >= 0 && now - last_ < kSeconds * 1000; }

private:
    int64_t last_ = -1;
};

}  // namespace latiddo_wifi_rules

#endif  // LATIDDO_WIFI_RULES_H
