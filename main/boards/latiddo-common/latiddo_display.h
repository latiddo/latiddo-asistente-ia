#ifndef LATIDDO_DISPLAY_H
#define LATIDDO_DISPLAY_H

#include <atomic>
#include <memory>
#include <string>

#include <esp_event.h>

#include "display/lcd_display.h"
#include "latiddo_focus.h"
#include "latiddo_game_ui.h"
#include "latiddo_info_ui.h"
#include "latiddo_infos.h"
#include "latiddo_menu_ui.h"

namespace latiddo_flight {
struct View;  // latiddo_flight.h (the travel mode's menu, ShowFlightMenu)
}
#include "latiddo_modes_ui.h"
#include "latiddo_ui.h"

// SpiLcdDisplay with the Latiddo boot, Wi-Fi setup and activation screens on top.
// Only overrides virtual Display methods, so the common code stays untouched.
class LatiddoDisplay : public SpiLcdDisplay {
public:
    LatiddoDisplay(esp_lcd_panel_io_handle_t panel_io, esp_lcd_panel_handle_t panel, int width,
                   int height, int offset_x, int offset_y, bool mirror_x, bool mirror_y,
                   bool swap_xy);

    virtual void SetupUI() override;
    virtual void SetStatus(const char* status) override;
    virtual void ShowNotification(const char* notification, int duration_ms = 3000) override;
    virtual void ShowNotification(const std::string& notification, int duration_ms = 3000) override;
    virtual void SetChatMessage(const char* role, const char* content) override;
    virtual bool SetEmotion(const char* emotion) override;
    virtual void SetTheme(Theme* theme) override;
    // The standard status bar, plus the battery number ("15 %") next to its icon below
    // latiddo_power::kNumberBelow (hidden while a notification is on the bar: they would touch)
    virtual void UpdateStatusBar(bool update_all = false) override;
    // A short confirmation («Volumen 60 %», «En 15 min te lo recuerdo», «+1 · 3/8», «Vale, hoy no»,
    // «Cargando 80 %»...): one line at the bottom, under the heart, where the Claude notices go.
    // Every ShowNotification on the standard UI comes here; only the Wi-Fi messages and the
    // version at start-up stay in the top bar. Any task.
    void ShowConfirmation(const std::string& text, int duration_ms = 2500);
    // Brightness by software (0.6.11, DIY only): a black layer over everything (LVGL's system
    // layer) whose opacity follows the brightness, for display modules whose backlight ignores the
    // PWM (only on / off). Any task: it only stores the level, the idle tick draws it. 100 (or never
    // called, as on the Waveshare): no layer at all.
    void SetSoftDim(uint8_t brightness) { soft_dim_.store(brightness > 100 ? 100 : brightness); }

private:
    void SoftDimTick();                     // display lock held (idle tick)
    std::atomic<uint8_t> soft_dim_{100};
    uint8_t soft_dim_shown_ = 100;
    lv_obj_t* dim_layer_ = nullptr;

    void ApplyLatiddoBars();  // Latiddo colours for the top bar, status text and bottom message
    // The top bar on one line: every status goes through SetBar (shortened by FitBar when it does
    // not fit), and so does every notification
    std::string FitBar(lv_obj_t* label, const std::string& text) const;
    void SetBar(const char* text);

