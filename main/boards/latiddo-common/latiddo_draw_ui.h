#ifndef LATIDDO_DRAW_UI_H
#define LATIDDO_DRAW_UI_H

// Paints a latiddo_draw_rules::Drawing on an LVGL layer (a 240x240 canvas), and gives the rules
// the real fonts' metrics (0.6.31, self.screen.draw). Used by latiddo_draw.cc on the device and by
// tools/ui-preview/draw_screens.cc on the PC.

#include <lvgl.h>

#include "latiddo_draw_rules.h"

namespace latiddo_draw_ui {

struct Fonts {
    const lv_font_t* small;   // Noto 16
    const lv_font_t* medium;  // Noto 20
    const lv_font_t* large;   // Noto 30
};

// Widths, line heights and glyphs of these fonts, for latiddo_draw_rules::Layout
latiddo_draw_rules::Metrics MakeMetrics(const Fonts& fonts);

// Black background, then every primitive in order
void Paint(lv_layer_t* layer, const latiddo_draw_rules::Drawing& drawing, const Fonts& fonts);

}  // namespace latiddo_draw_ui

#endif  // LATIDDO_DRAW_UI_H
