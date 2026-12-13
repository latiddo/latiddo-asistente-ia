// Renders the info screens of the double press (latiddo_info_ui.cc, the same code as the robot)
// into raw RGB565 files, with sample data: python build.py LVGL_DIR FONTS_DIR info_screens.cc
// The status icons are LVGL's own symbols here (the robot uses its Material Symbols font).
#include <cstdint>
#include <cstdio>

#include "latiddo_info_ui.h"
#include "lvgl.h"

LV_FONT_DECLARE(font_noto_sans_basic_16_4);
LV_FONT_DECLARE(font_noto_sans_basic_20_4);
LV_FONT_DECLARE(font_noto_sans_basic_30_4);
LV_FONT_DECLARE(latiddo_font_segments_52);
LV_FONT_DECLARE(latiddo_font_pct_26);
LV_FONT_DECLARE(latiddo_font_bold_17);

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
static void draw(lv_display_t* d, const char* name) {
    g_ms += 50;
    lv_timer_handler();
    lv_obj_invalidate(lv_screen_active());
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
    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_hex(0x203040), 0);  // shows any gap

    LatiddoInfoUi ui(LatiddoInfoFonts{&latiddo_font_segments_52, &lv_font_montserrat_40, &latiddo_font_pct_26,
                                      &latiddo_font_bold_17, &font_noto_sans_basic_16_4,
                                      &font_noto_sans_basic_20_4, &font_noto_sans_basic_30_4,
                                      &lv_font_montserrat_14});
    lv_obj_t* s = lv_screen_active();

    LatiddoInfoHome home;
    home.city = "Madrid";
    home.wifi = LV_SYMBOL_WIFI;
    home.battery = LV_SYMBOL_BATTERY_3;
    home.hours = "20";
    home.minutes = "31";
    home.date = "20/11/2026";
    home.day = "vie";
    home.weather = true;
    home.icon = &latiddo_wx_partly_day;
    home.state = "Nubes";
    home.max = "Máx 18°";
    home.feels = "Sensación 10°";
    home.temp = "14°";
    home.temp_fill = 48;
    home.hum = "81 %";
    home.hum_fill = 81;
    home.claude = 20;
    ui.ShowHome(s, home);
    draw(d, "info_inicio.raw");

    LatiddoInfoHome bare = home;
    bare.city.clear();
    bare.weather = false;
    ui.ShowHome(s, bare);
    draw(d, "info_inicio_sin_ciudad.raw");

    bare.claude = -1;
    ui.ShowHome(s, bare);
    draw(d, "info_inicio_sin_ciudad_ni_claude.raw");

    // 0.6.2: no city and the zone «Automática»: the hint
    bare.city_hint = true;
    bare.claude = 20;
    ui.ShowHome(s, bare);
    draw(d, "info_inicio_aviso_ciudad.raw");
    bare.claude = -1;
    ui.ShowHome(s, bare);
    draw(d, "info_inicio_aviso_ciudad_sin_claude.raw");

    LatiddoInfoHome rain = home;
    rain.city = "San Sebastián de los Reyes";
    rain.icon = &latiddo_wx_rain;
    rain.state = "Lluvia";
    rain.max = "Máx 2°";
    rain.feels = "Sensación -7°";
    rain.temp = "-3°";
    rain.temp_fill = 14;
    rain.hum = "96 %";
    rain.hum_fill = 96;
    rain.hours = "07";
    rain.minutes = "05";
    rain.day = "mié";
    rain.claude = 100;
    ui.ShowHome(s, rain);
    draw(d, "info_inicio_lluvia.raw");

    LatiddoInfoReminder r;
    r.any = true;
    r.time = "18:30";
    r.text = "Llamar a mamá para lo de la cena del sábado";
    r.day = "hoy";
    r.more = "y 2 más";
    ui.ShowReminder(s, r);
    draw(d, "info_recordatorio.raw");

    LatiddoInfoReminder one;
    one.any = true;
    one.time = "09:00";
    one.text = "Cita del médico";
    one.day = "mañana";
    ui.ShowReminder(s, one);
    draw(d, "info_recordatorio_uno.raw");

    ui.ShowReminder(s, LatiddoInfoReminder{});
    draw(d, "info_sin_recordatorios.raw");

    LatiddoInfoClaude c;
    c.live = true;
    c.session = 20;
    c.week = 35;
    c.session_reset = "1h 05m";
    c.week_when = "lun 02:00";
    c.week_reset = "3d 16h";  // 0.6.14: a countdown
    c.fable = 0;
    ui.ShowClaude(s, c);
    draw(d, "info_claude.raw");

    LatiddoInfoClaude old = c;
    old.live = false;
    old.age = "hace 12 min";
    old.session = 87;
    old.week = 100;
    old.session_reset = "45m";
    old.week_when = "sáb 10:00";
    old.week_reset = "16h 20m";
    old.fable = -1;
    ui.ShowClaude(s, old);
    draw(d, "info_claude_sin_fable.raw");

    LatiddoInfoClaude f = c;
    f.fable = 64;
    f.session = 5;
    ui.ShowClaude(s, f);
    draw(d, "info_claude_fable.raw");

    // 0.6.14: as the Pulse, with Fable and without, Claude Code working and not
    LatiddoClaudeUi cc(LatiddoInfoFonts{&latiddo_font_segments_52, &lv_font_montserrat_40, &latiddo_font_pct_26,
                                        &latiddo_font_bold_17, &font_noto_sans_basic_16_4,
                                        &font_noto_sans_basic_20_4, &font_noto_sans_basic_30_4,
                                        &lv_font_montserrat_14});
    LatiddoInfoClaude p = c;
    p.session = 8;
    p.week = 21;
    p.session_reset = "1h 05m";
    p.week_when = "lun 02:00";
    p.week_reset = "3d 16h";
    for (int fable : {64, -1}) {
        p.fable = fable;
        for (bool working : {false, true}) {
            ui.ShowClaude(s, p);
            cc.ShowWorking(lv_layer_top(), working);
            char name[64];
            snprintf(name, sizeof(name), "pulse_%s_%s.raw", fable >= 0 ? "fable" : "sin_fable",
                     working ? "trabajando" : "quieto");
            draw(d, name);
        }
    }
    cc.ShowWorking(lv_layer_top(), false);

    // 0.6.15 (bridge 1.4): the project of the one session working, cut with dots when long; with
    // two or more, how many
    // the Claude screen, with Fable and without (its own row under Fable)
    const struct {
        int count;
        const char* project;
        const char* file;
    } lines[] = {{1, "", "cc15_trabajando"},
                 {1, "latiddo-web", "cc15_trabajando_proyecto"},
                 {1, "un-proyecto-de-nombre-muy-largo", "cc15_trabajando_proyecto_largo"},
                 {1, "año-señal ñandú", "cc15_trabajando_proyecto_acentos"},
                 {2, "", "cc15_dos_trabajando"}};
    for (int fable : {64, -1}) {
        p.fable = fable;
        for (const auto& l : lines) {
            ui.ShowClaude(s, p);
            cc.ShowWorking(lv_layer_top(), true, l.count, l.project);
            char name[96];
            snprintf(name, sizeof(name), "%s_%s.raw", l.file, fable >= 0 ? "fable" : "sin_fable");
            draw(d, name);
        }
    }
    cc.ShowWorking(lv_layer_top(), false);

    // «Portal» (0.6.18): «¿cuál es tu IP?»; a usual IP and the longest one
    LatiddoInfoPortal portal;
    portal.url = "http://192.168.1.115/";
    portal.ip = "192.168.1.115";
    portal.name = "latiddo-a1b2.local";
    ui.ShowPortal(s, portal);
    draw(d, "info_portal.raw");
    LatiddoInfoPortal widest;
    widest.url = "http://192.168.100.200/";
    widest.ip = "192.168.100.200";
    widest.name = "latiddo-a1b2.local";
    ui.ShowPortal(s, widest);
    draw(d, "info_portal_larga.raw");

    // 0.6.22: the whole shopping list, in pages grouped by store (mark 5: a store's name)
    LatiddoInfoShopping p1;
    p1.title = "Lista de la compra";
    p1.note = "23 cosas · 1/4";
    p1.rows = {{"Mercadona · 3", "", 5}, {"leche", "", 0}, {"huevos", "", 0},
               {"pan de molde integral sin corteza", "", 0}, {"Lidl · 1", "", 5}, {"detergente", "", 0}};
    ui.ShowShopping(s, p1);
    draw(d, "info_lista_p1.raw");
    LatiddoInfoShopping p2;
    p2.title = "Lista de la compra";
    p2.note = "23 cosas · 2/4";
    p2.rows = {{"Carrefour (sigue)", "", 5}, {"lejía", "", 0}, {"papel de cocina", "", 0},
               {"esponjas", "", 0}, {"bolsas de basura", "", 0}, {"suavizante", "", 0}};
    ui.ShowShopping(s, p2);
    draw(d, "info_lista_sigue.raw");
    LatiddoInfoShopping p3;
    p3.title = "Lista de la compra";
    p3.note = "4 cosas";
    p3.rows = {{"leche", "", 0}, {"huevos", "", 0}, {"pan", "", 0}, {"tomates", "", 0}};
    ui.ShowShopping(s, p3);
    draw(d, "info_lista_sin_tiendas.raw");
    LatiddoInfoShopping p4;
    p4.title = "Lista de la compra";
    p4.note = "23 cosas · 4/4";
    p4.rows = {{"Supermercado del barrio · 2", "", 5}, {"aceite de oliva virgen extra", "", 0}, {"sal", "", 0},
               {"Cualquier tienda · 1", "", 5}, {"pilas", "", 0}};
    ui.ShowShopping(s, p4);
    draw(d, "info_lista_ultima.raw");
    ui.Clear();
    return 0;
}
