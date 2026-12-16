// Renders self.screen.draw's templates (latiddo_draw_rules + latiddo_draw_ui, 0.6.31) for a list
// of calls, long texts included, on one 240x240 RGB565 canvas, into raw files (draw_NN.raw).
// A refused call prints its error instead.
#include <cstdint>
#include <cstdio>
#include "lvgl.h"
#include "latiddo_draw_rules.h"
#include "latiddo_draw_ui.h"

LV_FONT_DECLARE(font_noto_sans_basic_16_4);
LV_FONT_DECLARE(font_noto_sans_basic_20_4);
LV_FONT_DECLARE(font_noto_sans_basic_30_4);

static uint32_t g_ms = 0;
static uint16_t fb[240 * 240];
static uint16_t buf[240 * 240];
static uint8_t canvas_buf[240 * 240 * 2];
static uint32_t tick() { return g_ms; }
static void flush(lv_display_t* d, const lv_area_t* a, uint8_t* px) {
    const uint16_t* p = (const uint16_t*)px;
    for (int y = a->y1; y <= a->y2; y++)
        for (int x = a->x1; x <= a->x2; x++) fb[y * 240 + x] = *p++;
    lv_display_flush_ready(d);
}

struct Call { const char* tipo; const char* datos; const char* titulo; };

static const Call kCalls[] = {
    {"triangulo", "3;4;5", "Pitágoras"},
    {"angulos", "agudo;recto;obtuso;llano", "Tipos de ángulo"},
    {"triangulo", "4;5;7,5", "Triángulo obtusángulo y escaleno"},
    {"angulos", "30;200;360", "Ángulos en grados"},
    {"fraccion", "3/4", "Tres cuartos"},
    {"fraccion", "5/12", ""},
    {"barras", "Lunes:3;Martes:5;Miérc.:2,5", "Horas de estudio"},
    {"barras", "Mercadona:23,5;Carrefour:18;El Corte Inglés:42;Lidl:12;Aldi:9;Alcampo:15", "Gasto del mes (euros)"},
    {"tiempo", "1492:Colón llega a América;1789:Revolución francesa;1914:Primera Guerra Mundial;"
               "1969:El ser humano pisa la Luna;2007:Llega el primer iPhone", "Historia"},
    {"pasos", "Evaporación;Condensación;Precipitación;Escorrentía hacia el mar y los ríos;Infiltración",
     "El ciclo del agua"},
    {"formula", "E=mc^2;F=m·a;a^2+b^2=c^2", "Física"},
    {"formula", "x = (-b ± √(b^2-4ac)) / 2a", "Ecuación de segundo grado"},
    {"triangulo", "1;2;9", "No es un triángulo"},
};

int main() {
    lv_init();
    lv_tick_set_cb(tick);
    lv_display_t* d = lv_display_create(240, 240);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(d, buf, nullptr, 240 * 20 * 2, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d, flush);
    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_black(), 0);
    lv_obj_t* canvas = lv_canvas_create(lv_screen_active());
    lv_canvas_set_buffer(canvas, canvas_buf, 240, 240, LV_COLOR_FORMAT_RGB565);

    const latiddo_draw_ui::Fonts fonts{&font_noto_sans_basic_16_4, &font_noto_sans_basic_20_4,
                                       &font_noto_sans_basic_30_4};
    const auto metrics = latiddo_draw_ui::MakeMetrics(fonts);
    int n = 0;
    for (const auto& c : kCalls) {
        n++;
        const auto drawing = latiddo_draw_rules::Layout(c.tipo, c.datos, c.titulo, metrics);
        printf("call %02d %s «%s» «%s»: %zu primitives%s%s\n", n, c.tipo, c.datos, c.titulo, drawing.prims.size(),
               drawing.error.empty() ? "" : ", error: ", drawing.error.c_str());
        for (const auto& p : drawing.prims) {
            if (p.kind == latiddo_draw_rules::Kind::kText) {
                printf("    text %d px in %d: «%s»\n", p.size, p.w, p.text.c_str());
            }
        }
        if (!drawing.error.empty()) continue;
        lv_layer_t layer;
        lv_canvas_init_layer(canvas, &layer);
        latiddo_draw_ui::Paint(&layer, drawing, fonts);
        lv_canvas_finish_layer(canvas, &layer);
        lv_obj_invalidate(lv_screen_active());
        lv_refr_now(d);
        char name[32];
        snprintf(name, sizeof(name), "draw_%02d.raw", n);
        FILE* f = fopen(name, "wb");
        fwrite(fb, 2, 240 * 240, f);
        fclose(f);
        printf("wrote %s\n", name);
    }
    return 0;
}
