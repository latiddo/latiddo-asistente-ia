#include "latiddo_buttons.h"

#include <atomic>
#include <cstdint>
#include <string>

#include <esp_log.h>
#include <esp_timer.h>

#include "application.h"
#include "assets/lang_config.h"
#include "audio_codec.h"
#include "board.h"
#include "display.h"
#include "latiddo_activity.h"
#include "latiddo_alarms.h"
#include "latiddo_claude.h"
#include "latiddo_draw.h"
#include "latiddo_flight.h"
#include "latiddo_game.h"
#include "latiddo_habits.h"
#include "latiddo_focus.h"
#include "latiddo_infos.h"
#include "latiddo_menu.h"
#include "latiddo_power.h"
#include "latiddo_reminders.h"
#include "latiddo_server.h"
#include "latiddo_silence.h"

#define TAG "LatiddoButtons"

namespace latiddo_buttons {

namespace {

std::atomic<int64_t> waking_press_us{0};  // the last press down that found the screen dimmed
std::atomic<bool> plus_on_notice{false};  // the last PLUS press was a habit notice's «En 15 min»
std::atomic<bool> minus_taken{false};     // the last Vol- press went to the travel mode's menu

// The click belongs to a press down that woke the screen (taken once)
bool TakeWakingPress() {
    const int64_t at = waking_press_us.exchange(0);
    return at != 0 && esp_timer_get_time() - at < static_cast<int64_t>(kWakeClickMs) * 1000;
}

// The board's keys for the menus of boxes (latiddo_menu): VOL+ / VOL- / main, or one button (0.6.8:
// set by the board, latiddo-proto with its volume keys too)
latiddo_menu::Keys Keys() {
    return latiddo_menu::BoardKeys();
}

// A key of the travel mode's menu; false when the travel mode (or «¿Activar?») is not on
bool MenuKey(latiddo_menu::Key key, int times = 1) {
    if (!latiddo_flight::TakesKeys()) {
        return false;
    }
    for (int i = 0; i < times; i++) {
        latiddo_flight::HandleKey(key, Keys());
    }
    return true;
}

}  // namespace

void MainPressDown(const char* who) {
    if (latiddo_game::PressDown()) {
        waking_press_us = 0;  // «Reflejos»: the press down is the answer (0.6.8)
        latiddo_activity::Notify(who);
        return;
    }
    waking_press_us = latiddo_power::Dimmed() ? esp_timer_get_time() : 0;
    latiddo_activity::Notify(who);  // wakes the dimmed screen now
}

void DoubleClick() {
    waking_press_us = 0;  // a double press always does its own thing
    if (latiddo_alarms::HandleStop("double press")) {
        return;  // an alarm ringing (or snoozed): stopped (0.6.27), before everything
    }
    if (latiddo_server::HandleDoubleClick()) {
        return;  // «¿Cambiar de servidor?»: no (0.6.20)
    }
    if (latiddo_server::HandleRetryClick()) {
        return;  // «No encuentro mi servidor»: as a click, never the info screens (0.6.30)
    }
    if (latiddo_game::Click()) {
        return;  // «Reflejos»: as a click
    }
    if (MenuKey(latiddo_menu::Key::kAccept)) {
        return;  // travel mode: accept (both boards)
    }
    if (latiddo_habits::HandleDoubleClick()) {
        return;  // a habit notice: «En 15 min»; a habit's countdown: stopped
    }
    if (latiddo_focus::HandleDoubleClick()) {
        return;
    }
    // the screen after the one on view, also from the standby screen of «En reposo, mostrar» (0.6.17:
    // before, always Inicio, and on a page back to the face: from «Tiempo» it seemed to do nothing)
    latiddo_infos::Step();
}

void MainHold() {
    waking_press_us = 0;
    if (latiddo_flight::Active()) {
        ESP_LOGI(TAG, "3 s press: leaving the flight mode");
        latiddo_flight::HandleHold();
    }
}

void MainHoldBack() {
    waking_press_us = 0;
    if (latiddo_game::HoldBack()) {
        return;  // «Reflejos»: held 1 s, out
    }
    // 1 s: back in the travel mode's menu (in the take-off / the landing «¿Salir?»); nothing outside it
    if (latiddo_flight::TakesKeys()) {
        latiddo_flight::HandleHoldBack(Keys());
    }
}

// Several clicks in the travel mode: on the one-button board, that many boxes down (the button
// component reports a series of 3, 4 or 5 clicks once, at its end, never as single clicks)
static bool MenuClicks(int clicks) {
    if (!latiddo_flight::TakesKeys()) {
        return false;
    }
    if (Keys() == latiddo_menu::Keys::kOneButton) {
        // in the take-off / the landing a click goes on (0.6.12): a series one step only, never several
        MenuKey(latiddo_menu::Key::kDown, latiddo_flight::InGuide() ? 1 : clicks);
    }
    return true;  // the power button's clicks do nothing else in the travel mode
}

bool TripleClick() {
    waking_press_us = 0;
    if (latiddo_alarms::HandleStop("three clicks")) {
        return true;  // an alarm: stopped, never the Wi-Fi setup (0.6.27)
    }
    if (latiddo_game::Active()) {
        return true;  // «Reflejos»: never the Wi-Fi setup
    }
    if (MenuClicks(3)) {
        return true;  // never the Wi-Fi setup in travel mode
    }
    // «Hoy no» on a habit's notice; true also when the notice went during the series
    return latiddo_habits::HandleTripleClick();
}

void QuadClick() {
    waking_press_us = 0;
    MenuClicks(4);
}

void FiveClicks() {
    waking_press_us = 0;
    if (latiddo_game::Active()) {
        return;
    }
    if (MenuClicks(5)) {
        return;
    }
    latiddo_flight::HandleFiveClicks();  // «¿Activar?» the travel mode
}

void PlusPressDown() {
    latiddo_activity::Notify("Vol+");
    plus_on_notice = false;
    if (latiddo_alarms::HandleSnoozeKey()) {
        plus_on_notice = true;  // an alarm ringing: «5 min más» (0.6.27), and no volume to the maximum
        return;
    }
    if (MenuKey(latiddo_menu::Key::kDown)) {
        return;  // the travel mode's menu: down, at once (VOL+ is the right one of the three, 0.6.5)
    }
    plus_on_notice = latiddo_habits::HandleSnoozeKey();  // a habit's notice: «En 15 min»
    if (!plus_on_notice) {
        Volume(kVolumeStep);  // at once, not at the end of the click series
    }
}

void MinusPressDown() {
    latiddo_activity::Notify("Vol-");
    if (latiddo_alarms::HandleStop("VOL-")) {
        minus_taken = true;  // an alarm, also in the travel mode: stopped at once; its click does nothing more
        return;
    }
    minus_taken = MenuKey(latiddo_menu::Key::kUp);  // the travel mode's menu: up, at once (VOL- is the left one)
}

void MinusClick() {
    if (minus_taken.exchange(false)) {
        return;  // its press already went to the menu
    }
    if (latiddo_alarms::HandleStop("VOL-")) {
        return;  // an alarm: stopped (0.6.27)
    }
    if (latiddo_habits::HandleSkipKey()) {
        return;  // a habit's notice: «Hoy no»
    }
    Volume(-kVolumeStep);
}

bool PlusMaxAllowed() {
    return !plus_on_notice && !latiddo_flight::TakesKeys();
}

bool PowerOffAllowed() {
    if (latiddo_alarms::HandleStop("long press")) {
        ESP_LOGI(TAG, "Long press: the alarm stopped, no power off");
        return false;  // 0.6.27
    }
    if (latiddo_game::BlocksPowerOff()) {
        ESP_LOGI(TAG, "Long press: no power off in «Reflejos» (held 1 s leaves it)");
        return false;
    }
    if (latiddo_flight::Active()) {
        ESP_LOGI(TAG, "Long press: no power off in flight mode (a 3 s press leaves it)");
        return false;
    }
    return true;
}

void MainClick() {
    if (latiddo_alarms::HandleClick()) {
        waking_press_us = 0;
        return;  // an alarm ringing: again in 5 min; «sin parar» on screen: dismissed (0.6.27)
    }
    if (TakeWakingPress()) {
        ESP_LOGI(TAG, "Click on the dimmed screen: only woke it up");
        return;
    }
    if (latiddo_server::HandleClick()) {
        return;  // «¿Cambiar de servidor?»: yes, saved and restarting (0.6.20); before everything
    }
    if (latiddo_server::HandleRetryClick()) {
        return;  // the check at start-up fails: retry now, at most one every 10 s (0.6.30)
    }
    if (latiddo_draw::HandleClick()) {
        return;  // a drawing on screen (0.6.31): the click only takes it away, it does not cut or listen
    }
    if (latiddo_game::Click()) {
        return;  // «Reflejos»: «Otra» on a result, else the click of the press that answered
    }
    if (latiddo_claude::HandleButton()) {
        return;  // the click took "Claude te necesita" away
    }
    if (latiddo_reminders::HandleButton()) {
        return;  // the click dismissed a timer/reminder alert (reminder seen)
    }
    // the travel mode's menu: the power button accepts, the one button goes down; never a conversation
    if (MenuKey(Keys() == latiddo_menu::Keys::kVolume ? latiddo_menu::Key::kAccept : latiddo_menu::Key::kDown)) {
        return;
    }
    if (latiddo_habits::HandleButton()) {
        return;  // the habit notice: done, with its celebration
    }
    if (latiddo_infos::IsOpen()) {
        latiddo_infos::Click();  // on an info screen: the next one (the list: its next page), never a conversation
        return;
    }
    if (latiddo_focus::HandleButton()) {
        return;  // the click accepted "¿Descanso?" / "¿Otro bloque?" (Focus mode)
    }
    Application::GetInstance().ToggleChatState();
}

bool Quiet() {
    if (latiddo_reminders::HandleButton()) {
        return true;
    }
    auto& app = Application::GetInstance();
    const DeviceState state = app.GetDeviceState();
    if (state == kDeviceStateSpeaking || state == kDeviceStateListening) {
        app.ToggleChatState();  // what a click does while talking: stop
        return true;
    }
    return false;
}

int Volume(int delta) {
    return SetVolume(Board::GetInstance().GetAudioCodec()->output_volume() + delta);
}

int SetVolume(int value) {
    auto codec = Board::GetInstance().GetAudioCodec();
    int volume = value;
    if (volume > 100) {
        volume = 100;
    }
    if (volume < 0) {
        volume = 0;
    }
    codec->SetOutputVolume(volume);
    Board::GetInstance().GetDisplay()->ShowNotification(
        Lang::Strings::VOLUME + std::to_string(volume) + " %", kVolumeNoticeMs);
    return volume;
}

void Silence(bool on, int minutes) {
    if (minutes <= 0) {
        minutes = latiddo_silence::kDefaultMinutes;
    }
    if (minutes > latiddo_silence::kMaxMinutes) {
        minutes = latiddo_silence::kMaxMinutes;
    }
    if (on) {
        latiddo_silence::Set(minutes);
    } else {
        latiddo_silence::Off();
    }
    Board::GetInstance().GetDisplay()->ShowNotification(
        on ? "Modo silencio: " + std::to_string(minutes) + " min"
           : std::string("Modo silencio quitado"));
}

}  // namespace latiddo_buttons
