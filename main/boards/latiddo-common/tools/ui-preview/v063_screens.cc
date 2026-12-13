// 0.6.3 previews: the travel mode's menu of boxes (LatiddoMenuUi, the same views the firmware builds
// from latiddo_flight_rules) for both boards' keys, and the hints of its screens.
//   python build.py LVGL_DIR FONTS_DIR v063_screens.cc
#include <cstdint>
#include <cstdio>

#include "latiddo_flight_rules.h"
#include "latiddo_info_ui.h"
#include "latiddo_menu_ui.h"
#include "latiddo_modes_ui.h"
#include "lvgl.h"

LV_FONT_DECLARE(font_noto_sans_basic_16_4);
LV_FONT_DECLARE(font_noto_sans_basic_20_4);
LV_FONT_DECLARE(font_noto_sans_basic_30_4);
LV_FONT_DECLARE(latiddo_font_segments_52);
LV_FONT_DECLARE(latiddo_font_pct_26);
LV_FONT_DECLARE(latiddo_font_bold_17);
LV_IMAGE_DECLARE(latiddo_preview_descanso);

namespace rules = latiddo_flight_rules;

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

// The view the firmware builds (LatiddoDisplay::ShowFlightMenu from latiddo_flight::GetView)
static LatiddoMenuView View(rules::Menu m, int ticket, int64_t left_s, int progress, bool approx, int selected,
                            latiddo_menu::Keys keys, rules::Resume resume = {}) {
    LatiddoMenuView v;
    v.icon = m == rules::Menu::kConfirmExit || m == rules::Menu::kLandingAsk ? LatiddoMenuView::Icon::kNone
                                                                             : LatiddoMenuView::Icon::kPlane;
    v.status_color = m == rules::Menu::kConfirmExit || m == rules::Menu::kLandingAsk ? LatiddoMenuUi::kAmber
                                                                                     : LatiddoFlightUi::kCyan;
    v.status = rules::MenuStatus(m, ticket, left_s);
    v.approx = m == rules::Menu::kFlying && approx;
    v.progress = m == rules::Menu::kFlying ? progress : -1;
    for (rules::Item i : rules::MenuItems(m, resume)) {
        v.items.push_back(rules::ItemText(i, ticket));
    }
    v.nav = latiddo_menu::Nav{0, 0};
    latiddo_menu::Move(&v.nav, static_cast<int>(v.items.size()), selected, false);
    v.keys = keys;
    return v;
}

