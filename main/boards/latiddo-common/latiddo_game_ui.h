#ifndef LATIDDO_GAME_UI_H
#define LATIDDO_GAME_UI_H

#include <lvgl.h>
#if __has_include(<sdkconfig.h>)
#include <sdkconfig.h>  // CONFIG_BOARD_TYPE_* (not in the PC previews)
#endif

#include "latiddo_game_rules.h"
#include "latiddo_info_ui.h"
#include "latiddo_menu.h"

// «Reflejos» on screen: the whole screen, over everything (LVGL's top layer), on the heart's own
// dark blue. Since 0.6.13 a race start:
// - the start: five red lights off at the top, «¿Tienes reflejos de piloto?» and, smaller, «PWR para
//   empezar» (latiddo-waveshare-154), «● para empezar» (the DIY with three buttons) or «Clic para
//   empezar» (one button), and how to leave
// - the lights: the five coming on one by one, «Atento…»; then all out at once, nothing else
// - the result: the heart (the happy one and «¡Récord!» on a new record), the time big in the
//   7-segment digits, «Récord: 280 ms»; «Salida en falso» with the scared heart; «Se acabó el
//   tiempo»; the keys at the bottom («● Otra · Mantén ● para salir», «Clic: otra / Mantén: salir»)
// Drawn again when the view's seq changes (LatiddoDisplay::GameTick): every state, every light.
class LatiddoGameUi {
public:
    explicit LatiddoGameUi(const LatiddoInfoFonts& fonts) : fonts_(fonts) {}
    void Show(lv_obj_t* layer, const latiddo_game_rules::View& v, latiddo_menu::Keys keys);
    void Hide();
    bool shown() const { return root_ != nullptr; }
    // A new light of the same lights screen (0.6.13): only those circles change colour, no screen
    // made again (fast to draw: the light on time). False when it is not that screen: Show then
    bool SetLights(const latiddo_game_rules::View& v);
    // The main button is called PWR (latiddo-waveshare-154, the default there) or drawn as «●»
    void SetPowerKey(bool pwr) { pwr_key_ = pwr; }

    static constexpr uint32_t kBg = 0x0C0E1A;     // the heart image's own background
    static constexpr uint32_t kAmber = 0xFFB000;
    static constexpr uint32_t kText = 0xF6EFE4;
    static constexpr uint32_t kMuted = 0x9A98AC;
    static constexpr uint32_t kRed = 0xFF2A1A;     // a light on
    static constexpr uint32_t kRedRim = 0xFF9A8A;  // its bright rim (no blurred shadow: slow to draw)
    static constexpr uint32_t kLightOff = 0x262838;
    static constexpr uint32_t kLightRim = 0x3C3F55;
    static constexpr uint32_t kHousing = 0x14162A;

private:
    void Lights(int on);
    static void StyleLight(lv_obj_t* light, bool on);
    // «<key> <text>» centred at y: the key PWR, a drawn dot, or nothing (one button: the text says it)
    void KeyLine(int32_t y, const char* one_button, const char* with_key, uint32_t color, latiddo_menu::Keys keys);

    LatiddoInfoFonts fonts_;
    lv_obj_t* root_ = nullptr;
    lv_obj_t* lights_[latiddo_game_rules::kLights] = {};
    latiddo_game_rules::State state_ = latiddo_game_rules::State::kOff;  // the screen shown
#if CONFIG_BOARD_TYPE_LATIDDO_WAVESHARE_154
    bool pwr_key_ = true;
#else
    bool pwr_key_ = false;
#endif
};

#endif  // LATIDDO_GAME_UI_H
