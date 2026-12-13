#ifndef LATIDDO_GAME_RULES_H
#define LATIDDO_GAME_RULES_H

#include <cstdint>

// «Reflejos» (0.6.8, what «Juega» starts): the rules, without ESP-IDF (tests/game_test.cc). The
// robot's part is latiddo_game.h (the record in NVS, the sounds, the requests); the screen is
// latiddo_game_ui.h. Since 0.6.13 a race start with five red lights (in place of «¡AHORA!»):
//
//   kStart  five lights off, «¿Tienes reflejos de piloto?», «<botón> para empezar»: a click starts
//   kLights the five red lights come on, one every kLightMs (a short beep each), «Atento…»; all
//           five on, a wait of kMinWaitMs..kMaxWaitMs at random, then
//   kGo     all out at once: the time runs from the moment the screen shows them out (Shown), up to
//           the press down of the robot's main button (taken when it is pressed, not at a redraw)
//   kResult «312 ms», «Récord: 280 ms» (a new one: «¡Récord!» and the happy face)
//   kEarly  pressed while the lights are on (or under kMinHumanMs after they went out, 100 ms as
//           in athletics since 0.6.13): «Salida en falso», the scared face, no time; why in Early
//   kSlow   no press kSlowMs after the lights went out
// On kResult / kEarly / kSlow a click (or a double click) starts again (the lights at once); the
// button held 1 s leaves (Exit). Untouched kIdleMs on the start screen or a result: it ends by
// itself. The button's bounce: a press down within kBounceMs of the last one counts for nothing,
// and a result takes no click before kResultLockMs (the bounce of the press that answered is
// never «otra»).
namespace latiddo_game_rules {

constexpr int kLights = 5;
constexpr int kLightMs = 1000;      // one more light every second; the first 1 s after the click
constexpr int kMinWaitMs = 500;     // all five on, then out after 0.5 .. 3 s
constexpr int kMaxWaitMs = 3000;
constexpr int kMinHumanMs = 100;    // faster than this is a guess, not a reflex (athletics' limit)
constexpr int kSlowMs = 5000;
constexpr int kIdleMs = 30000;
constexpr int kBounceMs = 150;
constexpr int kResultLockMs = 400;

enum class State { kOff, kStart, kLights, kGo, kResult, kEarly, kSlow };
// Why a false start: the lights still on (on screen), or a press under kMinHumanMs after they went out
enum class Early { kNone, kLightsOn, kTooSoon };

struct View {
    State state = State::kOff;
    int lights = 0;           // kLights: how many are on (0..5)
    int ms = -1;              // kResult: the reaction
    int best = 0;             // the record (0: none yet)
    bool record = false;      // kResult: a new record
    bool shown = false;       // kGo: the lights out are on screen
    Early early = Early::kNone;  // kEarly: why
    int early_ms = 0;         // kLightsOn: ms before the lights were due out (<= 0: due, not on screen yet);
                              // kTooSoon: ms after they went out on screen
    uint32_t seq = 0;         // changes with every new state and every new light (redraw)
};

class Game {
public:
    void SetBest(int ms) { view_.best = ms; }
    const View& view() const { return view_; }
    bool Active() const { return view_.state != State::kOff; }

    // «Juega»: the start screen
    void Open(int64_t now_us) {
        Set(State::kStart);
        last_us_ = now_us;
        swallow_click_ = false;
    }

    // A new round: the lights; `random` any 32-bit number (the wait comes from it)
    void Start(int64_t now_us, uint32_t random) {
        Set(State::kLights);
        start_us_ = now_us;
        wait_ms_ = WaitMs(random);
        out_at_us_ = now_us + static_cast<int64_t>(kLights) * kLightMs * 1000 + static_cast<int64_t>(wait_ms_) * 1000;
        last_us_ = now_us;
        press_us_ = now_us;  // a bounce of the click that started it is no false start
        swallow_click_ = false;
    }
    static int WaitMs(uint32_t random) {
        return kMinWaitMs + static_cast<int>(random % static_cast<uint32_t>(kMaxWaitMs - kMinWaitMs + 1));
    }
    int64_t out_at_us() const { return out_at_us_; }
    int64_t start_us() const { return start_us_; }   // the click that started the lights
    int wait_ms() const { return wait_ms_; }   // the round's wait with all five on

