#include "latiddo_draw_ui.h"

namespace latiddo_draw_ui {

namespace rules = latiddo_draw_rules;

namespace {

const lv_font_t* FontFor(const Fonts& f, int size) {
    return size >= rules::kLarge ? f.large : size >= rules::kMedium ? f.medium : f.small;
}

lv_color_t Color(rules::Color c) { return lv_color_hex(rules::Rgb(c)); }

lv_point_precise_t Point(int x, int y) {
    lv_point_precise_t p;
    p.x = x;
    p.y = y;
    return p;
}

}  // namespace

rules::Metrics MakeMetrics(const Fonts& fonts) {
    rules::Metrics m;
    m.width = [fonts](const std::string& text, int size) {
        lv_point_t s;
        lv_text_get_size(&s, text.c_str(), FontFor(fonts, size), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        return (int)s.x;
    };
    m.line_height = [fonts](int size) { return (int)lv_font_get_line_height(FontFor(fonts, size)); };
    m.has_glyph = [fonts](uint32_t cp) {
        lv_font_glyph_dsc_t dsc;
        return lv_font_get_glyph_dsc(fonts.small, &dsc, cp, 0) && lv_font_get_glyph_dsc(fonts.large, &dsc, cp, 0);
    };
    return m;
}

void Paint(lv_layer_t* layer, const rules::Drawing& drawing, const Fonts& fonts) {
    lv_draw_rect_dsc_t bg;
    lv_draw_rect_dsc_init(&bg);
    bg.bg_color = lv_color_black();
    lv_area_t all = {0, 0, rules::kSize - 1, rules::kSize - 1};
    lv_draw_rect(layer, &bg, &all);

    for (const auto& p : drawing.prims) {
        switch (p.kind) {
            case rules::Kind::kLine: {
                lv_draw_line_dsc_t d;
                lv_draw_line_dsc_init(&d);
                d.p1 = Point(p.x1, p.y1);
                d.p2 = Point(p.x2, p.y2);
                d.color = Color(p.color);
                d.width = p.width;
                d.round_start = d.round_end = 1;
                lv_draw_line(layer, &d);
                break;
            }
            case rules::Kind::kTri: {
                lv_draw_triangle_dsc_t d;
                lv_draw_triangle_dsc_init(&d);
                d.p[0] = Point(p.x1, p.y1);
                d.p[1] = Point(p.x2, p.y2);
                d.p[2] = Point(p.x3, p.y3);
                d.color = Color(p.color);
                d.opa = p.opa;
                lv_draw_triangle(layer, &d);
                break;
            }
            case rules::Kind::kArc: {
                lv_draw_arc_dsc_t d;
                lv_draw_arc_dsc_init(&d);
                d.center.x = p.x1;
                d.center.y = p.y1;
                d.radius = p.r;
                d.start_angle = p.a1;
                d.end_angle = p.a2;
                d.color = Color(p.color);
                d.width = p.width;
                lv_draw_arc(layer, &d);
                break;
            }
            case rules::Kind::kRect: {
                lv_draw_rect_dsc_t d;
                lv_draw_rect_dsc_init(&d);
                d.radius = p.r;
                d.bg_color = Color(p.color);
                d.bg_opa = p.opa;
                d.border_color = Color(p.border);
                d.border_width = p.width;
                d.border_opa = p.width > 0 ? LV_OPA_COVER : LV_OPA_TRANSP;
                lv_area_t a = {p.x1, p.y1, p.x2, p.y2};
                lv_draw_rect(layer, &d, &a);
                break;
            }
            case rules::Kind::kText: {
                lv_draw_label_dsc_t d;
                lv_draw_label_dsc_init(&d);
                d.text = p.text.c_str();
                d.font = FontFor(fonts, p.size);
                d.color = Color(p.color);
                d.align = p.align < 0 ? LV_TEXT_ALIGN_LEFT : p.align > 0 ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_CENTER;
                d.text_local = 1;  // copied: the drawing may be freed before the layer is rendered
                lv_area_t a = {p.x1, p.y1, p.x1 + p.w - 1, p.y1 + (int)lv_font_get_line_height(d.font) - 1};
                lv_draw_label(layer, &d, &a);
                break;
            }
        }
    }
}

}  // namespace latiddo_draw_ui
