// 0.6.2 previews: a habit's notice with its keys (latiddo-proto and latiddo-waveshare-154), the
// notice back after «En 15 min», «hoy no» in the lists, and the short confirmations at the bottom
// of the face (LatiddoDisplay::ShowConfirmation: the same label, drawn here as there).
//   python build.py LVGL_DIR FONTS_DIR v062_screens.cc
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

// As LatiddoDisplay::ConfirmTick
static lv_obj_t* Confirm(const char* text, bool band) {
    lv_obj_t* l = lv_label_create(lv_layer_top());
    lv_obj_set_style_text_font(l, &font_noto_sans_basic_16_4, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(0xFFB000), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(l, 240);
    lv_obj_set_style_pad_ver(l, 3, 0);
    lv_obj_set_pos(l, 0, 240 - 29);
    lv_label_set_long_mode(l, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_bg_color(l, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(l, band ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_label_set_text(l, text);
    return l;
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
    lv_image_set_src(face, &latiddo_preview_neutral);
    lv_label_set_text(status, "18:08");

    // ---- the notice and its keys
    LatiddoHabitUi::Notice n;
    n.name = "Meditar";
    n.time = "08:00";
    habit.ShowAlert(top, n, 1);
    draw(d, "a1_aviso_diy_si_no.raw");
    n = {};
    n.name = "Beber agua";
    n.time = "11:00";
    n.kind = 1;
    n.progress = "3/8";
    n.goal = "8 vasos";
    habit.ShowAlert(top, n, 2);
    draw(d, "a2_aviso_diy_cantidad.raw");
    n.vol_keys = true;
    habit.ShowAlert(top, n, 3);
    draw(d, "a3_aviso_waveshare_cantidad.raw");
    n = {};
    n.name = "Leer";
    n.time = "22:00";
    n.kind = 2;
    n.goal = "20 min";
    n.vol_keys = true;
    habit.ShowAlert(top, n, 4);
    draw(d, "a4_aviso_waveshare_duracion.raw");
    n = {};
    n.name = "Meditar";
    n.time = "18:08";
    n.snoozed = true;
    habit.ShowAlert(top, n, 5);
    draw(d, "a5_aviso_pospuesto_diy.raw");
    n.vol_keys = true;
    habit.ShowAlert(top, n, 6);
    draw(d, "a6_aviso_pospuesto_waveshare.raw");
    habit.ShowCelebration(top, "Meditar", "¡Hecho!", false, 4, 7);
    draw(d, "a7_hecho_sigue_igual.raw", 600);
    habit.Hide();

    // ---- «hoy no» in the lists
    LatiddoInfoHabits h;
    h.due = 3;
    h.done = 2;
    h.streak = 0;
    h.left = "Hoy no: 1";
    info.ShowHabits(scr, h);
    draw(d, "b1_info_habitos_hoy_no.raw");
    LatiddoInfoHabitList list;
    list.rows = {{"Meditar", "hoy no", false, true}, {"Beber agua", "3/8", false, false},
                 {"Vitaminas", "09:30", true, false}, {"Gimnasio", "19:00", false, false}};
    info.ShowHabitList(scr, list);
    draw(d, "b2_info_hoy_lista.raw");
    info.Clear();

    // ---- the confirmations at the bottom of the face
    const char* texts[] = {"+1 · 4/8", "Vale, hoy no", "En 15 min te lo recuerdo", "Cuenta atrás parada",
                           "Volumen 60 %", "Modo silencio: 60 min"};
    const char* files[] = {"c1_mas_uno.raw", "c2_vale_hoy_no.raw", "c3_en_15_min.raw", "c4_cuenta_atras_parada.raw",
                           "c5_volumen.raw", "c6_silencio.raw"};
    for (int i = 0; i < 6; i++) {
        lv_obj_t* c = Confirm(texts[i], false);
        draw(d, files[i]);
        lv_obj_delete(c);
    }
    // over the flight band: a dark background
    lv_image_set_src(face, &latiddo_preview_descanso);
    lv_label_set_text(status, "09:10 · Modo viaje");
    flight.ShowBand(scr, {"Faltan 1 h 20 min", "Clic: respirar · Doble: anclarme", 520});
    lv_obj_t* c = Confirm("Cargando 80 %", true);
    draw(d, "c7_sobre_banda_viaje.raw");
    lv_obj_delete(c);
    return 0;
}
