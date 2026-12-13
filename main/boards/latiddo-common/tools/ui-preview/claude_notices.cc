// Renders the Claude notices of the robot (LatiddoClaudeUi in latiddo_info_ui.cc, the same code as
// the robot) on the real faces, into raw RGB565 files:
//   python gen_faces.py && python build.py LVGL_DIR FONTS_DIR claude_notices.cc
// The faces are single frames of neutral.gif and winking.gif (the robot plays the GIFs); the top
// bar of the robot's standard UI is not drawn here.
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
LV_IMAGE_DECLARE(latiddo_preview_neutral);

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
    // The screen of the robot: the standard UI's "light" theme (white), hidden by the 240 x 240 faces
    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_white(), 0);
    lv_obj_t* face = lv_image_create(lv_screen_active());
    lv_obj_set_pos(face, 0, 0);

    LatiddoClaudeUi ui(LatiddoInfoFonts{&latiddo_font_segments_52, &lv_font_montserrat_40, &latiddo_font_pct_26,
                                        &latiddo_font_bold_17, &font_noto_sans_basic_16_4,
                                        &font_noto_sans_basic_20_4, &font_noto_sans_basic_30_4,
                                        &lv_font_montserrat_14});
    lv_obj_t* top = lv_layer_top();

    lv_image_set_src(face, &latiddo_preview_neutral);
    ui.ShowNeeds(top, true);
    draw(d, "claude_te_necesita.raw");
    ui.ShowNeeds(top, false);
    draw(d, "claude_te_necesita_tenue.raw");
    ui.HideNeeds();

    // "Listo": the robot puts latiddo_claude_wink in the face's image object, which sits in
    // emoji_box_ (transparent, the size of its content, centred), like the GIF
    lv_obj_t* box = lv_obj_create(lv_screen_active());
    lv_obj_set_size(box, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_all(box, 0, 0);
    lv_obj_set_style_border_width(box, 0, 0);
    lv_obj_align(box, LV_ALIGN_CENTER, 0, 0);
    lv_obj_t* wink = lv_image_create(box);
    lv_image_set_src(wink, &latiddo_claude_wink);
    lv_obj_center(wink);
    lv_obj_add_flag(face, LV_OBJ_FLAG_HIDDEN);
    ui.ShowBottom(top, "Listo", true);
    draw(d, "claude_listo_guino.raw");
    lv_obj_delete(box);
    lv_obj_remove_flag(face, LV_OBJ_FLAG_HIDDEN);
    ui.ShowBottom(top, "Ya tienes Claude otra vez");
    draw(d, "claude_otra_vez.raw");

    lv_image_set_src(face, &latiddo_preview_neutral);
    ui.ShowBottom(top, "Claude Code · trabajando");
    draw(d, "claude_trabajando.raw");
    ui.ShowBottom(top, "Llevas el 90 % de Claude");
    draw(d, "claude_aviso_90.raw");
    ui.ShowBottom(top, "");

    ui.ShowDot(top, true);
    draw(d, "claude_punto_esquina.raw");
    return 0;
}
