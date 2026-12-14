#include "latiddo_ui.h"

#include <algorithm>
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
constexpr uint32_t kBlack = 0x000000;  // the faces' (GIF) background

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
    retry_label_ = nullptr;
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
// red»" and "o abre 192.168.4.1". Done: the beating heart and "¡Conectado!" (while the setup
// ends after a good test, with "Salgo de la configuración en un momento...").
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

void LatiddoUi::ShowWifiDone(lv_obj_t* parent, bool leaving) {
    lv_obj_t* root = CreateOverlay(parent);
    screen_ = Screen::kWifi;
    wifi_step_ = leaving ? 4 : 3;

    lv_obj_t* heart = lv_image_create(root);
    lv_image_set_src(heart, &latiddo_heart);
    lv_image_set_pivot(heart, latiddo_heart.header.w / 2, latiddo_heart.header.h / 2);
    // leaving: higher, to leave room for its two small lines below "¡Conectado!"
    const int32_t heart_y = leaving ? 4 : 28;
    lv_obj_align(heart, LV_ALIGN_TOP_MID, 0, heart_y);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, heart);
    lv_anim_set_exec_cb(&a, BeatExec);
    lv_anim_set_values(&a, 0, kBeatPeriodMs);
    lv_anim_set_duration(&a, kBeatPeriodMs);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&a);

    const int32_t title_y = heart_y + (int32_t)latiddo_heart.header.h + (leaving ? -8 : 18);  // its image has a clear margin
    Centered(root, fonts_.big, kAmber, "¡Conectado!", title_y);
    if (leaving) {
        // up to a minute when the phone's page is gone (wifi_setup::kAutoExitAfterOkS)
        Centered(root, fonts_.small, kText, "Salgo de la configuración\nen un momento...",
                 title_y + lv_font_get_line_height(fonts_.big) + 2);
    }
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

// «No encuentro mi servidor» (0.6.30), on black like the faces, 240x240: the sleepy face (90 px)
// in the left half and the QR of the portal (by IP: .local does not open on every phone; in
// capitals, the QR's alphanumeric mode, version 1: 3 px modules in 75 px) in the right one, or the
// face alone in the middle without Wi-Fi; under them the title in two lines (20 px, amber), the
// cause, two lines and the next retry (16 px, 21 px apart).
namespace {
constexpr int32_t kNoServerTop = 92;      // the row of the face and the QR
constexpr int32_t kNoServerQrMax = 84;
constexpr int32_t kNoServerPitch = 21;    // the 16 px lines (their line height is 23)
}  // namespace

bool LatiddoUi::SetNoServerFace(const lv_image_dsc_t* src) {
    FreeNoServerFace();
    if (src == nullptr || src->data == nullptr || src->header.w == 0 || src->header.h == 0) {
        return false;
    }
    const lv_color_format_t cf = static_cast<lv_color_format_t>(src->header.cf);
    const int bpp = cf == LV_COLOR_FORMAT_ARGB8888 || cf == LV_COLOR_FORMAT_XRGB8888 ? 4
                    : cf == LV_COLOR_FORMAT_RGB565                                   ? 2
                                                                                     : 0;
    if (bpp == 0) {
        return false;
    }
    const int sw = src->header.w;
    const int sh = src->header.h;
    const int stride = src->header.stride ? src->header.stride : sw * bpp;
    const int n = kNoServerFacePx;
    face_pixels_ = static_cast<uint8_t*>(lv_malloc((size_t)n * n * 2));
    if (face_pixels_ == nullptr) {
        return false;
    }
    uint16_t* out = reinterpret_cast<uint16_t*>(face_pixels_);
    // each pixel: the mean of its box in the source (240 -> 90: boxes of 2-3 px)
    for (int y = 0; y < n; y++) {
        const int y0 = y * sh / n;
        const int y1 = std::max(y0 + 1, (y + 1) * sh / n);
        for (int x = 0; x < n; x++) {
            const int x0 = x * sw / n;
            const int x1 = std::max(x0 + 1, (x + 1) * sw / n);
            uint32_t r = 0, g = 0, b = 0, count = 0;
            for (int sy = y0; sy < y1; sy++) {
                const uint8_t* row = src->data + (size_t)sy * stride;
                for (int sx = x0; sx < x1; sx++) {
                    if (bpp == 4) {
                        const uint8_t* p = row + sx * 4;  // B, G, R, A; on black: times alpha
                        const uint32_t a = cf == LV_COLOR_FORMAT_ARGB8888 ? p[3] : 255;
                        b += p[0] * a / 255;
                        g += p[1] * a / 255;
                        r += p[2] * a / 255;
                    } else {
                        const uint16_t v = row[sx * 2] | (row[sx * 2 + 1] << 8);
                        r += ((v >> 11) & 31) * 255 / 31;
                        g += ((v >> 5) & 63) * 255 / 63;
                        b += (v & 31) * 255 / 31;
                    }
                    count++;
                }
            }
            out[y * n + x] = lv_color_to_u16(lv_color_make(r / count, g / count, b / count));
        }
    }
    face_dsc_ = {};
    face_dsc_.header.magic = LV_IMAGE_HEADER_MAGIC;
    face_dsc_.header.cf = LV_COLOR_FORMAT_RGB565;
    face_dsc_.header.w = n;
    face_dsc_.header.h = n;
    face_dsc_.header.stride = n * 2;
    face_dsc_.data_size = (uint32_t)n * n * 2;
    face_dsc_.data = face_pixels_;
    return true;
}

