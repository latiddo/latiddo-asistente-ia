#ifndef LATIDDO_BATTERY_LEVEL_H
#define LATIDDO_BATTERY_LEVEL_H

#include <cstdint>

// Battery percentage of the Latiddo boards with a single-cell Li-ion / LiPo battery read on an
// ADC (latiddo-waveshare-154, latiddo-proto with LATIDDO_BATTERY): the voltage table and the
// smoothing, the same for every board. Plain C++ (no ESP-IDF), unit-tested on the PC
// (tests/battery_test.cc).
namespace latiddo_battery_level {

// Which voltage table (latiddo_battery_level.cc):
// - kGeneric: a usual single-cell LiPo curve (latiddo-proto with LATIDDO_BATTERY: no discharge
//   measured on it yet);
// - kWaveshare: measured on the Waveshare 1.54 (0.6.14): a full discharge on its own battery,
//   2 Dec 11:22 -> 3 Dec 03:52 (16.5 h, robot idle and dimmed), the percentage = the time it
//   still had left. Its battery keeps a third of the charge below 3.56 V as its ADC reads it, so
//   the generic table said 15 % with 8 h left.
enum class Curve { kGeneric, kWaveshare };

// Percentage for a battery voltage (millivolts) measured while the robot runs (Wi-Fi, screen and
// audio on: about 0.05 V below the voltage at rest). Linear between the points of the table in
// latiddo_battery_level.cc; 1 at the bottom (never 0, see Meter).
int Percent(int millivolts, Curve curve = Curve::kGeneric);

// The level to show, from one reading about every second (the status bar asks the board every
// second). A plain voltage jumps: the speaker pulls it down while it plays and the charger pushes
// it up. So:
// - the estimate is the HIGHEST reading of the last kWindow readings: a load only lowers the
//   voltage, so the highest one is the closest to the voltage at rest;
// - on battery the level shown never goes up (only down), on cable it never goes down and goes up
//   at most 1 point every kChargeStep readings (the charger's voltage says more than the charge);
// - the first kWarmup readings after start-up set it freely;
// - never 0: 1 means empty (upstream's "charge me" popup, with its sound, comes at 0 and would
//   ignore the silence mode; Latiddo has its own warnings, see latiddo_power).
//
// Boards that tell charging from a finished charge (the Waveshare, 0.6.14) use Update(mv, Power):
// while charging the charger pushes the voltage up 130-210 mV (0.6.13 battery log: 3576 mV on
// battery, 3788 mV five minutes after the cable went in), so the table would say 30-45 points
// too many. There:
// - charging: the target is the table at kChargeOffsetMv less, at most 99 (99 from kChargeTopMv,
//   the end of the fast charge); the level goes up towards it 1 point every kChargeStepPower
//   readings (the Waveshare's charge: 1.3-1.4 points a minute, 0.6.13 log) and never down; the warm-up takes that target, not the charger's voltage;
// - charge finished (the charger stopped with the cable in): 100;
// - on battery: as above, but for the first kBatteryHold readings after a change of source it
//   does not go down (a flicker of the charge pin, or the voltage settling after the charger);
// - Resume(level): the level kept from before a restart (RTC memory): no warm-up at all.
class Meter {
public:
    static constexpr int kWindow = 60;      // readings (about a minute)
    static constexpr int kWarmup = 10;      // readings after start-up
    static constexpr int kChargeStep = 60;  // readings per point up, on cable
    static constexpr int kChargeStepPower = 45;  // readings per point up while charging (Power)
    static constexpr int kChargeOffsetMv = 150;
    static constexpr int kChargeTopMv = 4140;
    static constexpr int kBatteryHold = 10;  // readings

    enum class Power { kBattery, kCharging, kFull };

    explicit Meter(Curve curve = Curve::kGeneric) : curve_(curve) {}

    // One reading: battery voltage (millivolts, <= 0 when it could not be read) and power source.
    // Returns the level to show, 1-100 (100 until a first good reading).
    int Update(int millivolts, bool on_cable);
    // The same with the charger's state (0.6.14, see above)
    int Update(int millivolts, Power power);
    // Start from a level kept from before a restart (1-100; anything else is ignored)
    void Resume(int level);

    int level() const { return shown_ < 0 ? 100 : shown_; }
    int millivolts() const { return estimate_; }  // the estimate (highest of the window), or -1

private:
    int Push(int millivolts);  // into the window; returns the highest
    void Restart();            // a new source: the window empties
    bool WarmingUp() const { return shown_ < 0 || (!resumed_ && readings_ <= kWarmup); }