    // Every tick: one more light, the lights out (the screen must show them, then Shown), too
    // slow, a screen left alone. True when a light came on now (its beep)
    bool Tick(int64_t now_us) {
        if (view_.state == State::kLights) {
            if (now_us >= out_at_us_) {
                Set(State::kGo);
                return false;
            }
            int on = static_cast<int>((now_us - start_us_) / (kLightMs * 1000LL));
            if (on > kLights) {
                on = kLights;
            }
            if (on != view_.lights) {
                view_.lights = on;
                view_.seq++;
                return true;
            }
        } else if (view_.state == State::kGo && view_.shown && now_us - shown_us_ > kSlowMs * 1000LL) {
            Set(State::kSlow);
            last_us_ = now_us;
        } else if (Waits() && now_us - last_us_ > kIdleMs * 1000LL) {
            Exit();
        }
        return false;
    }
    // The screen shows the lights out now: the time runs from here
    void Shown(int64_t now_us) {
        if (view_.state == State::kGo && !view_.shown) {
            view_.shown = true;
            shown_us_ = now_us;
        }
    }

    // The main button pressed down at `now_us` (taken in the button's own callback): true when the
    // game took it
    bool PressDown(int64_t now_us) {
        if (!Active()) {
            return false;
        }
        if (now_us - press_us_ < kBounceMs * 1000LL) {
            return true;  // a bounce: nothing
        }
        press_us_ = now_us;
        if (view_.state == State::kLights || (view_.state == State::kGo && !view_.shown)) {
            Set(State::kEarly);
            view_.early = Early::kLightsOn;
            view_.early_ms = static_cast<int>((out_at_us_ - now_us) / 1000);
        } else if (view_.state == State::kGo) {
            const int ms = static_cast<int>((now_us - shown_us_) / 1000);
            if (ms < kMinHumanMs) {
                Set(State::kEarly);
                view_.early = Early::kTooSoon;
                view_.early_ms = ms;
            } else {
                const bool record = view_.best == 0 || ms < view_.best;
                Set(State::kResult);
                view_.ms = ms;
                view_.record = record;
                if (record) {
                    view_.best = ms;
                }
            }
        } else {
            return true;  // the start screen, a result: the click decides; the press down is the game's
        }
        last_us_ = now_us;
        swallow_click_ = true;
        return true;
    }

    // A click or a double click after its press down. True when the game took it: the start
    // screen and a result start the lights; nothing for the click of the press that answered,
    // nor within kResultLockMs of it
    bool Click(int64_t now_us, uint32_t random) {
        if (!Active()) {
            return false;
        }
        if (swallow_click_) {
            swallow_click_ = false;
            return true;
        }
        if (view_.state == State::kStart ||
            ((view_.state == State::kResult || view_.state == State::kEarly || view_.state == State::kSlow) &&
             now_us - last_us_ >= kResultLockMs * 1000LL)) {
            Start(now_us, random);
        }
        return true;
    }

    void Exit() { Set(State::kOff); }

private:
    bool Waits() const {
        return view_.state == State::kStart || view_.state == State::kResult || view_.state == State::kEarly ||
               view_.state == State::kSlow;
    }
    void Set(State s) {
        view_.state = s;
        view_.lights = 0;
        view_.ms = -1;
        view_.record = false;
        view_.shown = false;
        view_.early = Early::kNone;
        view_.early_ms = 0;
        view_.seq++;
    }

    View view_;
    int64_t start_us_ = 0;
    int64_t out_at_us_ = 0;
    int wait_ms_ = 0;
    int64_t shown_us_ = 0;
    int64_t last_us_ = 0;
    int64_t press_us_ = INT64_MIN / 2;
    bool swallow_click_ = false;
};

}  // namespace latiddo_game_rules

#endif  // LATIDDO_GAME_RULES_H
