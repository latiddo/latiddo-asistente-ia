#ifndef LATIDDO_MODES_UI_H
#define LATIDDO_MODES_UI_H

// The screens of the habits' notices (latiddo_habits) and of the calm flight mode (latiddo_flight),
// 240x240, black. Plain LVGL and plain C++ only (no ESP-IDF): the same code renders the previews
// on the PC (tools/ui-preview/modes_screens.cc). All calls with the LVGL lock held; a call with
// the same content as on screen does nothing, so they can be called on every tick.

#include <cstdint>
#include <string>

#include <lvgl.h>

#include "latiddo_flight_rules.h"
#include "latiddo_info_ui.h"
#include "latiddo_menu.h"

LV_IMAGE_DECLARE(latiddo_plane_22);  // latiddo_flight_icons.c (tools/gen_flight_icons.py)
LV_IMAGE_DECLARE(latiddo_plane_40);
LV_IMAGE_DECLARE(latiddo_approx_16);  // "≈": the fonts have no U+2248
LV_IMAGE_DECLARE(latiddo_heart);     // latiddo_heart.c, 132x132

// A habit's notice, the celebrations and a duration's countdown, over everything (LVGL's top layer).
// Latiddo's amber for the habits, a lighter amber for the streak.
class LatiddoHabitUi {
public:
    explicit LatiddoHabitUi(const LatiddoInfoFonts& fonts) : fonts_(fonts) {}
    // The notice: a ring (with "3/8" for an amount), "Hábito · 21:00" («Hábito · 18:08 · pospuesto»
    // after «En 15 min»), the name, and the keys: what a click does ("Un clic: hecho", "Un clic: +1",
    // "Un clic: empezar 20 min") and "Doble: 15 min · 3 clics: hoy no"; with the volume keys
    // (latiddo-waveshare-154) "PWR: hecho" and "VOL+: 15 min · VOL-: hoy no"
    struct Notice {
        std::string name;
        std::string time;
        bool snoozed = false;         // back after «En 15 min»
        int kind = 0;                 // 0 yes / no, 1 an amount, 2 a duration
        std::string progress;         // "3/8"
        std::string goal;             // "8 vasos", "20 min"
        bool vol_keys = false;        // the board has VOL+ / VOL- (latiddo-waveshare-154)
    };
    void ShowAlert(lv_obj_t* layer, const Notice& n, uint32_t seq);
    // A click: the ring fills, a check and a burst of dots, the name and the headline («¡Hecho!»,
    // «+1 · 4/8»). The day complete (all_done): the Latiddo heart with the burst, «¡Todo hecho hoy!»
    // and the streak.
    void ShowCelebration(lv_obj_t* layer, const std::string& name, const std::string& headline, bool all_done,
                         int streak, uint32_t seq);
    // A duration's countdown: the name, a ring that fills as the time goes, "14:32", "Doble: parar"
    void ShowTimer(lv_obj_t* layer, const std::string& name, int left_s, int total_s);
    void Hide();
    bool shown() const { return root_ != nullptr; }

    static constexpr uint32_t kHabit = LatiddoInfoUi::kHabit;    // Latiddo's amber
    static constexpr uint32_t kStreak = LatiddoInfoUi::kStreak;  // a lighter amber
    static constexpr uint32_t kDim = LatiddoInfoUi::kHabitDim;

private:
    lv_obj_t* Begin(lv_obj_t* layer, uint32_t bg = 0x000000);
    lv_obj_t* Ring(int32_t cy, int32_t d, int32_t width, int value);
    void Burst(int32_t cx, int32_t cy, int32_t r0, int32_t r1);

    LatiddoInfoFonts fonts_;
    lv_obj_t* root_ = nullptr;
    int kind_ = 0;  // 1 notice, 2 celebration, 3 countdown
    uint32_t seq_ = 0;
    // the countdown, updated in place
    std::string timer_name_;
    lv_obj_t* timer_arc_ = nullptr;
    lv_obj_t* timer_text_ = nullptr;
    int timer_left_ = -1;
};

// «Modo viaje» (the calm flight mode): its band at the bottom of the face (like the Focus band) and
// its full screens: the take-off, a notice "Es normal oír...", the guided breathing, «Anclarme»,
// «Turbulencia»
class LatiddoFlightUi {
public:
    explicit LatiddoFlightUi(const LatiddoInfoFonts& fonts) : fonts_(fonts) {}
    // The hints at the bottom of its screens say the board's keys (as the menu's bar):
    // «PWR: cerrar» / «Clic: cerrar», «VOL: siguiente · PWR: salir» / «Clic: siguiente · Mantén: salir»
    void SetKeys(latiddo_menu::Keys keys) { keys_ = keys; }
    enum class Hint { kClose, kNext, kBack, kBreathe, kCount, kGuide };
    std::string HintText(Hint hint) const;

    struct Band {
        std::string main;     // "Faltan 1 h 20 min", "Modo viaje", "+10 min"
        std::string sub;      // one or two lines ("\n"): "Clic: respirar · Doble: anclarme\n.."
        int progress = -1;    // 0..1000 of the flight, -1 no bar
        bool approx = false;  // «≈» before the main text (a countdown resumed without a clock)
        bool operator==(const Band&) const = default;
    };
    // y >= kBandY on `parent` (the active screen), on top
    void ShowBand(lv_obj_t* parent, const Band& b);
    void HideBand();

