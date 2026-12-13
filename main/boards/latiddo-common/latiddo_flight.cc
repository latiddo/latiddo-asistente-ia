#include "latiddo_flight.h"

#include <algorithm>
#include <atomic>
#include <ctime>
#include <mutex>
#include <vector>

#include <esp_log.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <wifi_manager.h>

#include "application.h"
#include "board.h"
#include "display.h"
#include "latiddo_activity.h"
#include "latiddo_claude.h"
#include "latiddo_clock.h"
#include "latiddo_focus.h"
#include "latiddo_infos.h"
#include "latiddo_power.h"
#include "latiddo_silence.h"
#include "settings.h"

#define TAG "LatiddoFlight"

namespace latiddo_flight {

namespace rules = latiddo_flight_rules;

namespace {

constexpr const char* kNvs = "latiddo_flight";
constexpr int64_t kUsPerS = 1000000;

std::mutex mu;  // everything below
Phase phase = Phase::kOff;
int duration_s = 0;                  // the countdown from the take-off
int ticket_min = kDefaultTicketMinutes;  // the flight's duration, as the portal / the buttons left it
bool approx = false;                 // resumed from a checkpoint without a clock: «≈ Faltan ...»
bool asking = false;                 // «¿Modo viaje?»
int64_t ask_until_us = 0;
Rhythm rhythm = Rhythm::k46;         // the portal's choice
int64_t takeoff_us = 0;              // esp_timer time of the take-off (may be before start-up)
int64_t takeoff_utc = 0;             // 0: no clock at the take-off
int64_t breath_since_us = 0;         // 0: no breathing
Rhythm breath_rhythm = Rhythm::k46;  // of this breathing
int anchor_step = -1;                // «Anclarme»: -1 off, 0..kAnchorSteps-1, kAnchorSteps the end
int anchor_left = 0;                 // things still to find in this step (5, 4... 1); 0.6.4
int64_t anchor_touch_us = 0;         // its last press (or its start)
int turb_step = -1;                  // «Turbulencia»: -1 off, 0..kTurbulenceSteps-1
int64_t turb_touch_us = 0;
// The take-off and the landing, step by step (0.6.4)
rules::Guide guide = rules::Guide::kTakeoff;
int guide_step = -1;                 // -1: none on screen
int64_t guide_step_us = 0;           // this step since then (its breaths)
int64_t guide_touch_us = 0;          // its last key (the take-off goes to the menu 10 min untouched)
bool landing_started = false;        // the landing guide was started (the question or the menu)
// 0.6.5b: the landing never starts by itself: «¿Empezamos el aterrizaje?» kLandingGuideSeconds before
// the end (with a soft beep); «Más tarde» asks again kLandingAskAgainSeconds later
bool landing_ask = false;
int64_t landing_ask_next_us = 0;     // not before then (0: when the time comes)
// 0.6.5b: the take-off / the landing left half way: the step to go on from («Seguir ...»), -1 none
int takeoff_resume = -1;
int landing_resume = -1;
// 0.6.5b: the main button's 1 s back closed a screen of its own (Respirar, Anclarme...): the same
// press's 3 s does not ask to leave
int64_t hold_closed_us = 0;
// The congratulation when the take-off / the landing ends (0.6.5)
int64_t celebrate_until_us = 0;      // 0: none
rules::Guide celebrate_kind = rules::Guide::kTakeoff;
int64_t extra_until_us = 0;          // «+10 min» on the band until then
std::string extra_text;
int64_t last_checkpoint_us = 0;
// The menu (0.6.3): the box chosen in the menu on screen; «Salir del modo viaje» asks first
bool confirm_exit = false;
bool choosing_rhythm = false;        // «Respirar»: the four rhythms (0.6.4)
rules::Menu nav_menu = rules::Menu::kAsk;   // the menu `nav` belongs to
latiddo_menu::Nav nav;
latiddo_menu::Nav main_nav;          // the main menu's, kept while asking to leave

std::atomic<bool> active_flag{false};
std::atomic<bool> busy_flag{false};
bool offline_boot = false;           // started in travel mode: the network never started
esp_timer_handle_t tick_timer = nullptr;
esp_timer_handle_t once_timer = nullptr;  // the Wi-Fi off after Prepare, the restart after leaving
enum class Later { kNone, kWifiOff, kRestart, kCheckWifi };
// Left the travel mode: the Wi-Fi retries by itself in the background, «Sin WiFi» in the top bar
// meanwhile (away from home, the usual: no network known). Only if a known network was seen (the
// station tried it: NetworkEvent::Connecting) and still no connection kReconnectMs later, one
// restart (esp-wifi-connect does not always come back after StopStation). Never more than one.
constexpr int kReconnectMs = 2 * 60 * 1000;
std::atomic<bool> known_seen{false};  // since leaving: the station tried a saved network
Later later = Later::kNone;

int64_t NowUs() {
    return esp_timer_get_time();
}

const char* PhaseName(Phase p) {
    switch (p) {
        case Phase::kReady: return "ready";
        case Phase::kFlying: return "flying";
        case Phase::kLanded: return "landed";
        default: return "off";
    }
}

int64_t ElapsedS(int64_t now_us) {  // mu held, flying or landed
    return (now_us - takeoff_us) / kUsPerS;
}

void Save(int64_t left_s = -1) {  // mu held
    Settings s(kNvs, true);
    s.SetInt("st", static_cast<int32_t>(phase));
    s.SetInt("dur", duration_s);
    s.SetInt("rh", static_cast<int32_t>(rhythm));
    s.SetInt("utc", static_cast<int32_t>(takeoff_utc));
    s.SetInt("tkt", ticket_min);
    s.SetInt("apx", approx ? 1 : 0);
    if (left_s >= 0) {
        s.SetInt("left", static_cast<int32_t>(left_s));
    }
}

bool ScreenOn() {  // mu held: one of the travel mode's own full screens
    return breath_since_us != 0 || anchor_step >= 0 || turb_step >= 0 || guide_step >= 0 || celebrate_until_us != 0;
}

void UpdateFlags() {  // mu held
    active_flag = phase != Phase::kOff;
    busy_flag = ScreenOn() || asking;
}

void Rearm() {  // mu held
    const bool want = phase != Phase::kOff || asking;
    const bool running = esp_timer_is_active(tick_timer);
    if (want && !running) {
        esp_timer_start_periodic(tick_timer, kUsPerS);
    } else if (!want && running) {
        esp_timer_stop(tick_timer);
    }
}

void Wake(const char* why) {
    latiddo_activity::Notify(why);  // wakes the dimmed screen at once
    latiddo_power::WakeUp();
}

void WifiOff() {
    if (!Active()) {
        return;
    }
    ESP_LOGI(TAG, "Travel mode: Wi-Fi off");
    WifiManager::GetInstance().StopStation();
}

void RunLater(Later what, int ms);

void OnceTimer(void*) {
    Application::GetInstance().Schedule([]() {
        if (later == Later::kWifiOff) {
            later = Later::kNone;
            WifiOff();
        } else if (later == Later::kRestart) {
            ESP_LOGI(TAG, "Travel mode left after a start-up without network: restarting to connect");
            esp_restart();
        } else if (later == Later::kCheckWifi) {
            later = Later::kNone;
            if (Active()) {
                return;  // back in travel mode meanwhile
            }
            if (WifiManager::GetInstance().IsConnected()) {
                ESP_LOGI(TAG, "Travel mode left: Wi-Fi back");
                return;
            }
            if (!known_seen.load()) {
                // no saved network around (away from home): no restart, the station keeps trying
                ESP_LOGI(TAG, "Travel mode left: no known Wi-Fi around; working without network, retrying");
                return;
            }
            // a saved network is there but the station does not get in: the only restart
            ESP_LOGW(TAG, "Travel mode left: a known Wi-Fi but no connection after %d s: one restart",
                     kReconnectMs / 1000);
            esp_restart();
        }
    });
}

void RunLater(Later what, int ms) {
    later = what;
    esp_timer_stop(once_timer);
    esp_timer_start_once(once_timer, static_cast<uint64_t>(ms) * 1000);
}

// The wake word off while in travel mode (no network: a conversation could not start).
// Application task.
void ManageAudio() {
    auto& app = Application::GetInstance();
    if (app.GetDeviceState() != kDeviceStateIdle) {
        return;
    }
    auto& audio = app.GetAudioService();
    if (audio.IsWakeWordRunning()) {
        audio.EnableWakeWordDetection(false);
        ESP_LOGI(TAG, "Travel mode: «Latido» not heard");
    }
}

// The take-off / the landing off the screen before its end: «Seguir ...» from this step (mu held)
void LeaveGuide() {
    if (guide_step < 0) {
        return;
    }
    (guide == rules::Guide::kTakeoff ? takeoff_resume : landing_resume) = guide_step;
    guide_step = -1;
}

void CloseScreens() {  // mu held
    breath_since_us = 0;
    anchor_step = -1;
    turb_step = -1;
    LeaveGuide();
    celebrate_until_us = 0;
}

rules::Resume ResumeNow() {  // mu held
    return rules::Resume{takeoff_resume >= 0, landing_resume >= 0};
}

void SyncNav();  // the menu (below)

// The take-off / the landing ended: the congratulation, its soft beep (also in the travel mode,
// never in the user's silence mode) (mu held)
void Celebrate(rules::Guide g, int64_t now) {
    celebrate_kind = g;
    celebrate_until_us = now + static_cast<int64_t>(rules::kCelebrateSeconds) * kUsPerS;
    if (!latiddo_silence::Active()) {
        latiddo_claude::Play(latiddo_claude::Sound::kBeep);
    }
}

// The take-off / the landing from `step` (0: its start; «Seguir ...»: where it was left). The landing
// ends what was left of the take-off (mu held)
void StartGuide(rules::Guide g, int64_t now, int step = 0) {
    CloseScreens();
    guide = g;
    guide_step = step;
    guide_step_us = now;
    guide_touch_us = now;
    if (g == rules::Guide::kLanding) {
        landing_started = true;
        landing_ask = false;
        takeoff_resume = -1;
        landing_resume = -1;
    } else {
        takeoff_resume = -1;
    }
}

// The step's breaths: since kGuideBreathDelaySeconds into the step, for kGuideBreaths breaths of the
// rhythm chosen; -1 outside them, else ms into them (mu held)
int64_t GuideBreathMs(int64_t now) {
    if (guide_step < 0 || !rules::GuideAt(guide, guide_step).breathe) {
        return -1;
    }
    const int64_t ms = (now - guide_step_us) / 1000 - static_cast<int64_t>(rules::kGuideBreathDelaySeconds) * 1000;
    const int64_t total = static_cast<int64_t>(rules::kGuideBreaths) * rules::CycleSeconds(rhythm) * 1000;
    return ms >= 0 && ms < total ? ms : -1;
}

void TakeOff(int64_t now, const char* how) {  // mu held, phase kReady
    phase = Phase::kFlying;
    duration_s = rules::AirSeconds(ticket_min);
    approx = false;
    takeoff_us = now;
    takeoff_utc = latiddo_clock::IsValid() ? static_cast<int64_t>(time(nullptr)) : 0;
    landing_started = false;
    landing_ask = false;
    landing_ask_next_us = 0;
    landing_resume = -1;
    StartGuide(rules::Guide::kTakeoff, now);  // the countdown starts with its first step
    last_checkpoint_us = now;
    Save(duration_s);
    ESP_LOGI(TAG, "Take-off (%s): countdown of %d min, the take-off step by step", how, duration_s / 60);
}

// The landing guide's last step accepted: «En tierra», after its congratulation; the countdown at 0
// with the landing not started (0.6.5b): «En tierra», no congratulation (mu held)
void Land(int64_t now, bool celebrate = true) {
    ESP_LOGI(TAG, "Landed: «En tierra»%s", celebrate ? "" : " (the countdown at 0, the landing not started)");
    phase = Phase::kLanded;
    CloseScreens();
    takeoff_resume = -1;
    landing_resume = -1;
    landing_ask = false;
    if (celebrate) {
        Celebrate(rules::Guide::kLanding, now);
    }
    Save(0);
}

void Tick() {
    bool wake = false;
    const char* why = nullptr;
    {
        std::lock_guard<std::mutex> lock(mu);
        const int64_t now = NowUs();
        if (asking && now >= ask_until_us) {
            ESP_LOGI(TAG, "«¿Activar?» untouched: cancelled");
            asking = false;
            UpdateFlags();
        }
        if (phase == Phase::kOff) {
            Rearm();
            return;
        }
        if (breath_since_us != 0 && now - breath_since_us >= static_cast<int64_t>(rules::kBreathSeconds) * kUsPerS) {
            ESP_LOGI(TAG, "Breathing over");
            breath_since_us = 0;
        }
        if (guide_step >= 0 && guide == rules::Guide::kTakeoff &&
            now - guide_touch_us >= static_cast<int64_t>(rules::kTakeoffIdleSeconds) * kUsPerS) {
            ESP_LOGI(TAG, "Take-off untouched for 10 min: the flight's menu («Seguir despegue»)");
            LeaveGuide();
        }
        if (celebrate_until_us != 0 && now >= celebrate_until_us) {
            celebrate_until_us = 0;  // the menu
        }
        if (extra_until_us != 0 && now >= extra_until_us) {
            extra_until_us = 0;
            extra_text.clear();
        }
        if (anchor_step >= 0) {
            const bool end = anchor_step >= rules::kAnchorSteps;
            const int64_t limit = static_cast<int64_t>(end ? rules::kAnchorEndSeconds : rules::kAnchorIdleSeconds) * kUsPerS;
            if (now - anchor_touch_us >= limit) {
                ESP_LOGI(TAG, "«Anclarme» over (%s)", end ? "the end shown" : "no press for 2 min");
                anchor_step = -1;
            }
        }
        if (turb_step >= 0 && now - turb_touch_us >= static_cast<int64_t>(rules::kAnchorIdleSeconds) * kUsPerS) {
            ESP_LOGI(TAG, "«Turbulencia» over (no press for 2 min)");
            turb_step = -1;
        }
        if (phase == Phase::kFlying) {
            const int64_t elapsed = ElapsedS(now);
            // 0.6.5b: the landing never starts by itself. kLandingGuideSeconds before the end (the
            // take-off done or not; after a screen of its own, but over the take-off's steps): a soft
            // beep and «¿Empezamos el aterrizaje?»; «Más tarde» asks again kLandingAskAgainSeconds
            // later. At 0 with the landing not started: «En tierra». With it on, nothing jumps (a
            // delay is possible): «Aterrizando» meanwhile.
            const bool takeoff_steps = guide_step >= 0 && guide == rules::Guide::kTakeoff;
            if (!landing_started && duration_s - elapsed <= 0 && guide_step < 0) {
                Land(now, false);
                wake = true;
                why = "trip landed";
            } else if (!landing_started && !landing_ask && duration_s - elapsed <= rules::kLandingGuideSeconds &&
                       now >= landing_ask_next_us && (!ScreenOn() || takeoff_steps) && !confirm_exit) {
                ESP_LOGI(TAG, "%lld min left: «¿Empezamos el aterrizaje?»",
                         static_cast<long long>((duration_s - elapsed) / 60));
                if (!choosing_rhythm) {
                    SyncNav();
                    main_nav = nav;
                }
                choosing_rhythm = false;
                landing_ask = true;
                SyncNav();
                if (!latiddo_silence::Active()) {
                    latiddo_claude::Play(latiddo_claude::Sound::kBeep);
                }
                wake = true;
                why = "trip landing?";
            }
            if (now - last_checkpoint_us >= static_cast<int64_t>(kCheckpointSeconds) * kUsPerS) {
                last_checkpoint_us = now;
                Save(duration_s > elapsed ? duration_s - elapsed : 0);
            }
        }
        UpdateFlags();
    }
    if (wake) {
        Wake(why);
    } else if (Busy()) {
        latiddo_power::WakeUp();  // never dimmed under its own screens
    }
    ManageAudio();
}

void StartTimers() {
    if (tick_timer != nullptr) {
        return;
    }
    esp_timer_create_args_t args = {};
    args.callback = [](void*) { Application::GetInstance().Schedule([]() { Tick(); }); };
    args.dispatch_method = ESP_TIMER_TASK;
    args.name = "latiddo_flight";
    args.skip_unhandled_events = true;
    ESP_ERROR_CHECK(esp_timer_create(&args, &tick_timer));
    esp_timer_create_args_t once = {};
    once.callback = OnceTimer;
    once.dispatch_method = ESP_TIMER_TASK;
    once.name = "latiddo_flight1";
    ESP_ERROR_CHECK(esp_timer_create(&once, &once_timer));
}

// ---------------------------------------------------------------- the menu (mu held)

// The menu for this moment: «¿Activar?» (the 5 clicks), before the take-off, in flight, landed, or
// asking to leave
rules::Menu CurrentMenu() {
    if (asking) {
        return rules::Menu::kAsk;
    }
    if (confirm_exit) {
        return rules::Menu::kConfirmExit;
    }
    if (landing_ask) {
        return rules::Menu::kLandingAsk;
    }
    if (choosing_rhythm) {
        return rules::Menu::kRhythm;
    }
    return phase == Phase::kFlying ? rules::Menu::kFlying
         : phase == Phase::kLanded ? rules::Menu::kLanded
                                   : rules::Menu::kReady;
}

// `nav` belongs to the menu on screen; another menu starts at its first box («No» when leaving)
void SyncNav() {
    const rules::Menu m = CurrentMenu();
    if (m != nav_menu) {
        nav_menu = m;
        nav = latiddo_menu::Nav{rules::MenuStart(m), 0};
    }
    latiddo_menu::Fit(&nav, static_cast<int>(rules::MenuItems(m, ResumeNow()).size()));
}

// What the chosen box does. Returns what happened (for the log); `later` gets the work that must run
// in the application task without mu (the travel mode on, leaving it, ±10 min)
enum class After { kNone, kPrepare, kExit, kPlus, kMinus };
const char* AcceptBox(int64_t now, After* later) {
    const std::vector<rules::Item> items = rules::MenuItems(CurrentMenu(), ResumeNow());
    if (nav.selected < 0 || nav.selected >= static_cast<int>(items.size())) {
        return "no box";
    }
    switch (items[nav.selected]) {
        case rules::Item::kActivate:
            *later = After::kPrepare;
            return "«Activar»";
        case rules::Item::kCancel:
            asking = false;
            return "«Cancelar»";
        case rules::Item::kPlus10:
            *later = After::kPlus;
            return "«+10 min»";
        case rules::Item::kMinus10:
            *later = After::kMinus;
            return "«-10 min»";
        case rules::Item::kBreathe:
            // the four rhythms, the last one used chosen
            main_nav = nav;
            choosing_rhythm = true;
            nav_menu = rules::Menu::kRhythm;
            nav = latiddo_menu::Nav{rules::RhythmBox(rhythm), 0};
            SyncNav();
            return "«Respirar»: the rhythms";
        case rules::Item::kRhythm46:
        case rules::Item::kRhythm55:
        case rules::Item::kRhythmBox:
        case rules::Item::kRhythm478: {
            // kept: the same setting as the portal's (Ajustes → Viaje)
            rhythm = rules::ItemRhythm(items[nav.selected]);
            Settings st(kNvs, true);
            st.SetInt("rh", static_cast<int32_t>(rhythm));
            choosing_rhythm = false;
            nav_menu = CurrentMenu();
            nav = main_nav;
            SyncNav();
            breath_since_us = now;
            breath_rhythm = rhythm;
            return "a rhythm: the breathing";
        }
        case rules::Item::kAnchor:
            anchor_step = 0;
            anchor_left = rules::Anchor(0).count;
            anchor_touch_us = now;
            return "«Anclarme»";
        case rules::Item::kTurbulence:
            turb_step = 0;
            turb_touch_us = now;
            return "«Turbulencia»";
        case rules::Item::kTakeOff:
            if (phase == Phase::kReady) {
                TakeOff(now, "menu");
            }
            return "«Despegamos»";
        case rules::Item::kLanding:
            StartGuide(rules::Guide::kLanding, now);
            return "«Aterrizaje»";
        case rules::Item::kResumeTakeoff:
            StartGuide(rules::Guide::kTakeoff, now, takeoff_resume);
            return "«Seguir despegue»";
        case rules::Item::kResumeLanding:
            StartGuide(rules::Guide::kLanding, now, landing_resume);
            return "«Seguir aterrizaje»";
        case rules::Item::kStartLanding:
            nav_menu = rules::Menu::kFlying;
            nav = main_nav;
            StartGuide(rules::Guide::kLanding, now);  // over the take-off's steps too: they end
            return "«¿Empezamos el aterrizaje?»: «Empezar»";
        case rules::Item::kLater:
            landing_ask = false;
            landing_ask_next_us = now + static_cast<int64_t>(rules::kLandingAskAgainSeconds) * kUsPerS;
            nav_menu = CurrentMenu();
            nav = main_nav;
            SyncNav();
            return "«¿Empezamos el aterrizaje?»: «Más tarde» (again in 10 min)";
        case rules::Item::kExit:
            main_nav = nav;
            confirm_exit = true;
            SyncNav();
            return "«Salir del modo viaje»: Sí / No";
        case rules::Item::kYes:
            confirm_exit = false;
            *later = After::kExit;
            return "«Sí, salir»";
        case rules::Item::kNo:
            confirm_exit = false;
            nav_menu = CurrentMenu();
            nav = main_nav;
            SyncNav();
            return "«No»";
    }
    return "?";
}

// A key on one of the travel mode's own screens: the take-off screen, a notice and «Ya estás en
// tierra» close with any key; «Anclarme» and «Turbulencia» go on with up / down and close with accept
// or back; the breathing closes with accept or back. False: no screen on (the menu takes the key).
bool ScreenKey(latiddo_menu::Key key, latiddo_menu::Keys keys, int64_t now, const char** what) {
    using latiddo_menu::Key;
    const bool leave = key == Key::kAccept || key == Key::kBack;
    if (guide_step >= 0) {
        // the take-off / the landing. Volume keys: accept (PWR / ●) goes on, up (VOL- / ▲) the
        // step before, down nothing. One button (0.6.12, as PWR): the click (down) goes on, the
        // double click (accept) the step before. Up or the double click on the first step:
        // nothing. Back (not the main button held: that asks to leave, 0.6.5b) the step before,
        // on the first to the menu («Seguir ...» there)
        guide_touch_us = now;
        const bool one = keys == latiddo_menu::Keys::kOneButton;
        const Key next = one ? Key::kDown : Key::kAccept;
        const Key before = one ? Key::kAccept : Key::kUp;
        if (key == next) {
            if (guide_step + 1 < rules::GuideSteps(guide)) {
                guide_step++;
                guide_step_us = now;
                *what = "guide: next step";
            } else if (guide == rules::Guide::kLanding) {
                Land(now);
                *what = "landing: the end, its congratulation, «En tierra»";
            } else {
                guide_step = -1;
                takeoff_resume = -1;
                Celebrate(rules::Guide::kTakeoff, now);
                *what = "take-off: the end, its congratulation, the flight's menu";
            }
        } else if (key == Key::kBack || (key == before && guide_step > 0)) {
            if (guide_step > 0) {
                guide_step--;
                guide_step_us = now;
                *what = "guide: the step before";
            } else {
                LeaveGuide();
                *what = "guide: back to the menu («Seguir ...» there)";
            }
        } else {
            *what = "guide: nothing (the step before on the first step, or down with the volume keys)";
        }
    } else if (anchor_step >= 0) {
        // each accept (PWR; the one button's click goes down) is one thing found: the big number
        // counts down; at 0 the next step with its own count; back leaves at any moment
        anchor_touch_us = now;
        if (key == Key::kBack || anchor_step >= rules::kAnchorSteps) {
            anchor_step = -1;
            *what = "«Anclarme» closed";
        } else if (key == Key::kUp) {
            *what = "«Anclarme»: up does nothing";
        } else if (--anchor_left > 0) {
            *what = "«Anclarme»: one less";
        } else {
            anchor_step++;
            if (anchor_step < rules::kAnchorSteps) {
                anchor_left = rules::Anchor(anchor_step).count;
                *what = "«Anclarme»: next step";
            } else {
                *what = "«Anclarme»: the end";
            }
        }
    } else if (celebrate_until_us != 0) {
        celebrate_until_us = 0;
        *what = "congratulation closed";
    } else if (turb_step >= 0) {
        // as the steps: accept goes on, back leaves; up / down (the one button's click) nothing
        turb_touch_us = now;
        if (key == Key::kBack) {
            turb_step = -1;
            *what = "«Turbulencia» closed";
        } else if (key != Key::kAccept) {
            *what = "«Turbulencia»: up / down do nothing";
        } else if (turb_step + 1 >= rules::kTurbulenceSteps) {
            turb_step = -1;
            breath_since_us = now;
            breath_rhythm = Rhythm::k46;
            *what = "«Turbulencia»: breathing Tranquila 4·6";
        } else {
            turb_step++;
            *what = "«Turbulencia»: next screen";
        }
    } else if (breath_since_us != 0) {
        if (leave) {
            breath_since_us = 0;
            *what = "breathing left";
        } else {
            *what = "breathing: up / down do nothing";
        }
    } else {
        return false;
    }
    return true;
}

// Application task: PLUS (+10 min) or a double PLUS (-10 min). Asking or before the take-off: the
// flight's duration; flying: the countdown (never under 1 min left); landed: +10 starts it again.
void AddMinutes(int delta) {
    {
        std::lock_guard<std::mutex> lock(mu);
        const int64_t now = NowUs();
        const int step = delta * rules::kExtraMinutes;
        if (asking || phase == Phase::kReady) {
            const int before = ticket_min;
            ticket_min = std::clamp(ticket_min + step, rules::kMinMinutes, rules::kMaxMinutes);
            if (ticket_min == before) {
                return;
            }
            if (phase == Phase::kReady) {
                duration_s = rules::AirSeconds(ticket_min);
                Save(duration_s);
            }
            ESP_LOGI(TAG, "%s: the flight %d min", delta > 0 ? "PLUS" : "Double PLUS", ticket_min);
        } else {
            const int64_t elapsed = ElapsedS(now);
            if (phase == Phase::kFlying) {
                duration_s = std::max<int>(duration_s + step * 60, static_cast<int>(elapsed) + 60);
            } else {
                return;
            }
            if (duration_s - elapsed > rules::kLandingGuideSeconds) {
                landing_started = false;  // a delay: «¿Empezamos el aterrizaje?» again later
                landing_ask = false;
                landing_ask_next_us = 0;
            }
            Save(duration_s - elapsed);
            ESP_LOGI(TAG, "%s: %+d min, %lld min left", delta > 0 ? "PLUS" : "Double PLUS", step,
                     static_cast<long long>((duration_s - elapsed + 59) / 60));
        }
        extra_text = std::string(delta > 0 ? "+" : "-") + std::to_string(rules::kExtraMinutes) + " min";
        extra_until_us = now + static_cast<int64_t>(kExtraShowMs) * 1000;
        UpdateFlags();
    }
    Wake("trip duration");
}

// Application task: «¿Modo viaje?» answered yes
void ConfirmAsk() {
    int minutes;
    Rhythm r;
    {
        std::lock_guard<std::mutex> lock(mu);
        if (!asking) {
            return;
        }
        asking = false;
        minutes = ticket_min;
        r = rhythm;
        UpdateFlags();
    }
    ESP_LOGI(TAG, "«Activar»: %d min", minutes);
    (void)Prepare(minutes, r);
}

void Exit(const char* why) {
    bool restart = false;
    {
        std::lock_guard<std::mutex> lock(mu);
        if (phase == Phase::kOff) {
            return;
        }
        ESP_LOGI(TAG, "Travel mode off (%s) in phase %s", why, PhaseName(phase));
        phase = Phase::kOff;
        confirm_exit = false;
        choosing_rhythm = false;
        landing_ask = false;
        CloseScreens();
        takeoff_resume = -1;
        landing_resume = -1;
        extra_until_us = 0;
        takeoff_utc = 0;
        approx = false;
        Save(0);
        UpdateFlags();
        Rearm();
        restart = offline_boot;
    }
    latiddo_activity::Notify("trip off");
    auto display = Board::GetInstance().GetDisplay();
    auto& app = Application::GetInstance();
    if (restart) {
        display->ShowNotification("Modo viaje quitado · reiniciando...", 3000);
        RunLater(Later::kRestart, 2000);
        return;
    }
    display->ShowNotification("Modo viaje quitado · conectando...", 3000);
    if (app.GetDeviceState() == kDeviceStateIdle) {
        app.GetAudioService().EnableWakeWordDetection(true);  // latiddo_power may switch it off again
    }
    known_seen = false;
    WifiManager::GetInstance().StartStation();
    RunLater(Later::kCheckWifi, kReconnectMs);  // a known network but no connection by then: one restart
}

}  // namespace

void Init() {
    StartTimers();
    std::lock_guard<std::mutex> lock(mu);
    Settings s(kNvs, false);
    const int st = s.GetInt("st", 0);
    const int rh = s.GetInt("rh", 0);
    rhythm = static_cast<Rhythm>(rh >= 0 && rh < rules::kRhythms ? rh : 0);
    const int tkt = s.GetInt("tkt", kDefaultTicketMinutes);
    ticket_min = tkt >= rules::kMinMinutes && tkt <= rules::kMaxMinutes ? tkt : kDefaultTicketMinutes;
    if (st <= static_cast<int>(Phase::kOff) || st > static_cast<int>(Phase::kLanded)) {
        return;
    }
    phase = static_cast<Phase>(st);
    duration_s = s.GetInt("dur", 0);
    if (duration_s <= 0) {
        phase = Phase::kOff;
        return;
    }
    if (phase == Phase::kFlying) {
        takeoff_utc = s.GetInt("utc", 0);
        approx = s.GetInt("apx", 0) != 0;
        int64_t elapsed;
        if (takeoff_utc > 0 && latiddo_clock::IsValid()) {
            elapsed = static_cast<int64_t>(time(nullptr)) - takeoff_utc;  // the clock survived: exact
        } else {
            // the clock was lost (a power cut): from the last checkpoint, the time off is lost
            elapsed = duration_s - s.GetInt("left", duration_s);
            approx = true;
            takeoff_utc = 0;
        }
        if (elapsed < 0) {
            elapsed = 0;
        }
        const int64_t now = NowUs();
        takeoff_us = now - elapsed * kUsPerS;
        last_checkpoint_us = now;
        // the landing comes by itself if it is time (kLandingGuideSeconds before the end); at 0 the
        // countdown says «Aterrizando» until the landing guide's last step
        Save(duration_s > elapsed ? duration_s - elapsed : 0);
        ESP_LOGI(TAG, "Travel mode after a restart: flying, %lld of %d s done", static_cast<long long>(elapsed),
                 duration_s);
    } else {
        ESP_LOGI(TAG, "Travel mode after a restart: %s", PhaseName(phase));
    }
    UpdateFlags();
    Rearm();
}

bool OfflineBoot() {
    if (!Active()) {
        return false;
    }
    offline_boot = true;
    ESP_LOGI(TAG, "Start-up in travel mode: no network; standby without it");
    // Starting -> Activating -> Idle (the only way to standby the state machine allows); the
    // protocol is never created, the wake word stays off and the click never starts a conversation
    Application::GetInstance().Schedule([]() {
        auto& app = Application::GetInstance();
        app.SetDeviceState(kDeviceStateActivating);
        app.SetDeviceState(kDeviceStateIdle);
        ManageAudio();
    });
    return true;
}

View GetView() {
    View v;
    std::lock_guard<std::mutex> lock(mu);
    const int64_t now = NowUs();
    v.phase = phase;
    v.duration_s = duration_s;
    if (phase == Phase::kFlying) {
        const int64_t elapsed_us = now - takeoff_us;
        v.left_s = duration_s - elapsed_us / kUsPerS;
        if (v.left_s < 0) {
            v.left_s = 0;
        }
        v.progress = duration_s > 0 ? static_cast<int>(elapsed_us / 1000 / duration_s) : 0;
        v.progress = v.progress < 0 ? 0 : v.progress > 1000 ? 1000 : v.progress;
    } else if (phase == Phase::kLanded) {
        v.progress = 1000;
    }
    v.extra = extra_until_us != 0;
    v.extra_text = extra_text;
    v.approx = approx;
    v.asking = asking;
    v.ticket_min = ticket_min;
    if (breath_since_us != 0) {
        v.breathing = true;
        v.rhythm = breath_rhythm;
        v.breath_ms = (now - breath_since_us) / 1000;
    }
    v.anchor = anchor_step;
    v.anchor_left = anchor_left;
    v.turbulence = turb_step;
    if (guide_step >= 0) {
        // the take-off / the landing: its step, or its breaths (the breathing screen)
        const int64_t breath_ms = GuideBreathMs(now);
        if (breath_ms >= 0) {
            v.breathing = true;
            v.rhythm = rhythm;
            v.breath_ms = breath_ms;
            v.breath_total_s = rules::kGuideBreaths * rules::CycleSeconds(rhythm);
            v.breath_step = true;
        } else {
            v.guide = true;
            v.guide_kind = guide;
            v.guide_step = guide_step;
        }
        v.countdown = rules::MenuStatus(rules::Menu::kFlying, ticket_min, v.left_s);
    }
    if (celebrate_until_us != 0) {
        v.celebrate = true;
        v.celebrate_kind = celebrate_kind;
    }
    if (confirm_exit || landing_ask) {
        // «¿Salir?» / «¿Empezamos el aterrizaje?» over any screen of its own (which stays underneath)
        v.breathing = false;
        v.anchor = -1;
        v.turbulence = -1;
        v.guide = false;
        v.celebrate = false;
    }
    // the menu, when no screen of its own is on (or asking to leave)
    v.menu = (asking || phase != Phase::kOff) && (!ScreenOn() || confirm_exit || landing_ask);
    if (v.menu) {
        SyncNav();
        v.menu_kind = CurrentMenu();
        v.status = rules::MenuStatus(v.menu_kind, ticket_min, v.left_s);
        for (rules::Item item : rules::MenuItems(v.menu_kind, ResumeNow())) {
            v.items.push_back(rules::ItemText(item, ticket_min));
        }
        v.nav = nav;
    }
    return v;
}

bool Active() {
    return active_flag.load();
}

bool Busy() {
    return busy_flag.load();
}

Rhythm GetRhythm() {
    std::lock_guard<std::mutex> lock(mu);
    return rhythm;
}

ToolResult Prepare(int minutes, Rhythm r) {
    if (minutes < rules::kMinMinutes || minutes > rules::kMaxMinutes) {
        return std::unexpected("La duración del vuelo tiene que ir de " + std::to_string(rules::kMinMinutes) +
                               " min a " + std::to_string(rules::kMaxMinutes / 60) + " h");
    }
    if (latiddo_focus::Active()) {
        (void)latiddo_focus::Off();
    }
    latiddo_claude::Forget();  // no Claude notice from before (nothing can come without Wi-Fi)
    latiddo_infos::Close();
    {
        std::lock_guard<std::mutex> lock(mu);
        phase = Phase::kReady;
        ticket_min = minutes;
        duration_s = rules::AirSeconds(minutes);
        rhythm = r;
        takeoff_utc = 0;
        approx = false;
        asking = false;
        CloseScreens();
        extra_until_us = 0;
        landing_started = false;
        landing_ask = false;
        landing_ask_next_us = 0;
        takeoff_resume = -1;
        landing_resume = -1;
        Save(duration_s);
        UpdateFlags();
        Rearm();
    }
    ESP_LOGI(TAG, "Travel mode on: ticket %d min (countdown %d min), breathing %s; Wi-Fi off in %d ms", minutes,
             rules::AirSeconds(minutes) / 60, rules::RhythmName(r), kWifiOffDelayMs);
    latiddo_activity::Notify("trip prepared");
    RunLater(Later::kWifiOff, kWifiOffDelayMs);
    return "Modo viaje activado: vuelo de " + rules::DurationText(minutes) + ". Latiddo apaga el WiFi en unos segundos.";
}

void SetRhythm(Rhythm r) {
    std::lock_guard<std::mutex> lock(mu);
    rhythm = r;
    Settings st(kNvs, true);
    st.SetInt("rh", static_cast<int32_t>(r));
    ESP_LOGI(TAG, "Breathing rhythm: %s", rules::RhythmName(r));
}

bool InGuide() {
    std::lock_guard<std::mutex> lock(mu);
    return guide_step >= 0;
}

bool TakesKeys() {
    std::lock_guard<std::mutex> lock(mu);
    return phase != Phase::kOff || asking;
}

bool HandleKey(latiddo_menu::Key key, latiddo_menu::Keys keys) {
    using latiddo_menu::Key;
    const char* what = nullptr;
    After later = After::kNone;
    bool wake = false;
    {
        std::lock_guard<std::mutex> lock(mu);
        if (phase == Phase::kOff && !asking) {
            return false;
        }
        const int64_t now = NowUs();
        if (asking) {
            ask_until_us = now + static_cast<int64_t>(kAskSeconds) * kUsPerS;  // still deciding
        }
        if (!asking && !confirm_exit && !landing_ask && ScreenKey(key, keys, now, &what)) {
            // a screen of its own took it
        } else {
            SyncNav();
            const int count = static_cast<int>(rules::MenuItems(CurrentMenu(), ResumeNow()).size());
            switch (key) {
                case Key::kUp:
                    what = latiddo_menu::Move(&nav, count, -1, false) ? "up" : "up: the top";
                    break;
                case Key::kDown:
                    what = latiddo_menu::Move(&nav, count, 1, latiddo_menu::Wraps(key, keys)) ? "down" : "down: the end";
                    break;
                case Key::kAccept:
                    what = AcceptBox(now, &later);
                    break;
                case Key::kBack:
                    if (confirm_exit || choosing_rhythm) {
                        what = confirm_exit ? "back: «¿Salir?» closed" : "back: the rhythms closed";
                        confirm_exit = false;
                        choosing_rhythm = false;
                        nav_menu = CurrentMenu();
                        nav = main_nav;
                    } else if (asking) {
                        asking = false;
                        what = "back: «¿Activar?» cancelled";
                    } else if (landing_ask) {
                        landing_ask = false;  // as «Más tarde»
                        landing_ask_next_us =
                            now + static_cast<int64_t>(rules::kLandingAskAgainSeconds) * kUsPerS;
                        nav_menu = CurrentMenu();
                        nav = main_nav;
                        what = "back: «¿Empezamos el aterrizaje?» later";
                    } else {
                        what = "back: nothing open";  // never leaves the travel mode
                    }
                    break;
            }
            SyncNav();
        }
        wake = true;
        UpdateFlags();
        Rearm();
    }
    ESP_LOGI(TAG, "Key %d: %s", static_cast<int>(key), what);
    switch (later) {
        case After::kPrepare:
            Application::GetInstance().Schedule([]() { ConfirmAsk(); });
            break;
        case After::kExit:
            Application::GetInstance().Schedule([]() { Exit("menu"); });
            break;
        case After::kPlus:
            Application::GetInstance().Schedule([]() { AddMinutes(1); });
            break;
        case After::kMinus:
            Application::GetInstance().Schedule([]() { AddMinutes(-1); });
            break;
        case After::kNone:
            break;
    }
    if (wake) {
        Wake("trip key");
    }
    return true;
}

bool HandleFiveClicks() {
    {
        std::lock_guard<std::mutex> lock(mu);
        if (phase != Phase::kOff) {
            return true;  // already in travel mode
        }
        if (!asking) {
            ticket_min = kDefaultTicketMinutes;  // always 2 h to start with (+10 / -10 in the menu)
            ESP_LOGI(TAG, "5 clicks: «¿Activar?» (%d min)", ticket_min);
            confirm_exit = false;
        }
        asking = true;
        ask_until_us = NowUs() + static_cast<int64_t>(kAskSeconds) * kUsPerS;
        SyncNav();
        UpdateFlags();
        Rearm();
    }
    Wake("trip question");
    return true;
}

// «¿Salir del modo viaje?» with «No» chosen, over what is on screen (which stays) (mu held)
void AskExit() {
    if (!choosing_rhythm) {
        SyncNav();
        main_nav = nav;
    }
    choosing_rhythm = false;
    confirm_exit = true;
    SyncNav();
    UpdateFlags();
}

void HandleHoldBack(latiddo_menu::Keys keys) {
    // 0.6.5b: in the take-off / the landing the main button held asks to leave at once (back there
    // left the steps at 1 s, before the 3 s); elsewhere back: on Respirar, Anclarme, Turbulencia,
    // the rhythms or a congratulation only back to the menu (that press's 3 s asks nothing)
    bool asked = false;
    {
        std::lock_guard<std::mutex> lock(mu);
        if (phase == Phase::kOff && !asking) {
            return;
        }
        if (!asking && !confirm_exit && !landing_ask && guide_step >= 0) {
            AskExit();
            asked = true;
            ESP_LOGI(TAG, "1 s press in the %s: «¿Salir del modo viaje?»",
                     guide == rules::Guide::kTakeoff ? "take-off" : "landing");
        } else {
            hold_closed_us = !asking && !confirm_exit && !landing_ask && (ScreenOn() || choosing_rhythm) ? NowUs() : 0;
        }
    }
    if (asked) {
        Wake("trip leave?");
        return;
    }
    HandleKey(latiddo_menu::Key::kBack, keys);
}

void HandleHold() {
    // 0.6.5: never at once (a 1 s press to go back, held on, left the travel mode by mistake): it
    // asks «¿Salir del modo viaje?» with «No» chosen, over what is on screen (which stays)
    {
        std::lock_guard<std::mutex> lock(mu);
        if (phase == Phase::kOff || confirm_exit) {
            return;
        }
        if (hold_closed_us != 0 && NowUs() - hold_closed_us < 2500 * 1000) {
            hold_closed_us = 0;
            ESP_LOGI(TAG, "3 s press: its 1 s closed a screen; nothing more");
            return;
        }
        AskExit();
    }
    ESP_LOGI(TAG, "3 s press: «¿Salir del modo viaje?»");
    Wake("trip leave?");
}

NetworkEventCallback WithFlight(NetworkEventCallback callback) {
    return [callback = std::move(callback)](NetworkEvent event, const std::string& data) {
        if (event == NetworkEvent::Connecting && !data.empty()) {
            known_seen = true;  // the station found a saved network and tries it
        }
        if (callback) {
            callback(event, data);
        }
    };
}

}  // namespace latiddo_flight
