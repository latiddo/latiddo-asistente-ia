// Renders the habits' screens (the info screen «Hábitos», the notice and its celebration) and the
// calm flight mode (its band on the calm face, a notice, the breathing, the landing), with the same
// code as the robot (latiddo_info_ui.cc, latiddo_modes_ui.cc), into raw RGB565 files:
//   python gen_faces.py && python build.py LVGL_DIR FONTS_DIR modes_screens.cc
// The faces are single frames of the GIFs (the robot plays them). The top bar is a stand-in with
// the robot's colours and font.
#include <cstdint>
#include <cstdio>

#include "latiddo_info_ui.h"
#include "latiddo_modes_ui.h"
#include "lvgl.h"

LV_FONT_DECLARE(font_noto_sans_basic_16_4);
LV_FONT_DECLARE(font_noto_sans_basic_20_4);
LV_FONT_DECLARE(font_noto_sans_basic_30_4);
LV_FONT_DECLARE(latiddo_font_segments_52);
LV_FONT_DECLARE(latiddo_font_pct_26);
LV_FONT_DECLARE(latiddo_font_bold_17);
LV_IMAGE_DECLARE(latiddo_preview_neutral);
LV_IMAGE_DECLARE(latiddo_preview_descanso);
LV_IMAGE_DECLARE(latiddo_preview_bloque_hecho);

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
// Let `ms` pass (animations and timers run), then draw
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
    lv_obj_t* scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
    lv_obj_t* face = lv_image_create(scr);
    lv_obj_set_pos(face, 0, 0);
    // The robot's top bar: amber at 17 % over black, amber text (LatiddoDisplay::ApplyLatiddoBars)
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
    LatiddoInfoUi info(fonts);
    LatiddoHabitUi habit(fonts);
    LatiddoFlightUi flight(fonts);
    lv_obj_t* top = lv_layer_top();

    // ---- habits
    lv_image_set_src(face, &latiddo_preview_neutral);
    lv_label_set_text(status, "08:00");
    LatiddoInfoHabits h;
    h.due = 5;
    h.done = 3;
    h.streak = 4;
    h.left = "Te quedan 2";
    info.ShowHabits(scr, h);
    draw(d, "habitos_info.raw");
    h.done = 5;
    h.streak = 5;
    h.left = "¡Todo hecho!";
    info.ShowHabits(scr, h);
    draw(d, "habitos_info_todo.raw");
    LatiddoInfoHabitList list;
    list.rows = {{"Meditar", "08:00", true}, {"Beber agua", "3/8", false}, {"Vitaminas", "09:30", true},
                 {"Gimnasio", "19:00", false}, {"Leer", "20 min", false}};
    info.ShowHabitList(scr, list);
    draw(d, "habitos_info_hoy.raw");
    info.Clear();

    LatiddoHabitUi::Notice n;
    n.name = "Meditar";
    n.time = "08:00";
    habit.ShowAlert(top, n, 1);
    draw(d, "habito_aviso_si_no.raw");
    n = {};
    n.name = "Beber agua";
    n.time = "11:00";
    n.kind = 1;
    n.progress = "3/8";
    n.goal = "8 vasos";
    habit.ShowAlert(top, n, 2);
    draw(d, "habito_aviso_cantidad.raw");
    n = {};
    n.name = "Leer";
    n.time = "22:00";
    n.kind = 2;
    n.goal = "20 min";
    habit.ShowAlert(top, n, 3);
    draw(d, "habito_aviso_duracion.raw");
    habit.ShowCelebration(top, "Beber agua", "+1 · 4/8", false, 4, 4);
    draw(d, "habito_mas_uno.raw", 600);
    habit.ShowCelebration(top, "Meditar", "¡Hecho!", false, 4, 5);
    draw(d, "habito_hecho.raw", 600);
    habit.ShowTimer(top, "Leer", 14 * 60 + 32, 20 * 60);
    draw(d, "habito_cuenta_atras.raw");
    habit.ShowCelebration(top, "", "", true, 5, 6);
    draw(d, "habito_dia_completo.raw", 450);
    habit.Hide();

    // ---- flight
    lv_image_set_src(face, &latiddo_preview_descanso);
    lv_label_set_text(status, "09:10 · Modo viaje");
    flight.ShowAsk(scr, "2 h 45 min");
    draw(d, "viaje_0_pregunta_5_clics.raw");
    flight.HideAsk();
    flight.ShowBand(scr, {"Viaje · 2 h 45 min", "Clic: respirar · Doble: anclarme\nMantén PLUS: despegamos", -1});
    draw(d, "viaje_1_antes.raw");
    flight.ShowBand(scr, {"+10 min", "Clic: respirar · Doble: anclarme\nMantén PLUS: despegamos", -1});
    draw(d, "viaje_1_antes_mas_10.raw");
    flight.ShowGuide(scr, latiddo_flight_rules::Guide::kTakeoff, 1, "Faltan 2 h 05");
    draw(d, "viaje_2_despegue.raw");
    flight.HideGuide();
    lv_label_set_text(status, "10:30 · Modo viaje");
    flight.ShowBand(scr, {"Faltan 1 h 20 min", "Clic: respirar · Doble: anclarme\n3 clics: turbulencia · PLUS +10", 500});
    draw(d, "viaje_3_cuenta_atras.raw");
    flight.ShowBand(scr, {"+10 min", "Clic: respirar · Doble: anclarme\n3 clics: turbulencia · PLUS +10", 460});
    draw(d, "viaje_3_mas_10_min.raw");
    LatiddoFlightUi::Band approx{"Faltan 1 h 05 min", "Clic: respirar · Doble: anclarme\n3 clics: turbulencia · PLUS +10", 560};
    approx.approx = true;
    flight.ShowBand(scr, approx);
    draw(d, "viaje_3_aproximado.raw");
    for (int step = 0; step < latiddo_flight_rules::kTurbulenceSteps; step++) {
        flight.ShowTurbulence(scr, step);
        char name[40];
        snprintf(name, sizeof(name), "viaje_turbulencia_%d.raw", step + 1);
        draw(d, name);
    }
    flight.HideTurbulence();

    flight.ShowNotice(scr, "Es normal oír", "un zumbido bajo las alas: salen los flaps para ir más despacio.", 1);
    draw(d, "viaje_4_aviso_flaps.raw");
    flight.ShowNotice(scr, "Es normal notar", "un toque al tocar tierra y un rugido: los motores ayudan a frenar.", 2);
    draw(d, "viaje_4_aviso_frenada.raw");
    flight.HideNotice();

    using latiddo_flight_rules::Rhythm;
    flight.ShowBreath(scr, Rhythm::k46, 1500, 120);
    draw(d, "viaje_respira_inspira.raw");
    flight.HideBreath();
    flight.ShowBreath(scr, Rhythm::k46, 5200, 120);
    draw(d, "viaje_respira_suelta.raw");
    flight.HideBreath();
    flight.ShowBreath(scr, Rhythm::kBox, 5200, 120);
    draw(d, "viaje_respira_caja_manten.raw");
    flight.HideBreath();

    for (int step = 0; step <= latiddo_flight_rules::kAnchorSteps; step++) {
        flight.ShowAnchor(scr, step, step < latiddo_flight_rules::kAnchorSteps ? latiddo_flight_rules::Anchor(step).count : 0);
        char name[40];
        snprintf(name, sizeof(name), "viaje_anclarme_%d.raw", step + 1);
        draw(d, name);
    }
    flight.HideAnchor();

    lv_image_set_src(face, &latiddo_preview_bloque_hecho);
    lv_label_set_text(status, "11:50 · Modo viaje");
    flight.ShowBand(scr, {"Ya estás en tierra", "¡Buen viaje!", 1000});
    draw(d, "viaje_5_ya_en_tierra.raw");
    lv_image_set_src(face, &latiddo_preview_descanso);
    flight.ShowBand(scr, {"En tierra", "Mantén pulsado 3 s para salir", -1});
    draw(d, "viaje_5_en_tierra.raw");

    // ---- «¿Cambiar de servidor?» (latiddo_server, 0.6.20): over the standby face
    flight.HideBand();
    lv_image_set_src(face, &latiddo_preview_neutral);
    lv_label_set_text(status, "10:30");
    LatiddoServerUi server(fonts);
    server.Show(lv_layer_top(), "192.168.1.20:8003", true, 30);
    draw(d, "servidor_pregunta_en_casa.raw");
    server.Show(lv_layer_top(), "ota.un-servidor-con-un-nombre-muy-largo.example.com:8003", false, 7);
    draw(d, "servidor_pregunta_nombre_largo.raw");
    server.Hide();
    draw(d, "servidor_sin_pregunta.raw");
    return 0;
}
