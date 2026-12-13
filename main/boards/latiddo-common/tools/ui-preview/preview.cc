// Renders the Latiddo screens (latiddo_ui.cc, unchanged) with desktop LVGL 9.5 into raw RGB565 files.
#include <cstdio>
#include <cstdint>
#include <cstring>
#include "lvgl.h"
#include "latiddo_ui.h"

LV_FONT_DECLARE(font_noto_sans_basic_16_4);
LV_FONT_DECLARE(font_noto_sans_basic_20_4);
LV_FONT_DECLARE(font_noto_sans_basic_30_4);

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
    lv_display_set_buffers(d, buf, nullptr, 240 * 20 * 2, LV_DISPLAY_RENDER_MODE_PARTIAL);  // like the device: 20 lines
    lv_display_set_flush_cb(d, flush);
    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_hex(0xffffff), 0);

    LatiddoUi ui(LatiddoUiFonts{&font_noto_sans_basic_16_4, &font_noto_sans_basic_20_4,
                                &font_noto_sans_basic_30_4, &lv_font_montserrat_14});
    ui.ShowBoot(lv_screen_active(), "2.6.0");
    ui.SetProgress("Conectando al servidor...");
    advance(d, 600);   // rest phase of the heartbeat (t = 600 of 1300)
    dump("boot.raw");
    advance(d, 810);   // t = 110: top of the first beat
    dump("boot_beat.raw");
    ui.SetProgress("Escaneando Wi-Fi... y un texto largo de error que no cabe en una línea");
    advance(d, 300);
    dump("boot_long.raw");

    ui.ShowWifi(lv_screen_active(), "Latiddo-A1B2");
    advance(d, 100);
    dump("wifi.raw");

    ui.ShowActivation(lv_screen_active(), "482913");
    advance(d, 100);
    dump("activation.raw");

    ui.Clear();
    advance(d, 50);
    dump("cleared.raw");
    return 0;
}
