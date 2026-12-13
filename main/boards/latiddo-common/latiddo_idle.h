#ifndef LATIDDO_IDLE_H
#define LATIDDO_IDLE_H

#include <cstdint>

#include "sdkconfig.h"

// Idle scenes of latiddo-proto (LatiddoDisplay). Every time, in ms, is here and only here.
//
// Final times: T1 = 2 min, T2-T3 = 1-3 min, T4 = 6 min, T5 = 10 min.
namespace latiddo_idle {

constexpr uint32_t kMin = 60 * 1000;

constexpr uint32_t kT1FirstSceneMs = 2 * kMin;   // T1: first idle_run / idle_hum after this long idle
constexpr uint32_t kT2GapMinMs     = 1 * kMin;   // T2: then one every T2..T3 (random)
constexpr uint32_t kT3GapMaxMs     = 3 * kMin;   // T3
constexpr uint32_t kT4SearchMs     = 6 * kMin;   // T4: idle_search once
constexpr uint32_t kT5SleepMs      = 10 * kMin;  // T5: idle_sleep, then sleepy.gif until there is activity

constexpr uint32_t kTickMs         = 250;        // how often the idle state is checked (LVGL timer)
constexpr uint32_t kSceneTimeoutMs = 15 * 1000;  // safety: a scene never lasts longer than this

// Boards with the battery power save (latiddo_power::Present(): latiddo-waveshare-154, and
// latiddo-proto with LATIDDO_BATTERY) put the "sleepy" face on and dim the screen when they go to
// sleep: no scenes there while the application's face is not "neutral" (LatiddoDisplay::IdleAllowed).

}  // namespace latiddo_idle

#endif  // LATIDDO_IDLE_H
