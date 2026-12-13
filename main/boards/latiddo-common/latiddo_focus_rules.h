#ifndef LATIDDO_FOCUS_RULES_H
#define LATIDDO_FOCUS_RULES_H

// Rules of the Focus that do not need ESP-IDF (unit-tested on the PC, tests/text_test.cc).
namespace latiddo_focus_rules {

constexpr int kMinAutoBreak = 1;
constexpr int kMaxAutoBreak = 15;

// The break when the user does not say it: a fifth of the block, rounded, 1 to 15 minutes
// (1 -> 1, 10 -> 2, 25 -> 5, 50 -> 10, 90 -> 15)
constexpr int DefaultBreakMinutes(int work_minutes) {
    const int b = (work_minutes + 2) / 5;
    return b < kMinAutoBreak ? kMinAutoBreak : b > kMaxAutoBreak ? kMaxAutoBreak : b;
}

}  // namespace latiddo_focus_rules

#endif  // LATIDDO_FOCUS_RULES_H