    // Full screen: «¿Modo viaje?», the flight's duration, "PLUS: +10 min" / "Doble PLUS: -10 min" and
    // "Clic: sí · Doble: no"
    void ShowAsk(lv_obj_t* parent, const std::string& duration);
    void HideAsk();
    // Full screen at the take-off: «Al despegar es normal oír...» and its noises, "Clic: cerrar"
    // The take-off / the landing step by step (0.6.4): at the top the plane and the countdown
    // («Faltan 2 h 05», «Aterrizando»), the steps as dots, the step's text, its button («Listo»,
    // «Lo noto»...) in amber and the hint of the keys
    void ShowGuide(lv_obj_t* parent, latiddo_flight_rules::Guide guide, int step, const std::string& countdown);
    void HideGuide();
    // Full screen, the breathing's calm style: «Turbulencia» step 0..2
    void ShowTurbulence(lv_obj_t* parent, int step);
    void HideTurbulence();

    // Full screen: the plane, the lead in cyan ("Es normal oír"), the text, "Clic: cerrar"
    void ShowNotice(lv_obj_t* parent, const std::string& lead, const std::string& text, uint32_t seq);
    void HideNotice();

    // Full screen: the heart grows and shrinks with the rhythm, the word ("Inspira", "Mantén",
    // "Suelta"), the second of the phase and the time left. `elapsed_ms` since it started: the
    // animation then runs on its own LVGL timer (25 frames a second) until HideBreath.
    // `step`: the breaths of a step of the take-off / the landing (its bar says «Seguir»), else «Volver»
    void ShowBreath(lv_obj_t* parent, latiddo_flight_rules::Rhythm rhythm, int64_t elapsed_ms, int total_s,
                    bool step = false);
    void HideBreath();
    bool breath_shown() const { return breath_ != nullptr; }

    // Full screen, the breathing's calm style: «Anclarme» (5-4-3-2-1), step 0..4 (five dots, `left`
    // big: the things still to find in it, the step's text), 5 the end («Bien hecho.» / «Sigues aquí»)
    void ShowAnchor(lv_obj_t* parent, int step, int left);
    void HideAnchor();

    static constexpr int32_t kBandY = 156;     // the calm faces leave y >= 153 empty
    static constexpr uint32_t kCyan = 0x7DF0FF;   // the faces' eyes: calm

private:
    static void BreathTimer(lv_timer_t* t);
    void BreathFrame();
    lv_obj_t* FullScreen(lv_obj_t* parent);

    LatiddoInfoFonts fonts_;
    latiddo_menu::Keys keys_ = latiddo_menu::Keys::kOneButton;
    bool breath_step_ = false;
    lv_obj_t* band_ = nullptr;
    lv_obj_t* band_icon_ = nullptr;
    lv_obj_t* band_approx_ = nullptr;
    lv_obj_t* band_main_ = nullptr;
    lv_obj_t* band_sub_ = nullptr;
    lv_obj_t* band_track_ = nullptr;
    lv_obj_t* band_fill_ = nullptr;
    Band band_view_;
    bool band_valid_ = false;

    lv_obj_t* notice_ = nullptr;
    uint32_t notice_seq_ = 0;

    lv_obj_t* anchor_ = nullptr;
    int anchor_step_ = -1;
    int anchor_left_ = -1;
    lv_obj_t* guide_ = nullptr;
    latiddo_flight_rules::Guide guide_kind_ = latiddo_flight_rules::Guide::kTakeoff;
    int guide_step_ = -1;
    std::string guide_countdown_;
    lv_obj_t* ask_ = nullptr;
    lv_obj_t* ask_duration_ = nullptr;
    std::string ask_text_;
    lv_obj_t* turbulence_ = nullptr;
    int turbulence_step_ = -1;

    lv_obj_t* breath_ = nullptr;
    lv_obj_t* breath_heart_ = nullptr;
    lv_obj_t* breath_word_ = nullptr;
    lv_obj_t* breath_second_ = nullptr;
    lv_obj_t* breath_left_ = nullptr;
    lv_timer_t* breath_timer_ = nullptr;
    latiddo_flight_rules::Rhythm rhythm_ = latiddo_flight_rules::Rhythm::k46;
    uint32_t breath_start_tick_ = 0;
    int breath_total_s_ = 0;
    std::string breath_word_text_;
    int breath_second_value_ = -1;
    int breath_left_value_ = -1;
};

// «¿Cambiar de servidor?» (latiddo_server, 0.6.20): asked from the portal, over everything (LVGL's
// top layer) for latiddo_server_rules::kConfirmSeconds. The server in white («Servidor en casa»
// on the home network, else «Servidor propio»), its address in grey (cut with dots), the seconds left and «Clic: sí · Doble: no»
// in amber (as «¿Modo viaje?»). Plain LVGL: tools/ui-preview/modes_screens.cc renders it too.
class LatiddoServerUi {
public:
    explicit LatiddoServerUi(const LatiddoInfoFonts& fonts) : fonts_(fonts) {}
    void Show(lv_obj_t* layer, const std::string& host, bool local, int left_s);
    void Hide();
    bool shown() const { return root_ != nullptr; }

private:
    LatiddoInfoFonts fonts_;
    lv_obj_t* root_ = nullptr;
    lv_obj_t* left_ = nullptr;
    std::string host_;
    int left_s_ = -1;
};

#endif  // LATIDDO_MODES_UI_H
