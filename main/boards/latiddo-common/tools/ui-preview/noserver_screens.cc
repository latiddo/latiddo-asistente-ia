// Renders «No encuentro mi servidor» (0.6.30, latiddo_ui.cc ShowNoServer) into raw RGB565 files: one
// per cause (the texts of latiddo_server_rules) and the one without Wi-Fi (no QR, the hint of
// each board). The face: sleepy.gif at 50 % (gen_faces.py, obj/preview_faces.c), copied small
// as on Latiddo (LatiddoUi::SetNoServerFace). Prints the width of every line (at most 224 px:
// 8 px of margin a side) and the bytes of the face and the QR.
#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>
#include "lvgl.h"
#include "latiddo_ui.h"
#include "latiddo_server_rules.h"

LV_FONT_DECLARE(font_noto_sans_basic_16_4);
LV_FONT_DECLARE(font_noto_sans_basic_20_4);
LV_FONT_DECLARE(font_noto_sans_basic_30_4);
extern "C" const lv_image_dsc_t latiddo_preview_sleepy;

using namespace latiddo_server_rules;

static uint32_t g_ms = 0;
static uint16_t fb[240 * 240];
static uint16_t buf[240 * 240];
static uint32_t tick() { return g_ms; }
static void flush(lv_display_t* d, const lv_area_t* a, uint8_t* px) {
    const uint16_t* p = (const uint16_t*)px;
    for (int y = a->y1; y <= a->y2; y++)
        for (int x = a->x1; x <= a->x2; x++) fb[y * 240 + x] = *p++;
    lv_display_flush_ready(d);
}
static void advance(lv_display_t* d, uint32_t ms) {
    uint32_t end = g_ms + ms;
    while (g_ms < end) { g_ms += 5; lv_timer_handler(); }
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(d);
}
static void dump(const char* name) {
    FILE* f = fopen(name, "wb");
    fwrite(fb, 2, 240 * 240, f);
    fclose(f);
    printf("wrote %s\n", name);
}

int main() {
    lv_init();
    lv_tick_set_cb(tick);
    lv_display_t* d = lv_display_create(240, 240);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(d, buf, nullptr, 240 * 20 * 2, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d, flush);
    LatiddoUi ui(LatiddoUiFonts{&font_noto_sans_basic_16_4, &font_noto_sans_basic_20_4,
                                &font_noto_sans_basic_30_4, &lv_font_montserrat_14});
    ui.SetNoServerFace(&latiddo_preview_sleepy);
    const char* qr = "HTTP://192.168.1.37";
    const char* host = "latiddo-a1b2.local";
    const struct {
        const char* file;
        Cause cause;
        bool custom;
        int http;
        int retry;
    } cases[] = {
        {"ns_no_internet.raw", Cause::kNoInternet, false, 0, 40},
        {"ns_bad_address.raw", Cause::kBadAddress, true, 0, 20},
        {"ns_bad_path.raw", Cause::kBadPath, true, 404, 80},
        {"ns_refused.raw", Cause::kRefused, true, 0, 160},
        {"ns_no_answer_own.raw", Cause::kNoAnswer, true, 0, 300},
        {"ns_no_answer_cloud.raw", Cause::kNoAnswer, false, 0, 9},
        {"ns_server_error.raw", Cause::kServerError, true, 502, 40},
        {"ns_not_xiaozhi.raw", Cause::kNotXiaozhi, true, 0, 40},
        {"ns_tls.raw", Cause::kTls, false, 0, 0},
    };
    for (const auto& c : cases) {
        const std::string line = ScreenLine(c.cause, c.custom, c.http);
        const std::string retry = RetryLine(c.retry);
        ui.ShowNoServer(lv_screen_active(), line.c_str(), "Revísalo en el portal:", host,
                        qr, retry.c_str());
        advance(d, 50);
        dump(c.file);
    }
    const std::string wifi = ScreenLine(Cause::kNoWifi, true, 0);
    ui.ShowNoServer(lv_screen_active(), wifi.c_str(), "¿Cambiaste de red?",
                    "3 clics en PWR", nullptr, RetryLine(20).c_str());
    advance(d, 50);
    dump("ns_no_wifi_waveshare.raw");
    ui.ShowNoServer(lv_screen_active(), wifi.c_str(), "¿Cambiaste de red?",
                    "Reinícialo y espera 1 min", nullptr, RetryLine(20).c_str());
    advance(d, 50);
    dump("ns_no_wifi_diy.raw");
    // without the face (no memory for the GIF): the still heart
    ui.FreeNoServerFace();
    ui.ShowNoServer(lv_screen_active(), ScreenLine(Cause::kRefused, true, 0).c_str(), "Revísalo en el portal:", host,
                    qr, RetryLine(40).c_str());
    advance(d, 50);
    dump("ns_heart_fallback.raw");
    ui.SetNoServerFace(&latiddo_preview_sleepy);
    // the widths: the title's two lines, every cause, the other lines
    auto width = [](const lv_font_t* font, const std::string& text) {
        lv_obj_t* l = lv_label_create(lv_screen_active());
        lv_obj_set_style_text_font(l, font, 0);
        lv_label_set_text(l, text.c_str());
        lv_obj_update_layout(l);
        const int w = (int)lv_obj_get_width(l);
        lv_obj_delete(l);
        return w;
    };
    int widest = 0;
    for (const char* t : {"No encuentro", "mi servidor"}) {
        const int w = width(&font_noto_sans_basic_20_4, t);
        printf("width %3d  %s\n", w, t);
        widest = w > widest ? w : widest;
    }
    const Cause all[] = {Cause::kNoWifi, Cause::kNoInternet, Cause::kBadAddress, Cause::kBadPath, Cause::kRefused,
                         Cause::kNoAnswer, Cause::kServerError, Cause::kNotXiaozhi, Cause::kTls};
    std::vector<std::string> lines = {"Revísalo en el portal:", "latiddo-a1b2.local", "¿Cambiaste de red?",
                                      "3 clics en PWR", "Reinícialo y espera 1 min", RetryLine(300), RetryLine(0)};
    for (Cause c : all)
        for (bool custom : {false, true}) lines.push_back(ScreenLine(c, custom, 404));
    for (const auto& t : lines) {
        const int w = width(&font_noto_sans_basic_16_4, t);
        printf("width %3d  %s\n", w, t.c_str());
        widest = w > widest ? w : widest;
    }
    printf("widest %d (limit 224)\n", widest);
    // the screen's own pixels (the LVGL objects aside)
    ui.ShowNoServer(lv_screen_active(), "x", "x", "x", qr, "x");
    lv_obj_update_layout(lv_screen_active());
    uint8_t* qpx = nullptr;
    lv_image_dsc_t qd = {};
    const int side = LatiddoQrBuild(qr, 84, 3, 0, &qpx, &qd);
    printf("face %d B (%d px), QR %d px = %d B (%s)\n", LatiddoUi::kNoServerFacePx * LatiddoUi::kNoServerFacePx * 2,
           LatiddoUi::kNoServerFacePx, side, side * side * 2, qr);
    LatiddoQrFree(&qpx, &qd);
    return 0;
}
