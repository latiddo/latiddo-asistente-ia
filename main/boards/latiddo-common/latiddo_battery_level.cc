#include "latiddo_battery_level.h"

namespace latiddo_battery_level {

namespace {

// Voltage (mV, robot running) -> percentage. A usual single-cell LiPo curve moved about 0.05 V
// down for the load, with more points at the bottom, where the warnings are (15 % and 5 %, see
// latiddo_power). Checked against the old table of the boards (steps of 20: 3.64 V = 20 %,
// 3.52 V = 1 %) and the Waveshare test (from 3.64 V to 3.52 V in 1 h 15 min): here 3.64 V is
// 14 % and 3.52 V is 6 %. To be refined with a discharge log (latiddo_power writes the voltage
// to the log every minute).
struct Point {
    int mv;
    int percent;
};
constexpr Point kTable[] = {
    {4150, 100}, {4060, 90}, {3980, 80}, {3910, 70}, {3850, 60}, {3800, 50}, {3760, 40},
    {3720, 30},  {3680, 20}, {3650, 15}, {3600, 10}, {3500, 5},  {3400, 1},
};
constexpr int kPoints = sizeof(kTable) / sizeof(kTable[0]);

// The Waveshare 1.54 (0.6.14), from its battery log: a full discharge from the end of a charge
// (2 Dec 11:22, 4064 mV) until it switched off by itself (3 Dec between 03:50 and 03:55, last
// reading 3436 mV), idle and dimmed, Wi-Fi on. Percentage = the time it still had left / 16.5 h,
// rounded (the log: 3800 mV 11 h 48 min left = 72 %, 3650 mV 8 h 23 min = 51 %, 3560 mV 5 h 58
// min = 36 %, 3500 mV 2 h 07 min = 13 %, 3460 mV 32 min = 3 %). Talking or with the screen bright
// it lasts less, but the table reads the voltage at rest (the highest of the minute, see Meter).
// "Batería baja" (15 %) comes at about 3.50 V, 2 h left idle; "Conéctame" (5 %) at about 3.47 V,
// 50 min left.
constexpr Point kWaveshareTable[] = {
    {4060, 100}, {4000, 94}, {3950, 88}, {3900, 84}, {3850, 78}, {3800, 72}, {3750, 66}, {3700, 58},
    {3650, 51},  {3600, 45}, {3560, 36}, {3540, 28}, {3520, 22}, {3500, 13}, {3480, 7},  {3460, 3},
    {3440, 1},
};
constexpr int kWaveshareCount = sizeof(kWaveshareTable) / sizeof(kWaveshareTable[0]);

}  // namespace

int Percent(int millivolts, Curve curve) {
    const Point* table = curve == Curve::kWaveshare ? kWaveshareTable : kTable;
    const int points = curve == Curve::kWaveshare ? kWaveshareCount : kPoints;
    if (millivolts >= table[0].mv) {
        return 100;
    }
    for (int i = 1; i < points; i++) {
        const Point& hi = table[i - 1];
        const Point& lo = table[i];
        if (millivolts >= lo.mv) {
            // Linear between the two points, rounded to the nearest
            const int span = hi.mv - lo.mv;
            const int num = (millivolts - lo.mv) * (hi.percent - lo.percent);
            return lo.percent + (num + span / 2) / span;
        }
    }
    return 1;
}

void Meter::Restart() {
    count_ = 0;
    next_ = 0;
    since_step_ = 0;
}

int Meter::Push(int millivolts) {
    window_[next_] = millivolts;
    next_ = (next_ + 1) % kWindow;
    if (count_ < kWindow) {
        count_++;
    }
    int highest = 0;
    for (int i = 0; i < count_; i++) {
        if (window_[i] > highest) {
            highest = window_[i];
        }
    }
    estimate_ = highest;
    readings_++;
    return highest;
}

void Meter::Resume(int level) {
    if (level >= 1 && level <= 100) {
        shown_ = level;
        resumed_ = true;
    }
}

int Meter::Update(int millivolts, Power power) {
    if (!power_known_ || power != power_) {
        // A new source: the old readings belong to the other one; the level shown stays
        if (power_known_ && power == Power::kBattery) {
            hold_ = kBatteryHold;
        }
        power_known_ = true;
        power_ = power;
        Restart();
    }
    if (millivolts <= 0) {
        return level();
    }
    const int highest = Push(millivolts);
    if (power == Power::kFull) {
        shown_ = 100;  // the charger has finished
        return shown_;
    }
    if (power == Power::kCharging) {
        int target = highest >= kChargeTopMv ? 99 : Percent(highest - kChargeOffsetMv, curve_);
        if (target > 99) {
            target = 99;
        }
        if (WarmingUp()) {
            shown_ = target;
        } else if (target > shown_) {
            if (++since_step_ >= kChargeStepPower) {
                shown_++;
                since_step_ = 0;
            }
        } else {
            since_step_ = 0;
        }
    } else {
        const int percent = Percent(highest, curve_);
        if (WarmingUp()) {
            shown_ = percent;
        } else if (hold_ > 0) {
            hold_--;
        } else if (percent < shown_) {
            shown_ = percent;
        }
    }
    if (shown_ < 1) {
        shown_ = 1;
    }
    return shown_;
}

int Meter::Update(int millivolts, bool on_cable) {
    if (on_cable != on_cable_) {
        // Cable in or out: the old readings belong to the other source. The level shown stays
        // (no jump at that moment); from now on it follows the rule of the new source.
        on_cable_ = on_cable;
        Restart();
    }
    if (millivolts <= 0) {
        return level();
    }
    const int highest = Push(millivolts);
    const int percent = Percent(highest, curve_);
    if (WarmingUp()) {
        shown_ = percent;
    } else if (!on_cable) {
        if (percent < shown_) {
            shown_ = percent;
        }
    } else if (percent > shown_) {
        if (++since_step_ >= kChargeStep) {
            shown_++;
            since_step_ = 0;
        }
    } else {
        since_step_ = 0;
    }
    if (shown_ < 1) {
        shown_ = 1;
    }
    return shown_;
}

LowAlerts::Alert LowAlerts::Update(int level, bool on_battery, int mv, int64_t now) {
    if (level > kRearm) {
        warned_low_ = warned_empty_ = false;  // charged: the next discharge warns again
    }
    // The voltage a minute apart; rising by kRiseMv over the last minutes = charging
    if (mv > 0 && now - last_sample_ >= 60) {
        samples_[sample_next_] = mv;
        sample_next_ = (sample_next_ + 1) % kSamples;
        if (sample_count_ < kSamples) {
            sample_count_++;
        }
        last_sample_ = now;
    }
    int lowest = 0;
    for (int i = 0; i < sample_count_; i++) {
        if (lowest == 0 || samples_[i] < lowest) {
            lowest = samples_[i];
        }
    }
    rising_ = mv > 0 && lowest > 0 && mv - lowest >= kRiseMv;
    if (!on_battery || rising_) {
        battery_since_ = -1;
        return Alert::kNone;
    }
    if (battery_since_ < 0) {
        battery_since_ = now;
    }
    if (now - battery_since_ < kStableSeconds) {
        return Alert::kNone;
    }
    if (level <= kEmpty && !warned_empty_) {
        warned_empty_ = warned_low_ = true;
        return Alert::kEmpty;
    }
    if (level <= kLow && !warned_low_) {
        warned_low_ = true;
        return Alert::kLow;
    }
    return Alert::kNone;
}

Source::State Source::Update(bool charging_pin, int mv, int64_t now) {
    if (charging_pin) {
        state_ = State::kCharging;
        started_ = true;
        if (mv > 0) {
            charge_mv_ = mv;
        }
        low_since_ = -1;
        return state_;
    }
    if (mv <= 0) {  // no voltage: only the pin is known
        if (state_ == State::kCharging || !started_) {
            state_ = State::kBattery;
        }
        started_ = true;
        return state_;
    }
    if (!started_ || state_ == State::kCharging) {
        // start-up, or the pin has just gone off: the end of the charge, or the cable out
        const bool full = mv >= kFullMv && (!started_ || charge_mv_ <= 0 || mv >= charge_mv_ - kUnplugDropMv);
        started_ = true;
        state_ = full ? State::kCableFull : State::kBattery;
        max_mv_ = mv;
        low_since_ = -1;
        return state_;
    }
    if (state_ == State::kCableFull) {
        if (mv > max_mv_) {
            max_mv_ = mv;
        }
        const bool low = mv < max_mv_ - kDropMv || mv < kFullMv - kDropMv;
        if (!low) {
            low_since_ = -1;
        } else if (low_since_ < 0) {
            low_since_ = now;
        } else if (now - low_since_ >= kDropSeconds) {
            state_ = State::kBattery;
            low_since_ = -1;
        }
    }
    return state_;
}

}  // namespace latiddo_battery_level
