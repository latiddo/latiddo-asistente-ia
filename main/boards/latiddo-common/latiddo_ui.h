#ifndef LATIDDO_UI_H
#define LATIDDO_UI_H

// Latiddo screens drawn on top of the standard Xiaozhi UI: boot, Wi-Fi setup (QR), activation
// code and (0.6.30) «No encuentro mi servidor». Plain LVGL only (no ESP-IDF), so the same code also runs in a desktop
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
    enum class Screen { kNone, kBoot, kWifi, kActivation, kNoServer };

    explicit LatiddoUi(const LatiddoUiFonts& fonts) : fonts_(fonts) {}

    // All calls must hold the LVGL lock. Each Show* replaces the current Latiddo screen.
    void ShowBoot(lv_obj_t* parent, const char* version);
    void SetProgress(const char* text);          // boot screen: small line at the bottom
    // Wi-Fi setup: step 1 (QR and network name), step 2 (a phone joined the setup network: tap
    // «Iniciar sesión en la red» under it) and done ("¡Conectado!"); all three are Screen::kWifi
    void ShowWifi(lv_obj_t* parent, const char* ssid);
    void ShowWifiStep2(lv_obj_t* parent, const char* ssid);
    // leaving: the test of the setup page worked and the setup ends in a moment (0.6.30)
    void ShowWifiDone(lv_obj_t* parent, bool leaving = false);
    int wifi_step() const { return wifi_step_; }  // 1, 2, 3 (done) or 4 (leaving); 0 elsewhere
    // `line` under the code (0.6.20: «Regístralo en tu servidor» with the user's own server)
    void ShowActivation(lv_obj_t* parent, const char* code, const char* line = "Regístralo en xiaozhi.me");
    // «No encuentro mi servidor» (0.6.30): the OTA check at start-up failed twice in a row.
    // SetNoServerFace: a copy of `src` (240x240 on black, ARGB8888 or RGB565: sleepy.gif stopped)
    // at kNoServerFacePx, RGB565, kept until FreeNoServerFace (the GIF can go at once). Then
    // ShowNoServer: the face, `cause` (latiddo_server_rules::ScreenLine), `line2` (grey) and
    // `line3` (cyan) under it («Revísalo en el portal:» / latiddo-xxxx.local, or the hint without
    // Wi-Fi); `qr_text` the portal's address by IP beside the face (nullptr: no QR, the face in
    // the middle); `retry` the last line (latiddo_server_rules::RetryLine), SetNoServerRetry
    // changes it. Without that copy (no memory for the GIF or the copy): the still heart of the
    // boot screen (latiddo_heart, in flash), never a screen without a face
    static constexpr int kNoServerFacePx = 90;
    bool SetNoServerFace(const lv_image_dsc_t* src);
    void FreeNoServerFace();
    bool has_noserver_face() const { return face_pixels_ != nullptr; }
    void ShowNoServer(lv_obj_t* parent, const char* cause, const char* line2, const char* line3,
                      const char* qr_text, const char* retry);
    void SetNoServerRetry(const char* retry);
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
    lv_obj_t* retry_label_ = nullptr;
    uint8_t* qr_pixels_ = nullptr;
    lv_image_dsc_t qr_dsc_ = {};
    uint8_t* face_pixels_ = nullptr;  // «No encuentro mi servidor»: its face, RGB565
    lv_image_dsc_t face_dsc_ = {};
};

#endif  // LATIDDO_UI_H
