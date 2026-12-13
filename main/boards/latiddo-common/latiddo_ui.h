#ifndef LATIDDO_UI_H
#define LATIDDO_UI_H

// Latiddo screens drawn on top of the standard Xiaozhi UI: boot, Wi-Fi setup (QR) and
// activation code. Plain LVGL only (no ESP-IDF), so the same code also runs in a desktop
// LVGL build to produce previews.

#include <lvgl.h>

// A QR as an LVGL image (RGB565, 2-module light margin), the largest that fits in max_px with whole
// pixels per module, its dark modules in `dark`. Returns its side in px, or 0 when modules would be
// smaller than min_module_px (or no memory). The pixels are lv_malloc'ed into *pixels and described
// by *dsc; LatiddoQrFree frees them (LatiddoQrBuild frees the previous ones first). Used by the
// Wi-Fi setup screen and (0.6.18) the «Portal» card of the info screens (latiddo_info_ui).
int LatiddoQrBuild(const char* text, int max_px, int min_module_px, uint32_t dark, uint8_t** pixels,
                   lv_image_dsc_t* dsc);
void LatiddoQrFree(uint8_t** pixels, lv_image_dsc_t* dsc);

struct LatiddoUiFonts {
    const lv_font_t* small;   // 16 px text (Spanish accents)
    const lv_font_t* title;   // 20 px text
    const lv_font_t* big;     // 30 px text: wordmark and activation code
    const lv_font_t* symbol;  // font with LV_SYMBOL_RIGHT (the arrow); 14 px, ASCII only
};

class LatiddoUi {
public:
    enum class Screen { kNone, kBoot, kWifi, kActivation };

    explicit LatiddoUi(const LatiddoUiFonts& fonts) : fonts_(fonts) {}

    // All calls must hold the LVGL lock. Each Show* replaces the current Latiddo screen.
    void ShowBoot(lv_obj_t* parent, const char* version);
    void SetProgress(const char* text);          // boot screen: small line at the bottom
    // Wi-Fi setup: step 1 (QR and network name), step 2 (a phone joined the setup network: tap
    // «Iniciar sesión en la red» under it) and done ("¡Conectado!"); all three are Screen::kWifi
    void ShowWifi(lv_obj_t* parent, const char* ssid);
    void ShowWifiStep2(lv_obj_t* parent, const char* ssid);
    void ShowWifiDone(lv_obj_t* parent);
    int wifi_step() const { return wifi_step_; }  // 1, 2 or 3 (done); 0 on other screens
    // `line` under the code (0.6.20: «Regístralo en tu servidor» with the user's own server)
    void ShowActivation(lv_obj_t* parent, const char* code, const char* line = "Regístralo en xiaozhi.me");
    void Clear();                                // back to the standard UI
    Screen screen() const { return screen_; }

private:
    lv_obj_t* CreateOverlay(lv_obj_t* parent);
    // QR into qr_dsc_ (RGB565, 2-module white margin), the largest that fits in max_px with
    // whole pixels per module; returns its side in px, or 0 if modules would be < min_module_px
    int BuildQr(const char* text, int max_px, int min_module_px);
    void FreeQr();
    lv_obj_t* Label(lv_obj_t* parent, const lv_font_t* font, uint32_t color, const char* text);
    lv_obj_t* Centered(lv_obj_t* root, const lv_font_t* font, uint32_t color, const char* text,
                       int32_t y);  // one centred line, y from the top

    LatiddoUiFonts fonts_;
    Screen screen_ = Screen::kNone;
    int wifi_step_ = 0;
    lv_obj_t* overlay_ = nullptr;
    lv_obj_t* progress_label_ = nullptr;
    uint8_t* qr_pixels_ = nullptr;
    lv_image_dsc_t qr_dsc_ = {};
};

#endif  // LATIDDO_UI_H
