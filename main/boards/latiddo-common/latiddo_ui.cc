#include "latiddo_ui.h"

#include <string>

#include "latiddo_qr.h"
#include <src/misc/cache/instance/lv_image_cache.h>  // lv_image_cache_drop (not in lvgl.h)

LV_IMAGE_DECLARE(latiddo_heart);

namespace {

// Latiddo colours
constexpr uint32_t kBg = 0x0C0E1A;
constexpr uint32_t kAmber = 0xFFB000;
constexpr uint32_t kAmberDark = 0xE69500;
constexpr uint32_t kCyan = 0x7DF0FF;
constexpr uint32_t kText = 0xF6EFE4;
constexpr uint32_t kGray = 0x8A8FA3;

// Heartbeat: a double pulse every 1.3 s, like the Pulse boot (scale 256 = 100 %).
constexpr int32_t kBeatPeriodMs = 1300;

int32_t Ease(int32_t from, int32_t to, int32_t t, int32_t len) {
    // ease-in-out (smoothstep) between from and to over len ms
    int64_t x = (int64_t)t * 1024 / len;                  // 0..1024
    int64_t s = x * x * (3 * 1024 - 2 * x) / (1024 * 1024);  // 0..1024
    return from + (int32_t)((to - from) * s / 1024);
}

int32_t BeatScale(int32_t t) {
    if (t < 110) return Ease(256, 284, t, 110);          // first beat, strong
    if (t < 230) return Ease(284, 256, t - 110, 120);
    if (t < 330) return Ease(256, 274, t - 230, 100);    // second beat, softer
    if (t < 470) return Ease(274, 256, t - 330, 140);
    return 256;                                          // rest
}

void BeatExec(void* var, int32_t t) {
    lv_image_set_scale(static_cast<lv_obj_t*>(var), (uint32_t)BeatScale(t));
}

}  // namespace

