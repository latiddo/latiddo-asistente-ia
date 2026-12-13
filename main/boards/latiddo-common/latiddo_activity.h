#ifndef LATIDDO_ACTIVITY_H
#define LATIDDO_ACTIVITY_H

#include <cstdint>

// Activity notices for the idle count of LatiddoDisplay (scenes, falling asleep after T5) and the
// battery power save. Anything the user does or that happens on purpose calls Notify(): the
// conversation closed after an order or a farewell, the Focus starting, stopping or asking, a
// button press, an alert that rings or is dismissed.
//
// Notify() does not depend on the display noticing a state change by polling: LatiddoDisplay
// takes the notice on its next idle tick (or as soon as the device is back in standby, e.g. after
// the answer to an order) and then restarts the idle count, ends any scene or sleep and puts the
// normal face back. It also wakes the power save (latiddo_power) right away.
namespace latiddo_activity {

constexpr uint32_t kMaxAgeMs = 60 * 1000;  // a notice not taken within this long is dropped

void Notify(const char* why);  // any task; `why` must be a string literal (log only)

// LatiddoDisplay (LVGL task): the pending notice, taken once; nullptr when there is none or it
// is older than kMaxAgeMs
const char* Take();
bool Pending();

}  // namespace latiddo_activity

#endif  // LATIDDO_ACTIVITY_H
