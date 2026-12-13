// «Reflejos» previews (the race start, 0.6.13): LatiddoGameUi in every state, with the three boards' keys.
//   python build.py LVGL_DIR FONTS_DIR game_screens.cc
#include <cstdint>
#include <cstdio>

#include "latiddo_game_ui.h"
#include "latiddo_info_ui.h"
#include "lvgl.h"

LV_FONT_DECLARE(font_noto_sans_basic_16_4);
LV_FONT_DECLARE(font_noto_sans_basic_20_4);
LV_FONT_DECLARE(font_noto_sans_basic_30_4);
LV_FONT_DECLARE(latiddo_font_segments_52);
LV_FONT_DECLARE(latiddo_font_pct_26);
LV_FONT_DECLARE(latiddo_font_bold_17);

using latiddo_game_rules::State;
using latiddo_game_rules::View;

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
static void draw(lv_display_t* d, const char* name, uint32_t ms = 50) {
    for (uint32_t t = 0; t < ms; t += 10) {
        g_ms += 10;
        lv_timer_handler();
    }
    lv_obj_invalidate(lv_screen_active());
    lv_obj_invalidate(lv_layer_top());
    lv_refr_now(d);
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
    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_black(), 0);
    const LatiddoInfoFonts fonts{&latiddo_font_segments_52, &lv_font_montserrat_40, &latiddo_font_pct_26,
                                 &latiddo_font_bold_17, &font_noto_sans_basic_16_4,
                                 &font_noto_sans_basic_20_4, &font_noto_sans_basic_30_4, &lv_font_montserrat_14};
    LatiddoGameUi game(fonts);
    using K = latiddo_menu::Keys;
    // pwr: the Waveshare's PWR, else the DIY's drawn «●» (kVolume) or «Clic» (kOneButton)
    auto shot = [&](const char* file, State s, int lights, int ms, int best, bool record, K keys, bool pwr,
                    uint32_t anim_ms = 50) {
        View v;
        v.state = s;
        v.lights = lights;
        v.ms = ms;
        v.best = best;
        v.record = record;
        v.shown = s == State::kGo;
        game.SetPowerKey(pwr);
        game.Show(lv_layer_top(), v, keys);
        draw(d, file, anim_ms);
    };
    shot("f1_inicio_waveshare.raw", State::kStart, 0, -1, 280, false, K::kVolume, true);
    shot("f1_inicio_diy_3_botones.raw", State::kStart, 0, -1, 280, false, K::kVolume, false);
    shot("f1_inicio_diy_1_boton.raw", State::kStart, 0, -1, 280, false, K::kOneButton, false);
    shot("f2_luces_2.raw", State::kLights, 2, -1, 280, false, K::kVolume, true);
    shot("f3_luces_5.raw", State::kLights, 5, -1, 280, false, K::kVolume, true);
    shot("f4_apagadas.raw", State::kGo, 0, -1, 280, false, K::kVolume, true);
    shot("f5_tiempo_waveshare.raw", State::kResult, 0, 312, 280, false, K::kVolume, true);
    shot("f6_record_waveshare.raw", State::kResult, 0, 251, 251, true, K::kVolume, true, 140);
    shot("f7_salida_en_falso_waveshare.raw", State::kEarly, 0, -1, 280, false, K::kVolume, true);
    shot("f8_lento_waveshare.raw", State::kSlow, 0, -1, 280, false, K::kVolume, true);
    shot("f9_tiempo_diy_1_boton.raw", State::kResult, 0, 1234, 280, false, K::kOneButton, false);
    shot("f10_salida_en_falso_diy_3.raw", State::kEarly, 0, -1, 280, false, K::kVolume, false);
    return 0;
}
