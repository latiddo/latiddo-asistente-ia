#include "latiddo_game.h"

#include <atomic>
#include <mutex>
#include <vector>

#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>

#include "application.h"
#include "assets/lang_config.h"
#include "board.h"
#include "latiddo_activity.h"
#include "latiddo_power.h"
#include "latiddo_silence.h"
#include "latiddo_tones.h"
#include "settings.h"

#define TAG "LatiddoGame"

namespace latiddo_game {

namespace {

namespace rules = latiddo_game_rules;
using rules::State;

constexpr const char* kNvs = "latiddo_game";
// The record of the race start (0.6.13); "best" was the old «¡AHORA!» game's, measured otherwise,
// and is erased at the first load
constexpr const char* kBestKey = "race_best";

std::mutex mu;
rules::Game game;
bool best_loaded = false;
std::atomic<int64_t> request_us{0};
std::atomic<int64_t> held_out_us{0};
std::atomic<bool> active{false};

int64_t Now() {
    return esp_timer_get_time();
}

void LoadBestLocked() {
    if (best_loaded) {
        return;
    }
    Settings s(kNvs, true);
    if (s.GetInt("best", -1) != -1) {
        ESP_LOGI(TAG, "Reflejos: the old game's record (%d ms) erased", static_cast<int>(s.GetInt("best", 0)));
        s.EraseKey("best");
    }
    game.SetBest(s.GetInt(kBestKey, 0));
    best_loaded = true;
}

void Sound(const std::string_view& ogg) {
    if (latiddo_silence::Active()) {
        return;
    }
    Application::GetInstance().Schedule([ogg]() { Application::GetInstance().PlaySound(ogg); });
}

// Each red light: a short tone of its own (0.6.13, the tones of the Claude notices), at the robot's
// volume; none in silence mode
void LightBeep(int light) {
    if (latiddo_silence::Active()) {
        return;
    }
    Application::GetInstance().Schedule([light]() {
        auto& app = Application::GetInstance();
        const int rate = Board::GetInstance().GetAudioCodec()->output_sample_rate();
        ESP_LOGI(TAG, "Reflejos: light %d beep", light);
        app.GetAudioService().PlayPcm(latiddo_tones::Make(latiddo_tones::Tone::kLight, rate));
    });
}

// The lights start: the speaker on now, so the first light's beep, 1 s later, is on time. A
// moment of silence does it: PlayPcm wakes the output first (its 800 ms warm-up when it was off)
void WakeSpeaker() {
    if (latiddo_silence::Active()) {
        return;
    }
    Application::GetInstance().Schedule([]() {
        const int rate = Board::GetInstance().GetAudioCodec()->output_sample_rate();
        Application::GetInstance().GetAudioService().PlayPcm(std::vector<int16_t>(static_cast<size_t>(rate) / 20, 0));
    });
}

// After a press or a click: a new record saved, the sounds of the new state
void After(State before, const rules::View& v) {
    active = v.state != State::kOff;
    if (v.state == State::kResult && before != State::kResult) {
        ESP_LOGI(TAG, "Reflejos: %d ms (record %d)%s, wait %d ms", v.ms, v.best, v.record ? ", a new record" : "",
                 game.wait_ms());
        if (v.record) {
            Settings s(kNvs, true);
            s.SetInt(kBestKey, v.ms);
            Sound(Lang::Sounds::OGG_SUCCESS);
        }
    } else if (v.state == State::kEarly && before != State::kEarly) {
        if (v.early == rules::Early::kTooSoon) {
            ESP_LOGI(TAG, "Reflejos: false start: %d ms after the lights out (under %d), wait %d ms", v.early_ms,
                     rules::kMinHumanMs, game.wait_ms());
        } else if (v.early_ms > 0) {
            ESP_LOGI(TAG, "Reflejos: false start: the lights on, %d ms before they were due out, wait %d ms",
                     v.early_ms, game.wait_ms());
        } else {
            ESP_LOGI(TAG, "Reflejos: false start: the lights due out %d ms before, not on screen yet, wait %d ms",
                     -v.early_ms, game.wait_ms());
        }
    } else if (v.state == State::kLights && before != State::kLights) {
        ESP_LOGI(TAG, "Reflejos: the lights, out %d ms after the fifth (at random)", game.wait_ms());
        WakeSpeaker();
    } else if (v.state == State::kGo && before != State::kGo) {
        ESP_LOGI(TAG, "Reflejos: lights out due");
    }
}

}  // namespace

void Request() {
    request_us = Now();
    ESP_LOGI(TAG, "Reflejos asked: it starts when the screen is free");
}

bool Active() {
    return active.load();
}

bool PressDown() {
    const int64_t at = Now();  // the moment of the press (the button's callback), before anything else
    std::lock_guard<std::mutex> lock(mu);
    const State before = game.view().state;
    const bool taken = game.PressDown(at);
    After(before, game.view());
    return taken;
}

bool Click() {
    std::lock_guard<std::mutex> lock(mu);
    const State before = game.view().state;
    const bool taken = game.Click(Now(), esp_random());
    After(before, game.view());
    return taken;
}

bool HoldBack() {
    std::lock_guard<std::mutex> lock(mu);
    if (!game.Active()) {
        return false;
    }
    game.Exit();
    active = false;
    held_out_us = Now();
    ESP_LOGI(TAG, "Reflejos: left (held)");
    return true;
}

bool BlocksPowerOff() {
    return active.load() || Now() - held_out_us.load() < static_cast<int64_t>(kNoPowerOffMs) * 1000;
}

rules::View Tick(bool free) {
    std::lock_guard<std::mutex> lock(mu);
    const int64_t now = Now();
    if (!game.Active()) {
        const int64_t asked = request_us.load();
        if (asked != 0 && now - asked > static_cast<int64_t>(kRequestMs) * 1000) {
            request_us = 0;
            ESP_LOGI(TAG, "Reflejos asked too long ago: dropped");
        } else if (asked != 0 && free) {
            request_us = 0;
            LoadBestLocked();
            const State before = game.view().state;
            game.Open(now);
            ESP_LOGI(TAG, "Reflejos starts (record %d ms)", game.view().best);
            latiddo_power::WakeUp();
            latiddo_activity::Notify("Reflejos");
            After(before, game.view());
        }
        return game.view();
    }
    if (!free) {
        ESP_LOGI(TAG, "Reflejos: the screen is needed, the game ends");
        game.Exit();
        active = false;
        return game.view();
    }
    const State before = game.view().state;
    if (game.Tick(now)) {
        // the screen's time (the beep's: «beep»), and how late after its own second (0.6.13)
        ESP_LOGI(TAG, "Reflejos: light %d on, %d ms after its time", game.view().lights,
                 static_cast<int>((now - game.start_us() - game.view().lights * 1000000LL) / 1000));
        LightBeep(game.view().lights);
    }
    if (game.view().state != before) {
        After(before, game.view());
    }
    return game.view();
}

void Shown() {
    std::lock_guard<std::mutex> lock(mu);
    const int64_t now = Now();
    game.Shown(now);  // the lights out: no sound (the cue is the lights)
    ESP_LOGI(TAG, "Reflejos: lights out on screen, %d ms after due", static_cast<int>((now - game.out_at_us()) / 1000));
}

int Best() {
    std::lock_guard<std::mutex> lock(mu);
    LoadBestLocked();
    return game.view().best;
}

}  // namespace latiddo_game
