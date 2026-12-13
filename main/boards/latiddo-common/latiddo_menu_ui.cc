#include "latiddo_menu_ui.h"

namespace {

constexpr int32_t kW = 240;
constexpr int32_t kH = 240 - LatiddoMenuUi::kTop;   // 216 under the top bar
constexpr int32_t kStatusY = 4;
constexpr int32_t kProgressY = 33;
constexpr int32_t kRowY = 42;
constexpr int32_t kRowH = 40;
constexpr int32_t kRowGap = 6;
constexpr int32_t kRowX = 8;
constexpr int32_t kRowW = 212;                       // the arrows on the right, x >= 224
constexpr int32_t kBarY = kRowY + 3 * kRowH + 2 * kRowGap + 4;   // 178

lv_obj_t* Plain(lv_obj_t* parent) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    return o;
}

lv_obj_t* Text(lv_obj_t* parent, const lv_font_t* font, uint32_t color, const std::string& text) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text(l, text.c_str());
    return l;
}

}  // namespace

void LatiddoMenuUi::Show(lv_obj_t* parent, const LatiddoMenuView& v) {
    if (root_ != nullptr && v == view_) {
        lv_obj_move_foreground(root_);
        return;
    }
    view_ = v;
    Build(parent);
}

void LatiddoMenuUi::Hide() {
    if (root_ != nullptr) {
        lv_obj_delete(root_);
        root_ = nullptr;
    }
}

void LatiddoMenuUi::Build(lv_obj_t* parent) {
    Hide();
    const LatiddoMenuView& v = view_;
    root_ = Plain(parent);
    lv_obj_set_size(root_, kW, kH);
    lv_obj_set_pos(root_, 0, kTop);
    lv_obj_set_style_bg_color(root_, lv_color_hex(kBg), 0);
    lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);
    lv_obj_move_foreground(root_);

    // The state: the plane (and «≈») and the text, centred together on one line
    const bool plane = v.icon == LatiddoMenuView::Icon::kPlane;
    // 20 px, 16 px if it does not fit, then cut with "..."; always one line
    lv_obj_t* status = Text(root_, fonts_.title, v.status_color, v.status);
    const int32_t lead = (plane ? 22 + 8 : 0) + (v.approx ? 16 + 4 : 0);
    const int32_t room = kW - 12 - lead;
    lv_obj_update_layout(status);
    int32_t text_w = lv_obj_get_width(status);
    if (text_w > room) {
        lv_obj_set_style_text_font(status, fonts_.text, 0);
        lv_obj_update_layout(status);
        text_w = lv_obj_get_width(status);
    }
    if (text_w > room) {
        text_w = room;
        lv_label_set_long_mode(status, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_width(status, text_w);
    }
    const lv_font_t* font = lv_obj_get_style_text_font(status, LV_PART_MAIN);
    lv_obj_set_height(status, lv_font_get_line_height(font));
    const int32_t status_y = kStatusY + (lv_font_get_line_height(fonts_.title) - lv_font_get_line_height(font)) / 2;
    int32_t x = (kW - lead - text_w) / 2;
    if (plane) {
        lv_obj_t* icon = lv_image_create(root_);
        lv_image_set_src(icon, &latiddo_plane_22);
        lv_obj_set_pos(icon, x, kStatusY + 1);
        x += 22 + 8;
    }
    if (v.approx) {
        lv_obj_t* approx = lv_image_create(root_);
        lv_image_set_src(approx, &latiddo_approx_16);
        lv_obj_set_pos(approx, x, kStatusY + 5);
        x += 16 + 4;
    }
    lv_obj_set_pos(status, x, status_y);

    if (v.progress >= 0) {
        lv_obj_t* track = Plain(root_);
        lv_obj_set_size(track, 180, 4);
        lv_obj_set_pos(track, (kW - 180) / 2, kProgressY);
        lv_obj_set_style_radius(track, 2, 0);
        lv_obj_set_style_bg_color(track, lv_color_hex(v.status_color), 0);
        lv_obj_set_style_bg_opa(track, LV_OPA_30, 0);
        lv_obj_t* fill = Plain(track);
        const int p = v.progress > 1000 ? 1000 : v.progress;
        lv_obj_set_size(fill, 180 * p / 1000, 4);
        lv_obj_set_style_radius(fill, 2, 0);
        lv_obj_set_style_bg_color(fill, lv_color_hex(v.status_color), 0);
        lv_obj_set_style_bg_opa(fill, LV_OPA_COVER, 0);
    }

    // The boxes on screen; the chosen one in amber
    const int count = static_cast<int>(v.items.size());
    for (int row = 0; row < latiddo_menu::kVisible; row++) {
        const int i = v.nav.first + row;
        if (i >= count) {
            break;
        }
        const bool on = i == v.nav.selected;
        lv_obj_t* box = Plain(root_);
        lv_obj_set_size(box, kRowW, kRowH);
        lv_obj_set_pos(box, kRowX, kRowY + row * (kRowH + kRowGap));
        lv_obj_set_style_radius(box, 12, 0);
        lv_obj_set_style_bg_color(box, lv_color_hex(on ? kAmber : kBox), 0);
        lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(box, lv_color_hex(on ? kAmber : kBoxLine), 0);
        lv_obj_set_style_border_width(box, 1, 0);
        lv_obj_set_style_border_opa(box, LV_OPA_COVER, 0);
        lv_obj_t* label = Text(box, fonts_.title, on ? kOnAmber : LatiddoInfoUi::kText, v.items[i]);
        lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_width(label, kRowW - 24);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_center(label);
    }
    // more boxes above / below
    if (v.nav.first > 0) {
        lv_obj_t* up = Text(root_, fonts_.icons, kAmber, LV_SYMBOL_UP);
        lv_obj_set_pos(up, kRowX + kRowW + 3, kRowY + 4);
    }
    if (v.nav.first + latiddo_menu::kVisible < count) {
        lv_obj_t* down = Text(root_, fonts_.icons, kAmber, LV_SYMBOL_DOWN);
        lv_obj_set_pos(down, kRowX + kRowW + 3, kRowY + 3 * kRowH + 2 * kRowGap - 20);
    }

    DrawKeyBar(root_, fonts_, v.keys, count > 1 ? LatiddoKeyBar::kMenu : LatiddoKeyBar::kMenuOne, kBarY);
}