    Curve curve_;
    int window_[kWindow] = {};
    int count_ = 0;     // readings in the window
    int next_ = 0;      // where the next one goes
    int readings_ = 0;  // good readings since start-up
    int shown_ = -1;
    int estimate_ = -1;
    int since_step_ = 0;  // readings since the last point up on cable
    bool on_cable_ = false;
    Power power_ = Power::kBattery;
    bool power_known_ = false;
    int hold_ = 0;  // readings on battery left before it may go down
    bool resumed_ = false;
};

// The low battery warnings ("Batería baja" at kLow %, "Conéctame al cargador" at kEmpty %):
// - each one once per discharge: again only after the level has been above kRearm % (charged);
// - never on cable, and not while the board's "on battery" is newer than kStableSeconds (the
//   charge pin of some boards flickers when the cable goes in, or with an empty battery);
// - not while the voltage rises (kRiseMv in the last kRiseSeconds): charging, whatever the pin
//   says;
// - started below kLow (or kEmpty): the warning once, kStableSeconds after start-up (long enough
//   to see the voltage rise of a battery that is already charging when the robot starts).
// Whether it beeps (silence, night) is the caller's business.
class LowAlerts {
public:
    enum class Alert { kNone, kLow, kEmpty };
    static constexpr int kLow = 15;
    static constexpr int kEmpty = 5;
    static constexpr int kRearm = 20;
    static constexpr int64_t kStableSeconds = 180;
    static constexpr int kRiseMv = 20;
    static constexpr int64_t kRiseSeconds = 300;

    // level 1-100, on_battery as the board says, mv the voltage estimate (<= 0 unknown), now in
    // seconds (monotonic). About once a second.
    Alert Update(int level, bool on_battery, int mv, int64_t now);
    bool rising() const { return rising_; }
    // A warning that could not be shown (the robot was busy): it may come again
    void Again(Alert a) {
        if (a == Alert::kLow) warned_low_ = false;
        if (a == Alert::kEmpty) warned_empty_ = false;
    }

private:
    static constexpr int kSamples = 6;  // one a minute: the last 5 minutes and the current one
    bool warned_low_ = false;
    bool warned_empty_ = false;
    int64_t battery_since_ = -1;
    int samples_[kSamples] = {};
    int sample_count_ = 0;
    int sample_next_ = 0;
    int64_t last_sample_ = -1000000;
    bool rising_ = false;
};

// Power source of a board whose only signal is the charger's "charging" pin
// (latiddo-waveshare-154: GPIO 3, low while charging; there is no pin for the cable itself).
// When the battery is full the charger stops and the pin goes off with the cable still in: on
// the pin alone the robot would think it runs on its battery (no "Latido", dimming, warnings).
// Source tells the three apart:
// - kCharging: the pin says charging;
// - kCableFull: the pin went off with the voltage of a full battery (>= kFullMv) that did not
//   fall from the one while charging (at most kUnplugDropMv: when the charge ends the current
//   was already almost zero, while pulling the cable out drops it at once); also at start-up,
//   with no history of the pin, a full battery's voltage counts as the cable;
// - kBattery: otherwise; from kCableFull when the voltage stays kDropMv below the highest seen
//   there (or below kFullMv - kDropMv) for kDropSeconds: a battery feeding the robot falls,
//   one on its charger does not.
class Source {
public:
    enum class State { kBattery, kCharging, kCableFull };
    static constexpr int kFullMv = 4080;
    static constexpr int kUnplugDropMv = 30;
    static constexpr int kDropMv = 50;
    static constexpr int64_t kDropSeconds = 30;

    // charging_pin as the board reads it, mv the battery voltage (<= 0 unknown), now in seconds
    // (monotonic). About once a second.
    State Update(bool charging_pin, int mv, int64_t now);
    State state() const { return state_; }
    bool on_battery() const { return state_ == State::kBattery; }
    bool charging() const { return state_ == State::kCharging; }
    bool full() const { return state_ == State::kCableFull; }

private:
    State state_ = State::kBattery;
    bool started_ = false;
    int charge_mv_ = 0;     // the last voltage while charging
    int max_mv_ = 0;        // the highest voltage in kCableFull
    int64_t low_since_ = -1;
};

}  // namespace latiddo_battery_level

#endif  // LATIDDO_BATTERY_LEVEL_H
