// Redraw thin strips (like the standard UI updating underneath) and compare with a full redraw.
#include <cstdio>
#include <cstring>
#include "lvgl.h"
#include "latiddo_ui.h"
LV_FONT_DECLARE(font_noto_sans_basic_16_4);
LV_FONT_DECLARE(font_noto_sans_basic_20_4);
LV_FONT_DECLARE(font_noto_sans_basic_30_4);
static uint32_t g_ms = 0;
static uint16_t fb[240 * 240], ref[240 * 240];
static uint16_t buf[240 * 20];
static uint32_t tick() { return g_ms; }
static void flush(lv_display_t* d, const lv_area_t* a, uint8_t* px) {
    const uint16_t* p = (const uint16_t*)px;
    for (int y = a->y1; y <= a->y2; y++)
        for (int x = a->x1; x <= a->x2; x++) fb[y * 240 + x] = *p++;
    lv_display_flush_ready(d);
}
static int check(lv_display_t* d, const char* name) {
    lv_obj_invalidate(lv_screen_active()); lv_refr_now(d);
    memcpy(ref, fb, sizeof(fb));
    int bad = 0;
    for (int h = 1; h <= 7; h += 3)
        for (int x0 = 0; x0 <= 120; x0 += 37)
            for (int y = 0; y + h <= 240; y++) {
                lv_area_t a = {x0, y, 239, y + h - 1};
                lv_obj_invalidate_area(lv_screen_active(), &a);
                lv_refr_now(d);
                for (int i = 0; i < 240 * 240; i++)
                    if (fb[i] != ref[i]) {
                        if (bad < 8) printf("%s: strip x0=%d y=%d h=%d -> pixel (%d,%d) %04x != %04x\n", name, x0, y, h, i % 240, i / 240, fb[i], ref[i]);
                        bad++;
                        memcpy(fb, ref, sizeof(fb));
                        break;
                    }
            }
    printf("%s: %d strips with differences\n", name, bad);
    return bad;
}
int main() {
    lv_init(); lv_tick_set_cb(tick);
    lv_display_t* d = lv_display_create(240, 240);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(d, buf, nullptr, sizeof(buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d, flush);
    LatiddoUi ui(LatiddoUiFonts{&font_noto_sans_basic_16_4, &font_noto_sans_basic_20_4, &font_noto_sans_basic_30_4, &lv_font_montserrat_14});
    ui.ShowWifi(lv_screen_active(), "Latiddo-A1B2");
    check(d, "wifi");
    ui.ShowActivation(lv_screen_active(), "482913");
    check(d, "activation");
    return 0;
}