void LatiddoUi::FreeNoServerFace() {
    if (screen_ == Screen::kNoServer) {
        Clear();  // its image goes first
    }
    if (face_pixels_ != nullptr) {
        lv_image_cache_drop(&face_dsc_);
        lv_free(face_pixels_);
        face_pixels_ = nullptr;
    }
    face_dsc_ = {};
}

void LatiddoUi::ShowNoServer(lv_obj_t* parent, const char* cause, const char* line2, const char* line3,
                             const char* qr_text, const char* retry) {
    lv_obj_t* root = CreateOverlay(parent);
    lv_obj_set_style_bg_color(root, lv_color_hex(kBlack), 0);
    screen_ = Screen::kNoServer;
    lv_obj_update_layout(root);
    const int32_t w = lv_obj_get_width(root);

    int side = 0;
    if (qr_text != nullptr && qr_text[0] != '\0') {
        side = BuildQr(qr_text, kNoServerQrMax, 3);
        if (side == 0) {
            side = BuildQr(qr_text, kNoServerQrMax, 2);  // a long address: smaller modules
        }
    }
    const int32_t face = kNoServerFacePx;
    lv_obj_t* img = lv_image_create(root);
    if (face_pixels_ != nullptr) {
        lv_image_set_src(img, &face_dsc_);
    } else {
        // the still heart (132 px, in flash: nothing to allocate) at 90 px, on its own background
        lv_obj_set_style_bg_color(root, lv_color_hex(kBg), 0);
        lv_image_set_src(img, &latiddo_heart);
        lv_image_set_pivot(img, 0, 0);
        lv_image_set_scale(img, (uint32_t)(256 * face / (int32_t)latiddo_heart.header.w));
        lv_image_set_inner_align(img, LV_IMAGE_ALIGN_TOP_LEFT);
        lv_obj_set_size(img, face, face);
    }
    lv_obj_set_pos(img, side > 0 ? (w / 2 - face) / 2 : (w - face) / 2, (kNoServerTop - face) / 2);
    if (side > 0) {
        lv_obj_t* qr = lv_image_create(root);
        lv_image_set_src(qr, &qr_dsc_);
        lv_obj_set_pos(qr, w / 2 + (w / 2 - side) / 2, (kNoServerTop - side) / 2);
    }

    lv_obj_t* title = Centered(root, fonts_.title, kAmber, "No encuentro\nmi servidor", kNoServerTop);
    lv_obj_set_style_text_line_space(title, -4, 0);
    lv_obj_update_layout(title);
    int32_t y = kNoServerTop + lv_obj_get_height(title);
    Centered(root, fonts_.small, kText, cause ? cause : "", y);
    y += kNoServerPitch;
    Centered(root, fonts_.small, kGray, line2 ? line2 : "", y);
    y += kNoServerPitch;
    Centered(root, fonts_.small, kCyan, line3 ? line3 : "", y);
    y += kNoServerPitch;
    retry_label_ = Centered(root, fonts_.small, kGray, retry ? retry : "", y);
}

void LatiddoUi::SetNoServerRetry(const char* retry) {
    if (screen_ == Screen::kNoServer && retry_label_ != nullptr) {
        lv_label_set_text(retry_label_, retry ? retry : "");
    }
}