    // Idle scenes (times in latiddo_idle.h). Every member below is only used with the display
    // (LVGL) lock held: the overrides take it and the LVGL timer callback runs with it.
    enum class Scene { kNone, kRun, kHum, kSearch, kSleep, kSleeping };
    static void IdleTimerCb(lv_timer_t* timer);
    static void GameTimerCb(lv_timer_t* timer);  // «Reflejos» on: GameTick every kGameTickMs
    void IdleTick();
    void Activity();                        // something happened: stop any scene, restart the count
    void TakeActivityNotice();              // latiddo_activity::Notify(), once back in standby
    bool ShowFace(const char* emotion);     // the base SetEmotion through «Dejar esta cara fija» (0.6.14)
    bool PlayScene(Scene scene);            // shows the scene GIF from its frame 0
    void EndScene(const char* emotion);     // shows `emotion` from its frame 0, no scene
    bool IdleAllowed() const;               // idle, standby, standard UI (else: activity)
    bool IdleHeld() const;                  // network trouble or a notification: no new scenes
    void WatchWifi();                       // Wi-Fi lost / back: the status bar only
    void WatchSilence();                    // silence mode on / off: the status bar only
    std::string BarText() const;            // standby bar: the Focus title, or StandbyBarText()

    // Focus mode (latiddo_focus): its face, its title in the top bar and a band at the bottom
    // (y >= kFocusBandY) with the countdown and a progress bar, shown while idle in standby with
    // the standard UI; a conversation or an alert hides them and they come back afterwards.
    void CreateFocusBand();
    bool FocusTick();                       // true while a Focus is on (no idle scenes, no sleep)
    bool FocusScreenFree() const;           // idle, standby, standard UI
    bool FocusOwnsBar(std::string* title) const;
    void ApplyFocusFace(const latiddo_focus::View& v);
    void UpdateFocusBand(const latiddo_focus::View& v);
    void HideFocus(bool still_active);      // !still_active: back to the normal standby screen

    // Info screens of the double press (latiddo_infos): drawn on top while one is on and the
    // screen is free (idle, standby, standard UI, no Focus); closed as soon as it is not.
    // True while one is on screen (no idle scenes, no sleep).
    bool InfoTick();
    // Builds the view of that page and draws it; clock_only: Inicio without the weather nor the
    // Claude line («En reposo, mostrar: Reloj», 0.6.14)
    void ShowInfoPage(latiddo_infos::Page page, bool clock_only);

    // Claude notices (latiddo_claude): "Claude te necesita" full screen (blinking, on the top
    // layer), the small dot while a notice waits for the screen, the winking face ("Listo") for
    // latiddo_claude_rules::kWinkMs, "Claude Code · trabajando" at the bottom of the face, the
    // usage notices in the top bar and the jump to the Claude screen. Runs first on every idle
    // tick, also during a conversation or the Focus (the dot). True while "Claude te necesita"
    // or the wink is on (no idle scenes).
    bool ClaudeTick();

    // A habit's notice and the celebration of its click (latiddo_habits), on LVGL's top layer,
    // only when the screen is free for it (idle, standby, standard UI, no Focus block, no Claude
    // notice, no timer / reminder alert, no flight screen). True while one is on (no scenes, no sleep).
    bool HabitTick();

    // «Reflejos» (latiddo_game, 0.6.8): the whole screen while it is on (LVGL's top layer). It starts
    // only when the screen is free and ends when it is needed. True while it is on (nothing else
    // over it, no scenes, no sleep).
    bool GameTick();
    // self.screen.draw (latiddo_draw, 0.6.31): the drawing over everything while it explains;
    // true while it is on screen
    bool DrawTick();

    // The calm flight mode (latiddo_flight): the calm face (descanso.gif; bloque_hecho.gif at the
    // landing), its band at the bottom, its full screens (a notice, the breathing) and the top
    // bar "10:30 · Modo vuelo". True while the flight mode is on (no idle scenes).
    bool FlightTick();
    void HideFlight();

    // «¿Cambiar de servidor?» (latiddo_server, 0.6.20): asked from the portal, over everything
    // (also «Reflejos», a notice, the travel menu: the portal refuses during the last two). True
    // while it is on (nothing else drawn, no scenes, no sleep).
    bool ServerTick();
    void ShowFlightMenu(const latiddo_flight::View& v);  // the travel mode's menu of boxes

