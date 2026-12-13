#ifndef LATIDDO_MENU_UI_H
#define LATIDDO_MENU_UI_H

// A menu of boxes (latiddo_menu): under the top bar, the state («✈ Faltan 1 h 20», with a progress
// bar if it has one), kVisible boxes with the chosen one in Latiddo's amber (arrows on the right
// when there are more above or below), and at the bottom, always, the bar of the keys:
//   volume keys (latiddo-waveshare-154: VOL- left, PWR in the middle, VOL+ right, all on the top
//   edge; 0.6.5): three places where the buttons are, «▲ Subir» · «● Aceptar» · «▼ Bajar», and
//   «Mantén ● para volver» under them
//   one button:   «Clic: bajar · Doble: aceptar» / «Mantén: volver»
// The same bar, always at the bottom, on the travel mode's own screens too (DrawKeyBar).
// The same component for the travel mode (0.6.3) and the main menu and notices of 0.7. Plain LVGL and
// plain C++ (the PC preview draws it too: tools/ui-preview). All calls with the LVGL lock held; a
// call with the same view as on screen does nothing, so it can be called on every tick.

#include <cstdint>
#include <string>
#include <vector>

#include <lvgl.h>

#include "latiddo_info_ui.h"   // LatiddoInfoFonts
#include "latiddo_menu.h"

LV_IMAGE_DECLARE(latiddo_plane_22);   // latiddo_flight_icons.c
LV_IMAGE_DECLARE(latiddo_approx_16);  // "≈"

struct LatiddoMenuView {
    enum class Icon { kNone, kPlane };
    Icon icon = Icon::kNone;
    bool approx = false;                 // «≈» before the state (a countdown resumed without a clock)
    std::string status;                  // «Antes de volar · 2 h 25», «¿Salir del modo viaje?»
    uint32_t status_color = 0x7DF0FF;    // the travel mode's cyan
    int progress = -1;                   // 0..1000 under the state; -1 none
    std::vector<std::string> items;
    latiddo_menu::Nav nav;
    latiddo_menu::Keys keys = latiddo_menu::Keys::kVolume;
    bool operator==(const LatiddoMenuView&) const = default;
};

// What the keys do on a screen: its bar of the keys (LatiddoMenuUi::DrawKeyBar)
enum class LatiddoKeyBar {
    kMenu,      // move, accept, back
    kMenuOne,   // a menu of one box: accept, back
    kNext,      // «Turbulencia»: «Seguir», back
    kCount,     // «Anclarme»: «Hecho», back
    kBack,      // the breathing, the end of «Anclarme»: «Volver»
    kGuide,     // the take-off / the landing (0.6.5b): «Seguir», VOL- the step before, held «¿Salir?»
    kGame,      // «Reflejos» (0.6.8): «Otra», held «salir»
};

class LatiddoMenuUi {
public:
    // The bar of the keys, kBarH high at `y` of `parent`, as the board's buttons are
    static void DrawKeyBar(lv_obj_t* parent, const LatiddoInfoFonts& fonts, latiddo_menu::Keys keys,
                           LatiddoKeyBar kind, int32_t y);
    static constexpr int32_t kBarH = 38;
    explicit LatiddoMenuUi(const LatiddoInfoFonts& fonts) : fonts_(fonts) {}
    // Under the top bar (y >= kTop) on `parent` (the active screen), on top of it
    void Show(lv_obj_t* parent, const LatiddoMenuView& v);
    void Hide();
    bool shown() const { return root_ != nullptr; }

    static constexpr int32_t kTop = 24;        // the top bar stays visible
    static constexpr int32_t kBg = 0x0C0E1A;   // as the breathing and the heart
    static constexpr uint32_t kAmber = 0xFFB000;
    static constexpr uint32_t kOnAmber = 0x241800;
    static constexpr uint32_t kBox = 0x171B2E;
    static constexpr uint32_t kBoxLine = 0x343A54;
    static constexpr uint32_t kBarBg = 0x2B1E00;  // the top bar's colour

private:
    void Build(lv_obj_t* parent);

    LatiddoInfoFonts fonts_;
    lv_obj_t* root_ = nullptr;
    LatiddoMenuView view_;
};

#endif  // LATIDDO_MENU_UI_H