// The bar of the keys, always at the bottom
void LatiddoMenuUi::DrawKeyBar(lv_obj_t* parent, const LatiddoInfoFonts& fonts, latiddo_menu::Keys keys,
                               LatiddoKeyBar kind, int32_t y) {
    lv_obj_t* bar = Plain(parent);
    lv_obj_set_size(bar, kW, kBarH);
    lv_obj_set_pos(bar, 0, y);
    lv_obj_set_style_bg_color(bar, lv_color_hex(kBarBg), 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    if (keys == latiddo_menu::Keys::kOneButton) {
        const char* first = kind == LatiddoKeyBar::kMenu      ? "Clic: bajar · Doble: aceptar"
                          : kind == LatiddoKeyBar::kMenuOne   ? "Doble: aceptar"
                          : kind == LatiddoKeyBar::kNext      ? "Doble: seguir"
                          : kind == LatiddoKeyBar::kGuide     ? "Clic: seguir · Doble: atrás"
                          : kind == LatiddoKeyBar::kCount     ? "Clic: hecho"
                          : kind == LatiddoKeyBar::kGame      ? "Clic: otra"
                                                              : "Doble: volver";
        // the take-off / the landing: held, «¿Salir del modo viaje?» (0.6.5b)
        lv_obj_t* l = Text(bar, fonts.text, kAmber,
                           std::string(first) + (kind == LatiddoKeyBar::kGuide || kind == LatiddoKeyBar::kGame
                                                     ? "\nMantén: salir"
                                                     : "\nMantén: volver"));
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_line_space(l, -2, 0);
        lv_obj_set_width(l, kW);
        lv_obj_center(l);
        return;
    }
    // latiddo-waveshare-154: VOL-, PWR, VOL+ along the top edge, left to right: each key's word
    // where its button is. VOL- (left) up, PWR (middle) accept, VOL+ (right) down.
    constexpr int32_t kSlot = kW / 3;
    auto slot = [&](int index, const char* symbol, bool dot, const char* word) {
        lv_obj_t* row = Plain(bar);
        lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(row, 4, 0);
        if (symbol != nullptr) {
            Text(row, fonts.icons, kAmber, symbol);
        }
        if (dot) {
            lv_obj_t* d = Plain(row);
            lv_obj_set_size(d, 9, 9);
            lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_color(d, lv_color_hex(kAmber), 0);
            lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
        }
        Text(row, fonts.text, kAmber, word);
        lv_obj_update_layout(row);
        lv_obj_set_pos(row, index * kSlot + (kSlot - lv_obj_get_width(row)) / 2, 0);
    };
    if (kind == LatiddoKeyBar::kMenu) {
        slot(0, LV_SYMBOL_UP, false, "Subir");
        slot(2, LV_SYMBOL_DOWN, false, "Bajar");
    }
    if (kind == LatiddoKeyBar::kGuide) {
        slot(0, LV_SYMBOL_UP, false, "Atrás");  // VOL-: the step before
    }
    const char* center = kind == LatiddoKeyBar::kNext || kind == LatiddoKeyBar::kGuide ? "Seguir"
                       : kind == LatiddoKeyBar::kCount   ? "Hecho"
                       : kind == LatiddoKeyBar::kGame    ? "Otra"
                       : kind == LatiddoKeyBar::kBack    ? "Volver"
                                                         : "Aceptar";
    slot(1, nullptr, true, center);
    // «Mantén ● para volver» («para salir» in the take-off / the landing), the dot drawn (the fonts
    // have no «●»)
    lv_obj_t* back = Plain(bar);
    lv_obj_set_size(back, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(back, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(back, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(back, 4, 0);
    Text(back, fonts.text, kAmber, "Mantén");
    lv_obj_t* d = Plain(back);
    lv_obj_set_size(d, 9, 9);
    lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(d, lv_color_hex(kAmber), 0);
    lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    Text(back, fonts.text, kAmber,
         kind == LatiddoKeyBar::kGuide || kind == LatiddoKeyBar::kGame ? "para salir" : "para volver");
    lv_obj_update_layout(back);
    lv_obj_set_pos(back, (kW - lv_obj_get_width(back)) / 2, 19);
}