    lv_timer_t* idle_timer_ = nullptr;
    Scene scene_ = Scene::kNone;
    Scene last_random_ = Scene::kNone;      // idle_run / idle_hum: never the same twice in a row
    uint32_t idle_since_ms_ = 0;            // last activity
    uint32_t next_random_ms_ = 0;           // next idle_run / idle_hum
    uint32_t scene_start_ms_ = 0;
    uint32_t notification_until_ms_ = 0;
    bool search_done_ = false;              // idle_search plays once per idle period
    bool status_standby_ = false;           // last status (not the clock) is STANDBY
    bool silence_shown_ = false;            // last silence state seen by WatchSilence
    std::string app_emotion_ = "neutral";   // last emotion set by the application
    // «Cara: …» of the portal (latiddo_face, 0.6.6): the face asked, on screen until then (0: none)
    uint32_t face_until_ms_ = 0;
    std::string portal_face_;               // that face (0.6.11: new eyes open it again)
    bool eyes_redraw_ = false;              // the eyes' colour changed: the standby face again

    lv_obj_t* focus_band_ = nullptr;
    lv_obj_t* focus_big_ = nullptr;         // "¿Descanso?"
    lv_obj_t* focus_chars_[5] = {};         // "14:59", one character per fixed-width label
    lv_obj_t* focus_track_ = nullptr;       // progress bar background
    lv_obj_t* focus_fill_ = nullptr;
    bool focus_shown_ = false;              // band, face and title on screen
    std::string focus_face_;                // Focus face on screen ("" after any other face)
    uint32_t focus_face_seq_ = 0;
    uint32_t focus_played_seq_ = 0;         // bloque_hecho.gif already played for this block
    std::string focus_text_;
    int focus_text_kind_ = -1;              // 0 countdown, 1 question (font)
    bool focus_cyan_ = false;
    int focus_fill_w_ = -1;

    lv_obj_t* battery_number_ = nullptr;    // "15 %", left of the battery icon (latiddo_power)
    std::string battery_number_text_;
    void ShowBatteryNumber(const std::string& text);  // "" hides it; display lock held
    // Dimmed on battery (latiddo_power::FaceStill): the face GIF paused, no scenes
    bool StillTick();
    bool gif_paused_ = false;

    LatiddoUi ui_;
    LatiddoInfoUi info_ui_;
    LatiddoClaudeUi claude_ui_;             // after info_ui_: the same order as the constructor
    LatiddoHabitUi habit_ui_;
    LatiddoFlightUi flight_ui_;
    LatiddoMenuUi flight_menu_;             // the travel mode's menu (0.6.3)
    LatiddoGameUi game_ui_;                 // «Reflejos» (0.6.8): after flight_menu_, as in the constructor
    uint32_t game_seq_ = 0;
    lv_timer_t* game_timer_ = nullptr;          // only while «Reflejos» is on (0.6.13)
    LatiddoServerUi server_ui_;             // «¿Cambiar de servidor?» (0.6.20): after game_ui_, as in the constructor
    bool flight_shown_ = false;             // the flight screen (band, face) is on
    bool flight_on_ = false;                // the flight mode was on at the last tick
    std::string flight_face_;               // the flight face on screen ("" after any other face)
    uint32_t flight_land_seq_ = 0;
    uint32_t claude_blink_ms_ = 0;          // "Claude te necesita": last change of brightness
    bool claude_bright_ = true;
    uint32_t claude_dot_ms_ = 0;            // the dot blinks too
    bool claude_dot_on_ = false;
    uint32_t wink_until_ms_ = 0;            // the winking face until then (0: none)
    bool face_notice_ = false;              // «Listo» or a bottom notice on the face (0.6.14)
    bool rest_claude_ = false;              // ... and it is the Claude screen (0.6.15: «trabajando»)
    bool rest_shown_ = false;               // the info screen on is the one of «En reposo, mostrar»
    // The confirmation at the bottom (ShowConfirmation), drawn by ConfirmTick: amber, the Claude
    // notices' line; over a band (Focus, flight) or the chat text it has a dark background, and
    // the chat bar is hidden under it. Not over a full screen: it waits there until its time ends.
    bool ConfirmTick();                     // true while it is on screen
    lv_obj_t* confirm_label_ = nullptr;
    std::string confirm_;                   // "" none
    std::string confirm_shown_text_;
    uint32_t confirm_until_ms_ = 0;
    bool confirm_shown_ = false;
    bool chat_hidden_ = false;              // the bottom chat bar hidden under it
    std::string claude_notice_;             // 80 % / 90 % at the bottom of the face...
    uint32_t claude_notice_until_ms_ = 0;   // ... until then
    bool activation_pending_ = false;  // ACTIVATION status seen, waiting for the code message
    bool last_status_error_ = false;   // boot: show the next system message as the error detail
    bool network_error_shown_ = false; // a connection error is on screen (see SetChatMessage)
    bool wifi_up_ = false;             // last Wi-Fi state seen by WatchWifi
    // The Alert / DismissAlert in progress is a connection change in standby (a background
    // error, or the dismiss when the MQTT link comes back): its SetEmotion and SetChatMessage
    // only change texts and are not activity. Set by SetStatus, used up by SetChatMessage.
    bool quiet_ = false;
    uint32_t quiet_since_ms_ = 0;