int main() {
    lv_init();
    lv_tick_set_cb(tick);
    lv_display_t* d = lv_display_create(240, 240);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(d, buf, nullptr, 240 * 20 * 2, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d, flush);
    lv_obj_t* scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
    lv_obj_t* face = lv_image_create(scr);
    lv_obj_set_pos(face, 0, 0);
    lv_image_set_src(face, &latiddo_preview_descanso);
    lv_obj_t* bar = lv_obj_create(scr);
    lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar, 240, 24);
    lv_obj_set_style_bg_color(bar, lv_color_hex(0x2B1E00), 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_t* status = lv_label_create(bar);
    lv_obj_set_style_text_font(status, &font_noto_sans_basic_16_4, 0);
    lv_obj_set_style_text_color(status, lv_color_hex(0xFFB000), 0);
    lv_obj_align(status, LV_ALIGN_CENTER, 0, 0);

    const LatiddoInfoFonts fonts{&latiddo_font_segments_52, &lv_font_montserrat_40, &latiddo_font_pct_26,
                                 &latiddo_font_bold_17, &font_noto_sans_basic_16_4,
                                 &font_noto_sans_basic_20_4, &font_noto_sans_basic_30_4, &lv_font_montserrat_14};
    LatiddoMenuUi menu(fonts);
    LatiddoFlightUi flight(fonts);
    using K = latiddo_menu::Keys;
    using M = rules::Menu;

    struct Shot {
        const char* file;
        const char* bar;
        M m;
        int ticket;
        int64_t left_s;
        int progress;
        bool approx;
        int selected;
        K keys;
    };
    const Shot shots[] = {
        {"m01_activar_waveshare.raw", "09:10", M::kAsk, 120, 0, -1, false, 0, K::kVolume},
        {"m02_activar_diy_mas10.raw", "09:10", M::kAsk, 130, 0, -1, false, 1, K::kOneButton},
        {"m03_antes_waveshare.raw", "09:10 · Modo viaje", M::kReady, 145, 0, -1, false, 0, K::kVolume},
        {"m04_antes_diy_despegamos.raw", "09:10 · Modo viaje", M::kReady, 145, 0, -1, false, 0, K::kOneButton},
        {"m05_vuelo_waveshare.raw", "10:35 · Modo viaje", M::kFlying, 145, 80 * 60, 380, false, 0, K::kVolume},
        {"m06_vuelo_mas10_desplazado.raw", "10:35 · Modo viaje", M::kFlying, 145, 80 * 60, 380, false, 3, K::kVolume},
        {"m07_vuelo_aprox_salir_diy.raw", "10:35 · Modo viaje", M::kFlying, 145, 62 * 60, 520, true, 5, K::kOneButton},
        {"m08_salir_si_no.raw", "10:35 · Modo viaje", M::kConfirmExit, 145, 0, -1, false, 1, K::kVolume},
        {"m09_en_tierra.raw", "12:40 · Modo viaje", M::kLanded, 145, 0, -1, false, 0, K::kVolume},
        {"m10_en_tierra_diy.raw", "12:40 · Modo viaje", M::kLanded, 145, 0, -1, false, 0, K::kOneButton},
        {"m11_respirar_ritmos_waveshare.raw", "10:35 · Modo viaje", M::kRhythm, 145, 0, -1, false, 1, K::kVolume},
        {"m12_respirar_ritmos_diy.raw", "10:35 · Modo viaje", M::kRhythm, 145, 0, -1, false, 3, K::kOneButton},
        {"m13_vuelo_aterrizaje.raw", "10:35 · Modo viaje", M::kFlying, 145, 25 * 60, 820, false, 3, K::kVolume},
    };
    for (const Shot& s : shots) {
        lv_label_set_text(status, s.bar);
        menu.Show(scr, View(s.m, s.ticket, s.left_s, s.progress, s.approx, s.selected, s.keys));
        draw(d, s.file);
    }
    // 0.6.5b: «¿Empezamos el aterrizaje?», «Seguir despegue», «Seguir aterrizaje»
    lv_label_set_text(status, "11:40 · Modo viaje");
    menu.Show(scr, View(M::kLandingAsk, 145, 20 * 60, 820, false, 0, K::kVolume));
    draw(d, "n1_aterrizaje_pregunta_waveshare.raw");
    menu.Show(scr, View(M::kLandingAsk, 145, 20 * 60, 820, false, 0, K::kOneButton));
    draw(d, "n2_aterrizaje_pregunta_diy.raw");
    lv_label_set_text(status, "10:05 · Modo viaje");
    menu.Show(scr, View(M::kFlying, 145, 110 * 60, 120, false, 0, K::kVolume, rules::Resume{true, false}));
    draw(d, "n3_seguir_despegue.raw");
    lv_label_set_text(status, "11:50 · Modo viaje");
    menu.Show(scr, View(M::kFlying, 145, 12 * 60, 900, false, 3, K::kVolume, rules::Resume{false, true}));
    draw(d, "n4_seguir_aterrizaje.raw");
    menu.Hide();

    // the screens of the travel mode, with the hints of each board's keys
    lv_label_set_text(status, "10:35 · Modo viaje");
    flight.SetKeys(K::kVolume);
    flight.ShowAnchor(scr, 0, 5);
    draw(d, "s01_anclarme_waveshare.raw");
    flight.ShowAnchor(scr, 0, 2);
    draw(d, "s01b_anclarme_waveshare_quedan_2.raw");
    flight.HideAnchor();
    flight.SetKeys(K::kOneButton);
    flight.ShowAnchor(scr, 1, 4);
    draw(d, "s02_anclarme_diy.raw");
    flight.ShowAnchor(scr, 5, 0);
    draw(d, "s02b_anclarme_fin_diy.raw");
    flight.HideAnchor();
    flight.ShowTurbulence(scr, 2);
    draw(d, "s03_turbulencia_diy.raw");
    flight.HideTurbulence();
    // the take-off and the landing, step by step (0.6.4): every step, Waveshare's keys; the first
    // of each with the one button's
    flight.SetKeys(K::kVolume);
    for (int i = 0; i < rules::GuideSteps(rules::Guide::kTakeoff); i++) {
        char name[48];
        snprintf(name, sizeof(name), "g_despegue_%d.raw", i + 1);
        flight.ShowGuide(scr, rules::Guide::kTakeoff, i, "Faltan 2 h " + std::to_string(25 - i));
        draw(d, name);
    }
    for (int i = 0; i < rules::GuideSteps(rules::Guide::kLanding); i++) {
        char name[48];
        snprintf(name, sizeof(name), "g_aterrizaje_%d.raw", i + 1);
        flight.ShowGuide(scr, rules::Guide::kLanding, i, i < 5 ? "Faltan " + std::to_string(20 - 4 * i) + " min" : std::string("Aterrizando"));
        draw(d, name);
    }
    flight.SetKeys(K::kOneButton);
    flight.ShowGuide(scr, rules::Guide::kTakeoff, 0, "Faltan 2 h 25");
    draw(d, "g_despegue_1_diy.raw");
    flight.HideGuide();
    // a step's breaths: the breathing screen, 3 breaths, «Seguir»
    flight.ShowBreath(scr, rules::Rhythm::k46, 2500, 3 * rules::CycleSeconds(rules::Rhythm::k46), true);
    draw(d, "g_despegue_3_respira.raw");
    flight.HideBreath();
    // 0.6.5: «Respirar» with its bar («Volver»), both boards; Turbulencia on the Waveshare
    flight.SetKeys(K::kVolume);
    flight.ShowBreath(scr, rules::Rhythm::k46, 2500, 120);
    draw(d, "b1_respirar_waveshare.raw");
    flight.HideBreath();
    flight.SetKeys(K::kOneButton);
    flight.ShowBreath(scr, rules::Rhythm::k46, 6500, 120);
    draw(d, "b2_respirar_diy.raw");
    flight.HideBreath();
    flight.SetKeys(K::kVolume);
    flight.ShowTurbulence(scr, 0);
    draw(d, "b3_turbulencia_waveshare.raw");
    flight.HideTurbulence();
    // 0.6.5: the congratulations, the happy face (bloque_hecho) and the band
    LV_IMAGE_DECLARE(latiddo_preview_bloque_hecho);
    lv_image_set_src(face, &latiddo_preview_bloque_hecho);
    for (rules::Guide g : {rules::Guide::kTakeoff, rules::Guide::kLanding}) {
        const rules::Celebration c = rules::CelebrationOf(g);
        flight.ShowBand(scr, LatiddoFlightUi::Band{c.title, c.text, -1});
        draw(d, g == rules::Guide::kTakeoff ? "c1_felicitacion_despegue.raw" : "c2_felicitacion_aterrizaje.raw", 300);
    }
    flight.HideBand();
    return 0;
}