lv_obj_t* LatiddoUi::CreateOverlay(lv_obj_t* parent) {
    Clear();
    overlay_ = lv_obj_create(parent);
    lv_obj_remove_style_all(overlay_);
    lv_obj_set_size(overlay_, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(overlay_, lv_color_hex(kBg), 0);
    lv_obj_set_style_bg_opa(overlay_, LV_OPA_COVER, 0);
    lv_obj_remove_flag(overlay_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(overlay_, LV_OBJ_FLAG_CLICKABLE);  // swallow touches meant for the UI below
    lv_obj_move_foreground(overlay_);
    return overlay_;
}

int LatiddoUi::BuildQr(const char* text, int max_px, int min_module_px) {
    return LatiddoQrBuild(text, max_px, min_module_px, kBg, &qr_pixels_, &qr_dsc_);
}

void LatiddoUi::FreeQr() {
    LatiddoQrFree(&qr_pixels_, &qr_dsc_);
}

int LatiddoQrBuild(const char* text, int max_px, int min_module_px, uint32_t dark_color, uint8_t** pixels,
                   lv_image_dsc_t* dsc) {
    LatiddoQrFree(pixels, dsc);
    constexpr int kMaxVersion = 10;  // up to 57x57 modules; a Wi-Fi QR needs version 2-4
    uint8_t qr[latiddo_qr_BUFFER_LEN_FOR_VERSION(kMaxVersion)];
    uint8_t temp[latiddo_qr_BUFFER_LEN_FOR_VERSION(kMaxVersion)];
    // ECC LOW keeps the version (and so the module count) small: bigger modules on screen.
    // boostEcl raises it when that fits in the same version.
    if (!latiddo_qr_encodeText(text, temp, qr, latiddo_qr_Ecc_LOW, latiddo_qr_VERSION_MIN,
                               kMaxVersion, latiddo_qr_Mask_AUTO, true)) {
        return 0;
    }
    const int n = latiddo_qr_getSize(qr);
    const int quiet = 2;  // modules of light margin around the code
    const int scale = max_px / (n + 2 * quiet);  // whole pixels per module
    if (scale < min_module_px) {
        return 0;
    }
    const int side = (n + 2 * quiet) * scale;
    *pixels = static_cast<uint8_t*>(lv_malloc((size_t)side * side * 2));
    if (*pixels == nullptr) {
        return 0;
    }
    uint16_t* px = reinterpret_cast<uint16_t*>(*pixels);
    const uint16_t light = lv_color_to_u16(lv_color_hex(0xFFFFFF));
    const uint16_t dark = lv_color_to_u16(lv_color_hex(dark_color));
    for (int y = 0; y < side; y++) {
        const int my = y / scale - quiet;
        for (int x = 0; x < side; x++) {
            const int mx = x / scale - quiet;
            const bool on = mx >= 0 && my >= 0 && mx < n && my < n && latiddo_qr_getModule(qr, mx, my);
            px[y * side + x] = on ? dark : light;
        }
    }
    *dsc = {};
    dsc->header.magic = LV_IMAGE_HEADER_MAGIC;
    dsc->header.cf = LV_COLOR_FORMAT_RGB565;
    dsc->header.w = side;
    dsc->header.h = side;
    dsc->header.stride = side * 2;
    dsc->data_size = (uint32_t)side * side * 2;
    dsc->data = *pixels;
    return side;
}

void LatiddoQrFree(uint8_t** pixels, lv_image_dsc_t* dsc) {
    if (*pixels != nullptr) {
        lv_image_cache_drop(dsc);
        lv_free(*pixels);
        *pixels = nullptr;
    }
    *dsc = {};
}

lv_obj_t* LatiddoUi::Label(lv_obj_t* parent, const lv_font_t* font, uint32_t color,
                           const char* text) {
    lv_obj_t* label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_label_set_text(label, text);
    return label;
}

void LatiddoUi::Clear() {
    if (overlay_ != nullptr) {
        lv_obj_delete(overlay_);  // also stops the heartbeat animation
    }
    overlay_ = nullptr;
    progress_label_ = nullptr;
    FreeQr();  // after the image object that used it is gone
    screen_ = Screen::kNone;
    wifi_step_ = 0;
}

void LatiddoUi::ShowBoot(lv_obj_t* parent, const char* version) {
    lv_obj_t* root = CreateOverlay(parent);
    screen_ = Screen::kBoot;

    // Heart, beating
    lv_obj_t* heart = lv_image_create(root);
    lv_image_set_src(heart, &latiddo_heart);
    lv_image_set_pivot(heart, latiddo_heart.header.w / 2, latiddo_heart.header.h / 2);
    lv_obj_align(heart, LV_ALIGN_TOP_MID, 0, 12);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, heart);
    lv_anim_set_exec_cb(&a, BeatExec);
    lv_anim_set_values(&a, 0, kBeatPeriodMs);
    lv_anim_set_duration(&a, kBeatPeriodMs);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&a);

    // "Latiddo." with "dd" and the dot in amber
    lv_obj_t* word = lv_obj_create(root);
    lv_obj_remove_style_all(word);
    lv_obj_set_size(word, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(word, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(word, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    Label(word, fonts_.big, kText, "Lati");
    Label(word, fonts_.big, kAmber, "dd");
    Label(word, fonts_.big, kText, "o");
    Label(word, fonts_.big, kAmber, ".");
    lv_obj_align(word, LV_ALIGN_TOP_MID, 0, 146);

    std::string v = std::string("v") + (version ? version : "");
    lv_obj_t* ver = Label(root, fonts_.small, kGray, v.c_str());
    lv_obj_align(ver, LV_ALIGN_TOP_MID, 0, 184);

    // Progress messages: one small line at the bottom
    progress_label_ = Label(root, fonts_.small, kGray, "");
    lv_obj_set_width(progress_label_, 224);
    lv_obj_set_style_text_align(progress_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(progress_label_, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_align(progress_label_, LV_ALIGN_BOTTOM_MID, 0, -8);
}

void LatiddoUi::SetProgress(const char* text) {
    if (screen_ == Screen::kBoot && progress_label_ != nullptr) {
        lv_label_set_text(progress_label_, text ? text : "");
    }
}

// Wi-Fi setup, three screens with a 10 px margin. Step 1: "Paso 1 de 2", a large QR that joins
// the open setup network, "Escanea con el móvil" and the network name. Step 2 (a phone joined
// that network): "Paso 2 de 2", "En el WiFi del móvil, toca / <network> / «Iniciar sesión en la
// red»" and "o abre 192.168.4.1". Done: the beating heart and "¡Conectado!".
namespace {
constexpr int32_t kWifiMargin = 10;
constexpr int32_t kWifiMaxQr = 124;
}  // namespace

lv_obj_t* LatiddoUi::Centered(lv_obj_t* root, const lv_font_t* font, uint32_t color,
                              const char* text, int32_t y) {
    lv_obj_t* label = Label(root, font, color, text);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(label, LV_ALIGN_TOP_MID, 0, y);
    return label;
}

void LatiddoUi::ShowWifi(lv_obj_t* parent, const char* ssid) {
    lv_obj_t* root = CreateOverlay(parent);
    screen_ = Screen::kWifi;
    wifi_step_ = 1;
    lv_obj_update_layout(root);
    const int32_t w = lv_obj_get_width(root);
    const int32_t h = lv_obj_get_height(root);

    const int32_t small_h = lv_font_get_line_height(fonts_.small);
    const int32_t title_h = lv_font_get_line_height(fonts_.title);
    Centered(root, fonts_.small, kAmber, "Paso 1 de 2", kWifiMargin);
    Centered(root, fonts_.small, kAmber, "Escanea con el móvil", h - kWifiMargin - title_h - small_h);
    Centered(root, fonts_.title, kCyan, ssid, h - kWifiMargin - title_h);

    // QR as large as fits between the texts (at most kWifiMaxQr), whole pixels per module and a
    // 2-module white margin. Joins the open setup network; the phone then opens the setup page.
    const int32_t top = kWifiMargin + small_h + 4;
    const int32_t bottom = h - kWifiMargin - title_h - small_h - 4;
    int32_t avail = bottom - top;
    if (avail > kWifiMaxQr) avail = kWifiMaxQr;
    if (avail > w - 2 * kWifiMargin) avail = w - 2 * kWifiMargin;
    std::string data = std::string("WIFI:T:nopass;S:") + ssid + ";;";
    const int side = BuildQr(data.c_str(), avail, 2);
    if (side > 0) {
        lv_obj_t* qr = lv_image_create(root);
        lv_image_set_src(qr, &qr_dsc_);
        lv_obj_align(qr, LV_ALIGN_TOP_MID, 0, top + (bottom - top - side) / 2);
    }
}

void LatiddoUi::ShowWifiStep2(lv_obj_t* parent, const char* ssid) {
    lv_obj_t* root = CreateOverlay(parent);
    screen_ = Screen::kWifi;
    wifi_step_ = 2;
    lv_obj_update_layout(root);
    const int32_t w = lv_obj_get_width(root);
    const int32_t h = lv_obj_get_height(root);

    // Android does not open the setup page by itself (and a QR with the address goes out through
    // mobile data, the setup network has no internet): the phone's Wi-Fi settings show
    // "Iniciar sesión en la red" under the network, and tapping it opens the page.
    const int32_t small_h = lv_font_get_line_height(fonts_.small);
    const int32_t tiny_h = lv_font_get_line_height(fonts_.symbol);
    Centered(root, fonts_.small, kAmber, "Paso 2 de 2", kWifiMargin);
    Centered(root, fonts_.symbol, kCyan, "o abre 192.168.4.1", h - kWifiMargin - tiny_h);

    // The instructions, centred between the two small lines; long lines wrap
    lv_obj_t* box = lv_obj_create(root);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, w - 2 * kWifiMargin, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(box, 6, 0);
    const struct {
        const lv_font_t* font;
        uint32_t color;
        const char* text;
    } lines[] = {
        {fonts_.title, kAmber, "En el WiFi del móvil,\ntoca"},
        {fonts_.big, kCyan, ssid},
        {fonts_.title, kAmber, "«Iniciar sesión\nen la red»"},
    };
    for (const auto& line : lines) {
        lv_obj_t* label = Label(box, line.font, line.color, line.text);
        lv_obj_set_width(label, w - 2 * kWifiMargin);
        lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_line_space(label, -2, 0);
    }
    lv_obj_update_layout(box);
    const int32_t top = kWifiMargin + small_h;
    const int32_t bottom = h - kWifiMargin - tiny_h;
    lv_obj_set_pos(box, kWifiMargin, top + (bottom - top - lv_obj_get_height(box)) / 2);
}

void LatiddoUi::ShowWifiDone(lv_obj_t* parent) {
    lv_obj_t* root = CreateOverlay(parent);
    screen_ = Screen::kWifi;
    wifi_step_ = 3;

    lv_obj_t* heart = lv_image_create(root);
    lv_image_set_src(heart, &latiddo_heart);
    lv_image_set_pivot(heart, latiddo_heart.header.w / 2, latiddo_heart.header.h / 2);
    lv_obj_align(heart, LV_ALIGN_TOP_MID, 0, 28);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, heart);
    lv_anim_set_exec_cb(&a, BeatExec);
    lv_anim_set_values(&a, 0, kBeatPeriodMs);
    lv_anim_set_duration(&a, kBeatPeriodMs);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&a);

    Centered(root, fonts_.big, kAmber, "¡Conectado!", 28 + (int32_t)latiddo_heart.header.h + 18);
}

void LatiddoUi::ShowActivation(lv_obj_t* parent, const char* code, const char* line) {
    lv_obj_t* root = CreateOverlay(parent);
    screen_ = Screen::kActivation;

    lv_obj_t* box = lv_obj_create(root);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_border_color(box, lv_color_hex(kAmberDark), 0);
    lv_obj_set_style_border_width(box, 2, 0);
    lv_obj_set_style_radius(box, 12, 0);
    lv_obj_set_style_pad_hor(box, 18, 0);
    lv_obj_set_style_pad_ver(box, 10, 0);
    lv_obj_t* digits = Label(box, fonts_.big, kAmber, code);
    lv_obj_set_style_text_letter_space(digits, 6, 0);
    lv_obj_align(box, LV_ALIGN_CENTER, 0, -26);

    lv_obj_t* line1 = Label(root, fonts_.small, kText, line);
    lv_obj_align(line1, LV_ALIGN_CENTER, 0, 32);

    lv_obj_t* row = lv_obj_create(root);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, 6, 0);
    Label(row, fonts_.symbol, kCyan, LV_SYMBOL_RIGHT);  // "→": not in the Noto basic font
    Label(row, fonts_.small, kText, "Agregar dispositivo");
    lv_obj_align(row, LV_ALIGN_CENTER, 0, 56);
}