    // Wi-Fi setup screens (LatiddoUi::ShowWifi / ShowWifiStep2 / ShowWifiDone). The Wi-Fi and IP
    // events (default event loop, registered once) only raise flags; WifiSetupTick (LVGL timer)
    // changes the screen: a phone joins the setup network -> step 2, nobody left -> step 1, the
    // setup page's test works (WIFI_SETUP_EVENT) -> "¡Conectado!" with "Salgo de la
    // configuración en un momento..." until the IP; the
    // robot gets an IP from the chosen network -> "¡Conectado!" for kWifiDoneMs, then the boot
    // screen ("Conectando...") or, if already in standby, the standard UI.
    static void OnWifiSetupEvent(void* arg, esp_event_base_t base, int32_t id, void* data);
    void WifiSetupTick();
    std::atomic<bool> wifi_ap_changed_{false};
    std::atomic<bool> wifi_got_ip_{false};
    std::atomic<bool> wifi_test_ok_{false};  // WIFI_SETUP_TEST_OK: "¡Conectado!" until the IP
    bool wifi_events_on_ = false;
    uint32_t wifi_done_ms_ = 0;
    int wifi_phones_ = 0;                   // stations on the setup network (last count)
    uint32_t wifi_empty_since_ms_ = 0;      // last count taken
    std::string wifi_ssid_;

    // «No encuentro mi servidor» (LatiddoUi::ShowNoServer, 0.6.30): the OTA check at start-up
    // failed latiddo_server_rules::kNoServerAfter times in a row (latiddo_server::GetFailure).
    // Never over the Wi-Fi setup or the activation code, nor in the travel mode; it goes with a
    // good check (the boot screen, «Conectando...»), LOADING_PROTOCOL or the activation code.
    // The face: sleepy.gif stopped at half its frames, prepared from the first failure, copied
    // small (LatiddoUi::SetNoServerFace) and the GIF freed at once.
    void NoServerTick();
    void PrepareNoServerFace();
    std::unique_ptr<LvglGif> noserver_gif_;
    int noserver_frames_ = 0;
    bool noserver_gif_stopped_ = false;  // set by its frame callback: copy it, free it (the tick)
    uint32_t noserver_gif_since_ms_ = 0;  // not stopped in kNoServerFaceMs: the still heart
    bool noserver_face_ready_ = false;   // copied (or none to be had)
    std::string noserver_key_;    // what the screen shows (rebuilt when it changes)
    int noserver_retry_ = -1;     // the seconds shown
};

#endif  // LATIDDO_DISPLAY_H
