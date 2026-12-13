#include "latiddo_info_ui.h"

#include <algorithm>

#include "latiddo_ui.h"  // LatiddoQrBuild (0.6.18: the «Portal» card)

namespace {

constexpr int32_t kW = 240;
constexpr int32_t kH = 240;
constexpr int32_t kRing = 88;      // diameter
constexpr int32_t kRingWidth = 10;

}  // namespace

lv_obj_t* LatiddoInfoUi::Begin(lv_obj_t* parent, Page page) {
    Clear();
    page_ = page;
    overlay_ = lv_obj_create(parent);
    lv_obj_remove_style_all(overlay_);
    lv_obj_set_size(overlay_, kW, kH);
    lv_obj_set_pos(overlay_, 0, 0);
    lv_obj_set_style_bg_color(overlay_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(overlay_, LV_OPA_COVER, 0);
    lv_obj_remove_flag(overlay_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(overlay_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_move_foreground(overlay_);
    return overlay_;
}

void LatiddoInfoUi::Clear() {
    if (overlay_ != nullptr) {
        lv_obj_delete(overlay_);
        overlay_ = nullptr;
    }
    LatiddoQrFree(&qr_pixels_, &qr_dsc_);  // after the image that showed it is gone
    page_ = Page::kNone;
}

lv_obj_t* LatiddoInfoUi::Label(const lv_font_t* font, uint32_t color, const std::string& text) {
    lv_obj_t* l = lv_label_create(overlay_);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text(l, text.c_str());
    return l;
}

// One line (or a wrapped block when width > 0) centred on cx, top at y
lv_obj_t* LatiddoInfoUi::Centered(const lv_font_t* font, uint32_t color, const std::string& text,
                                  int32_t y, int32_t cx, int32_t width) {
    lv_obj_t* l = Label(font, color, text);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    if (width > 0) {
        lv_obj_set_width(l, width);
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_pos(l, cx - width / 2, y);
    } else {
        lv_obj_update_layout(l);
        lv_obj_set_pos(l, cx - lv_obj_get_width(l) / 2, y);
    }
    return l;
}

// ---------------------------------------------------------------- Inicio

lv_obj_t* LatiddoInfoUi::Box(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color, bool filled) {
    lv_obj_t* o = lv_obj_create(overlay_);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_style_radius(o, h / 2 < 5 ? h / 2 : 5, 0);
    if (filled) {
        lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
        lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    } else {
        lv_obj_set_style_border_color(o, lv_color_hex(color), 0);
        lv_obj_set_style_border_width(o, 1, 0);
        lv_obj_set_style_border_opa(o, LV_OPA_COVER, 0);
    }
    return o;
}

// "TEMP [=====     ] 14°": label, thin bar with a border, value on the right; y = middle
void LatiddoInfoUi::Bar(int32_t y, const char* name, int fill, const std::string& value) {
    constexpr int32_t kX0 = 58, kX1 = 176, kHeight = 10;
    lv_obj_t* label = Label(fonts_.text, kGrey, name);
    lv_obj_update_layout(label);
    lv_obj_set_pos(label, 10, y - lv_obj_get_height(label) / 2);
    Box(kX0, y - kHeight / 2, kX1 - kX0, kHeight, kTeal, false);
    fill = fill < 0 ? 0 : fill > 100 ? 100 : fill;
    const int32_t w = (kX1 - kX0 - 4) * fill / 100;
    if (w > 0) {
        Box(kX0 + 2, y - kHeight / 2 + 2, w < 2 ? 2 : w, kHeight - 4, kTeal, true);
    }
    if (!value.empty()) {
        lv_obj_t* v = Label(fonts_.text, kText, value);
        lv_obj_update_layout(v);
        lv_obj_set_pos(v, kW - 10 - lv_obj_get_width(v), y - lv_obj_get_height(v) / 2);
    }
}

void LatiddoInfoUi::ShowHome(lv_obj_t* parent, const LatiddoInfoHome& v) {
    if (page_ == Page::kHome && overlay_ != nullptr && v == home_) {
        return;
    }
    home_ = v;
    Begin(parent, Page::kHome);

    // Row 1: the city in orange on the left (30 px, 20 px if it does not fit, then "..."),
    // Wi-Fi and battery on the right
    lv_obj_t* icons = Label(fonts_.icons, kText, v.wifi + (v.wifi.empty() || v.battery.empty() ? "" : " ") + v.battery);
    lv_obj_align(icons, LV_ALIGN_TOP_RIGHT, -10, 10);
    constexpr int32_t kCityW = 168;
    int32_t below_city = 8;
    if (!v.city.empty()) {
        lv_obj_t* city = Label(fonts_.large, kOrange, v.city);
        lv_obj_update_layout(city);
        if (lv_obj_get_width(city) > kCityW) {
            lv_obj_set_style_text_font(city, fonts_.title, 0);
        }
        const lv_font_t* font = lv_obj_get_style_text_font(city, LV_PART_MAIN);
        lv_label_set_long_mode(city, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_size(city, kCityW, lv_font_get_line_height(font));
        lv_obj_set_pos(city, 10, 2);
        below_city = 2 + lv_font_get_line_height(font);
    }
    // Row 2: "Sensación 10°"
    if (v.weather && !v.feels.empty()) {
        lv_obj_t* feels = Label(fonts_.text, kText, v.feels);
        lv_obj_set_pos(feels, 10, below_city - 2);
    }

    // The clock: hours white, ':' grey, minutes orange. On the left with weather, centred without
    const bool clock = !v.hours.empty();
    const int32_t clock_y = v.weather ? 63 : 62;
    int32_t clock_x = 8;
    if (clock) {
        lv_obj_t* hh = Label(fonts_.clock, kText, v.hours);
        lv_obj_t* colon = Label(fonts_.clock, kGrey, ":");
        lv_obj_t* mm = Label(fonts_.clock, kOrange, v.minutes);
        lv_obj_update_layout(hh);
        lv_obj_update_layout(colon);
        lv_obj_update_layout(mm);
        const int32_t total = lv_obj_get_width(hh) + lv_obj_get_width(colon) + lv_obj_get_width(mm);
        if (!v.weather) {
            clock_x = (kW - total) / 2;
        }
        lv_obj_set_pos(hh, clock_x, clock_y);
        lv_obj_set_pos(colon, clock_x + lv_obj_get_width(hh), clock_y);
        lv_obj_set_pos(mm, clock_x + lv_obj_get_width(hh) + lv_obj_get_width(colon), clock_y);
    }

    // Under the clock: "20/11/2026 " white and "vie" teal
    const int32_t date_y = clock ? clock_y + 60 : 108;
    lv_obj_t* date = Label(fonts_.title, kText, v.date + (v.day.empty() ? "" : " "));
    lv_obj_update_layout(date);
    int32_t date_w = lv_obj_get_width(date);
    lv_obj_t* day = nullptr;
    if (!v.day.empty()) {
        day = Label(fonts_.title, kTeal, v.day);
        lv_obj_update_layout(day);
        date_w += lv_obj_get_width(day);
    }
    const int32_t date_x = v.weather ? 10 : (kW - date_w) / 2;
    lv_obj_set_pos(date, date_x, date_y);
    if (day != nullptr) {
        lv_obj_set_pos(day, date_x + lv_obj_get_width(date), date_y);
    }

    if (v.weather) {
        // Right of the clock: icon, the state in a thin box, "Máx" in light blue
        constexpr int32_t kCx = 198;
        lv_obj_t* icon = lv_image_create(overlay_);
        if (v.icon != nullptr) {
            lv_image_set_src(icon, v.icon);
        }
        lv_obj_set_pos(icon, kCx - 22, 54);
        lv_obj_t* state = Label(fonts_.text, kText, v.state);
        lv_obj_update_layout(state);
        const int32_t bw = lv_obj_get_width(state) + 12;
        const int32_t bh = lv_obj_get_height(state) + 4;
        lv_obj_t* box = Box(kCx - bw / 2, 101, bw, bh, kGrey, false);
        lv_obj_move_background(box);
        lv_obj_set_pos(state, kCx - bw / 2 + 6, 103);
        if (!v.max.empty()) {
            Centered(fonts_.text, kSky, v.max, 129, kCx);
        }
        // The two bars
        Bar(166, "TEMP", v.temp_fill, v.temp);
        Bar(190, "HUM", v.hum_fill, v.hum);
    }

    // No city (zone «Automática»): the hint, between the date and the Claude line
    if (v.city_hint && !v.weather) {
        Centered(fonts_.text, kAmber, "Pon tu ciudad en Ajustes", 160);
        Centered(fonts_.text, kAmber, "para tener la hora bien", 180);
    }

    // Bottom: "Claude · sesión" small and the % large in orange, on one baseline
    if (v.claude >= 0) {
        lv_obj_t* text = Label(fonts_.text, kText, "Claude · sesión ");
        lv_obj_t* pct = Label(fonts_.pct, kOrange, std::to_string(v.claude) + "%");
        lv_obj_update_layout(text);
        lv_obj_update_layout(pct);
        const int32_t x = (kW - lv_obj_get_width(text) - lv_obj_get_width(pct)) / 2;
        const int32_t base = kH - 6;  // baseline of both
        lv_obj_set_pos(pct, x + lv_obj_get_width(text),
                       base - (lv_font_get_line_height(fonts_.pct) - fonts_.pct->base_line));
        lv_obj_set_pos(text, x, base - (lv_font_get_line_height(fonts_.text) - fonts_.text->base_line));
    }
}

// ---------------------------------------------------------------- Lista de la compra (0.6.16)

void LatiddoInfoUi::ShowShopping(lv_obj_t* parent, const LatiddoInfoShopping& v) {
    if (page_ == Page::kShopping && overlay_ != nullptr && v == shopping_) {
        return;
    }
    shopping_ = v;
    Begin(parent, Page::kShopping);
    if (v.rows.empty()) {
        Centered(fonts_.title, kOrange, v.title, 70, 120, 224);
        Centered(fonts_.title, kText, v.empty, 112, 120, 224);
        Centered(fonts_.text, kMuted, v.hint, 150, 120, 224);
        return;
    }
    lv_obj_t* title = Centered(fonts_.title, kOrange, v.title, 14, 120, 224);
    lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(title, lv_font_get_line_height(fonts_.title));
    Centered(fonts_.text, kMuted, v.note, 42, 120, 224);
    const int total = static_cast<int>(v.rows.size());
    const int rows = total > 6 ? 5 : total;
    const int32_t line = lv_font_get_line_height(fonts_.title);
    int32_t y = 74;
    for (int k = 0; k < rows; k++) {
        const auto& r = v.rows[k];
        if (r.mark == 5) {
            // 0.6.22: a store's name on a page of the whole list («Mercadona · 3», «Lidl (sigue)»)
            lv_obj_t* h = Label(fonts_.text, kAmber, r.text);
            lv_label_set_long_mode(h, LV_LABEL_LONG_MODE_DOTS);
            lv_obj_set_size(h, 212, lv_font_get_line_height(fonts_.text));
            lv_obj_set_pos(h, 16, y + 3);
            y += 25;
            continue;
        }
        const uint32_t c = r.mark == 1 || r.mark == 3 ? kAmber : r.mark == 2 || r.mark == 4 ? kMuted : kText;
        lv_obj_set_style_radius(Box(16, y + 7, 6, 6, c, true), LV_RADIUS_CIRCLE, 0);
        int32_t text_w = 196;
        if (!r.store.empty()) {
            lv_obj_t* st = Label(fonts_.text, r.mark == 3 ? kAmber : kMuted, r.store);
            lv_obj_update_layout(st);
            int32_t w = lv_obj_get_width(st);
            if (w > 92) {
                w = 92;
                lv_label_set_long_mode(st, LV_LABEL_LONG_MODE_DOTS);
                lv_obj_set_size(st, w, lv_font_get_line_height(fonts_.text));
            }
            lv_obj_set_pos(st, 228 - w, y + 1);
            text_w = 228 - w - 32 - 6;
        }
        lv_obj_t* l = Label(fonts_.title, c, (r.mark == 1 ? "+ " : "") + r.text);
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_size(l, text_w, line);
        if (r.mark == 2) {
            lv_obj_set_style_text_decor(l, LV_TEXT_DECOR_STRIKETHROUGH, 0);
        }
        lv_obj_set_pos(l, 32, y - 2);
        y += 25;
    }
    if (total > rows) {
        Centered(fonts_.text, kMuted, "y " + std::to_string(total - rows) + " más", 208);
    }
}

// ---------------------------------------------------------------- Portal (0.6.18)

// «Escanea con el móvil», the QR with http://<IP>/ as large as fits with whole pixels per module,
// the IP in large type and the name under it
void LatiddoInfoUi::ShowPortal(lv_obj_t* parent, const LatiddoInfoPortal& v) {
    if (page_ == Page::kPortal && overlay_ != nullptr && v == portal_) {
        return;
    }
    portal_ = v;
    Begin(parent, Page::kPortal);
    Centered(fonts_.text, kAmber, "Escanea con el móvil", 4);
    const int32_t top = 26;                                       // under the line above
    const int32_t name_y = kH - 4 - lv_font_get_line_height(fonts_.text);
    const int32_t ip_y = name_y - lv_font_get_line_height(fonts_.large) + 6;
    const int side = LatiddoQrBuild(v.url.c_str(), ip_y - top, 3, 0x000000, &qr_pixels_, &qr_dsc_);
    if (side > 0) {
        lv_obj_t* qr = lv_image_create(overlay_);
        lv_image_set_src(qr, &qr_dsc_);
        lv_obj_set_pos(qr, (kW - side) / 2, top + (ip_y - top - side) / 2);
    }
    Centered(fonts_.large, kText, v.ip, ip_y);
    lv_obj_t* name = Centered(fonts_.text, kMuted, v.name, name_y, 120, 224);
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(name, lv_font_get_line_height(fonts_.text));
}

// ---------------------------------------------------------------- Próximo recordatorio

void LatiddoInfoUi::ShowReminder(lv_obj_t* parent, const LatiddoInfoReminder& v) {
    if (page_ == Page::kReminder && overlay_ != nullptr && v == reminder_) {
        return;
    }
    reminder_ = v;
    Begin(parent, Page::kReminder);
    if (!v.any) {
        Centered(fonts_.big, kAmber, LV_SYMBOL_BELL, 70);
        Centered(fonts_.title, kText, "Sin recordatorios", 130);
        return;
    }
    Centered(fonts_.big, kAmber, LV_SYMBOL_BELL, 16);
    Centered(fonts_.big, kText, v.time, 64);
    lv_obj_t* text = Centered(fonts_.title, kText, v.text, 116, 120, 224);
    lv_obj_set_height(text, 3 * lv_font_get_line_height(fonts_.title));  // 3 lines at most
    lv_label_set_long_mode(text, LV_LABEL_LONG_MODE_DOTS);
    Centered(fonts_.text, kAmber, v.day, v.more.empty() ? 204 : 192);
    if (!v.more.empty()) {
        Centered(fonts_.text, kMuted, v.more, 214);
    }
}

// ---------------------------------------------------------------- Claude

void LatiddoInfoUi::Ring(int32_t cx, int32_t cy, int value, const char* name, const std::string& small,
                         const std::string& big) {
    lv_obj_t* arc = lv_arc_create(overlay_);
    lv_obj_set_size(arc, kRing, kRing);
    lv_obj_set_pos(arc, cx - kRing / 2, cy - kRing / 2);
    lv_arc_set_rotation(arc, 270);
    lv_arc_set_bg_angles(arc, 0, 360);
    lv_arc_set_range(arc, 0, 100);
    lv_arc_set_value(arc, value);
    lv_obj_remove_style(arc, nullptr, LV_PART_KNOB);
    lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_pad_all(arc, 0, 0);
    lv_obj_set_style_arc_width(arc, kRingWidth, LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, kRingWidth, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, lv_color_hex(kTrack), LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc, lv_color_hex(kOrange), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(arc, value > 0 ? LV_OPA_COVER : LV_OPA_TRANSP, LV_PART_INDICATOR);

    lv_obj_t* pct = Label(fonts_.pct, kText, std::to_string(value) + "%");
    if (value >= 100) {
        lv_obj_set_style_text_letter_space(pct, -2, 0);  // "100%" inside the ring
    }
    lv_obj_update_layout(pct);
    lv_obj_set_pos(pct, cx - lv_obj_get_width(pct) / 2, cy - lv_obj_get_height(pct) / 2);
    // The name, then as the Pulse: the small line in its light grey and the countdown big
    Centered(fonts_.text, kMuted, name, cy + kRing / 2 + 2, cx);
    if (!small.empty()) {
        Centered(fonts_.text, kPulseGrey, small, cy + kRing / 2 + 19, cx);
    }
    if (!big.empty()) {
        Centered(fonts_.bold, kText, big, cy + kRing / 2 + (small.empty() ? 19 : 36), cx);
    }
}

void LatiddoInfoUi::ShowClaude(lv_obj_t* parent, const LatiddoInfoClaude& v) {
    if (page_ == Page::kClaude && overlay_ != nullptr && v == claude_) {
        return;
    }
    claude_ = v;
    Begin(parent, Page::kClaude);

    lv_obj_t* name = Label(fonts_.title, kOrange, "Claude");
    lv_obj_set_pos(name, 12, 6);
    if (v.live) {
        lv_obj_t* live = Label(fonts_.text, kGreen, "en vivo");
        lv_obj_align(live, LV_ALIGN_TOP_RIGHT, -12, 9);
        lv_obj_update_layout(live);
        lv_obj_t* dot = lv_obj_create(overlay_);
        lv_obj_remove_style_all(dot);
        lv_obj_set_size(dot, 8, 8);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, lv_color_hex(kGreen), 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        lv_obj_set_pos(dot, lv_obj_get_x(live) - 13, lv_obj_get_y(live) + lv_obj_get_height(live) / 2 - 4);
    } else {
        lv_obj_t* age = Label(fonts_.text, kMuted, v.age);
        lv_obj_align(age, LV_ALIGN_TOP_RIGHT, -12, 9);
    }

    // The rings where they always were; under them, as the Pulse: «se reinicia en» / «1h 05m» and
    // «lun 02:00» / «3d 16h» (0.6.14). The bottom (LatiddoClaudeUi::kWorkingY) stays free for
    // «Claude Code trabajando»; Fable between the two.
    const int32_t cy = v.fable >= 0 ? 90 : 98;
    Ring(62, cy, v.session, "Sesión", v.session_reset.empty() ? "" : "se reinicia en", v.session_reset);
    Ring(178, cy, v.week, "Semana", v.week_when == v.week_reset ? "" : v.week_when, v.week_reset);

    if (v.fable >= 0) {
        const int32_t y = 203;  // its row 194-212: under the countdowns (to 190), over the bottom line (219)
        lv_obj_t* label = Label(fonts_.text, kMuted, "Fable");
        lv_obj_update_layout(label);
        lv_obj_set_pos(label, 14, y - lv_obj_get_height(label) / 2);
        lv_obj_t* pct = Label(fonts_.text, kText, std::to_string(v.fable) + " %");
        lv_obj_update_layout(pct);
        lv_obj_set_pos(pct, kW - 14 - lv_obj_get_width(pct), y - lv_obj_get_height(pct) / 2);
        const int32_t x0 = 14 + lv_obj_get_width(label) + 10;
        const int32_t x1 = kW - 14 - 44;  // room for "100 %"
        lv_obj_t* track = lv_obj_create(overlay_);
        lv_obj_remove_style_all(track);
        lv_obj_set_size(track, x1 - x0, 8);
        lv_obj_set_pos(track, x0, y - 4);
        lv_obj_set_style_radius(track, 4, 0);
        lv_obj_set_style_bg_color(track, lv_color_hex(kTrack), 0);
        lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
        const int fable = v.fable > 100 ? 100 : v.fable;
        if (fable > 0) {
            lv_obj_t* fill = lv_obj_create(overlay_);
            lv_obj_remove_style_all(fill);
            lv_obj_set_size(fill, (x1 - x0) * fable / 100 < 8 ? 8 : (x1 - x0) * fable / 100, 8);
            lv_obj_set_pos(fill, x0, y - 4);
            lv_obj_set_style_radius(fill, 4, 0);
            lv_obj_set_style_bg_color(fill, lv_color_hex(kOrange), 0);
            lv_obj_set_style_bg_opa(fill, LV_OPA_COVER, 0);
        }
    }
}

// ---------------------------------------------------------------- Hábitos

void LatiddoInfoUi::ShowHabits(lv_obj_t* parent, const LatiddoInfoHabits& v) {
    if (page_ == Page::kHabits && overlay_ != nullptr && v == habits_) {
        return;
    }
    habits_ = v;
    Begin(parent, Page::kHabits);

    lv_obj_t* title = Label(fonts_.title, kHabit, "Hábitos");
    lv_obj_set_pos(title, 12, 6);
    lv_obj_t* hoy = Label(fonts_.text, kMuted, "hoy");
    lv_obj_align(hoy, LV_ALIGN_TOP_RIGHT, -12, 9);
    if (!v.clock) {
        Centered(fonts_.title, kText, "Esperando la hora...", 104);
        return;
    }

    // The ring: done of due, teal; "3/5" in the middle
    constexpr int32_t kD = 124, kCy = 106, kWidth = 12;
    lv_obj_t* arc = lv_arc_create(overlay_);
    lv_obj_set_size(arc, kD, kD);
    lv_obj_set_pos(arc, (kW - kD) / 2, kCy - kD / 2);
    lv_arc_set_rotation(arc, 270);
    lv_arc_set_bg_angles(arc, 0, 360);
    lv_arc_set_range(arc, 0, v.due > 0 ? v.due : 1);
    lv_arc_set_value(arc, v.due > 0 ? v.done : 0);
    lv_obj_remove_style(arc, nullptr, LV_PART_KNOB);
    lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_pad_all(arc, 0, 0);
    lv_obj_set_style_arc_width(arc, kWidth, LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, kWidth, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, lv_color_hex(kHabitDim), LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc, lv_color_hex(kHabit), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(arc, v.done > 0 ? LV_OPA_COVER : LV_OPA_TRANSP, LV_PART_INDICATOR);
    if (v.due > 0) {
        lv_obj_t* count = Label(fonts_.big, kText, std::to_string(v.done) + "/" + std::to_string(v.due));
        lv_obj_update_layout(count);
        lv_obj_set_pos(count, (kW - lv_obj_get_width(count)) / 2, kCy - lv_obj_get_height(count) / 2 - 8);
        Centered(fonts_.text, kMuted, "completos", kCy + 16);
    } else {
        Centered(fonts_.text, kMuted, "Hoy no toca", kCy - 20);
        Centered(fonts_.text, kMuted, "ninguno", kCy + 2);
    }

    // Under the ring: «Te quedan 2» or «¡Todo hecho!», then the streak in a lighter amber
    if (v.due > 0) {
        Centered(fonts_.title, v.done >= v.due ? kHabit : kText, v.left, 174);
    }
    Centered(fonts_.text, kStreak, "Racha: " + std::to_string(v.streak) + (v.streak == 1 ? " día" : " días"), 206);
}

void LatiddoInfoUi::ShowHabitList(lv_obj_t* parent, const LatiddoInfoHabitList& v) {
    if (page_ == Page::kHabitList && overlay_ != nullptr && v == habit_list_) {
        return;
    }
    habit_list_ = v;
    Begin(parent, Page::kHabitList);
    lv_obj_t* title = Label(fonts_.title, kHabit, "Hoy");
    lv_obj_set_pos(title, 12, 6);
    if (v.rows.empty()) {
        Centered(fonts_.title, kMuted, "Hoy no toca ninguno", 104);
        return;
    }
    // up to 8 rows of 25 px from y 38: the check (or an empty circle), the name, the detail
    const int32_t step = v.rows.size() > 6 ? 25 : 28;
    int32_t y = 40;
    for (const auto& r : v.rows) {
        lv_obj_t* mark = lv_obj_create(overlay_);
        lv_obj_remove_style_all(mark);
        lv_obj_set_size(mark, 16, 16);
        lv_obj_set_pos(mark, 12, y + 2);
        lv_obj_set_style_radius(mark, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_color(mark, lv_color_hex(r.skipped ? kMuted : kHabit), 0);
        lv_obj_set_style_border_width(mark, 2, 0);
        lv_obj_set_style_border_opa(mark, LV_OPA_COVER, 0);
        if (r.done) {
            lv_obj_set_style_bg_color(mark, lv_color_hex(kHabit), 0);
            lv_obj_set_style_bg_opa(mark, LV_OPA_COVER, 0);
            lv_obj_t* tick = Label(fonts_.icons, 0x000000, LV_SYMBOL_OK);
            lv_obj_set_parent(tick, mark);
            lv_obj_set_style_text_font(tick, &lv_font_montserrat_14, 0);
            lv_obj_center(tick);
        }
        lv_obj_t* detail = nullptr;
        int32_t detail_w = 0;
        if (!r.detail.empty()) {
            detail = Label(fonts_.text, r.done || r.skipped ? kMuted : kHabit, r.detail);
            lv_obj_update_layout(detail);
            detail_w = lv_obj_get_width(detail);
            lv_obj_set_pos(detail, kW - 12 - detail_w, y);
        }
        lv_obj_t* name = Label(fonts_.text, r.done || r.skipped ? kMuted : kText, r.name);
        lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_size(name, kW - 36 - 12 - (detail_w > 0 ? detail_w + 8 : 0), lv_font_get_line_height(fonts_.text));
        lv_obj_set_pos(name, 36, y);
        y += step;
    }
}

// ---------------------------------------------------------------- Claude Code notices

void LatiddoClaudeUi::ShowNeeds(lv_obj_t* layer, bool bright) {
    if (needs_ == nullptr) {
        needs_ = lv_obj_create(layer);
        lv_obj_remove_style_all(needs_);
        lv_obj_set_size(needs_, kW, kH);
        lv_obj_set_pos(needs_, 0, 0);
        lv_obj_set_style_bg_color(needs_, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(needs_, LV_OPA_COVER, 0);
        lv_obj_remove_flag(needs_, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_remove_flag(needs_, LV_OBJ_FLAG_CLICKABLE);
        auto line = [this](const lv_font_t* font, const char* text, int32_t y) {
            lv_obj_t* l = lv_label_create(needs_);
            lv_obj_set_style_text_font(l, font, 0);
            lv_label_set_text(l, text);
            lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_set_width(l, kW);
            lv_obj_set_pos(l, 0, y);
            return l;
        };
        lv_obj_t* sign = lv_image_create(needs_);
        lv_image_set_src(sign, &latiddo_claude_warning);
        // As on the Pulse (cc_status.h): "Claude" twice the size of "te necesita" (60 px bold, 30 px
        // regular). Centred as a block: the sign 36..106, "Claude" ink 122..167 (baseline: label
        // y + 60), "te necesita" ink 181..204 (baseline: label y + 30)
        lv_obj_set_pos(sign, (kW - latiddo_claude_warning.header.w) / 2, 36);
        needs_title_ = line(&latiddo_font_claude_bold_60, "Claude", 107);
        needs_text_ = line(fonts_.large, "te necesita", 174);
        needs_bright_ = -1;
    }
    lv_obj_move_foreground(needs_);
    if (needs_bright_ != static_cast<int>(bright)) {
        needs_bright_ = bright;
        const lv_color_t c = lv_color_hex(bright ? kOrange : kOrangeDim);
        lv_obj_set_style_text_color(needs_title_, c, 0);
        lv_obj_set_style_text_color(needs_text_, c, 0);
    }
}

void LatiddoClaudeUi::HideNeeds() {
    if (needs_ != nullptr) {
        lv_obj_delete(needs_);
        needs_ = nullptr;
        needs_title_ = nullptr;
        needs_text_ = nullptr;
        needs_bright_ = -1;
    }
}

void LatiddoClaudeUi::ShowBottom(lv_obj_t* layer, const std::string& text, bool big) {
    if (text.empty()) {
        if (bottom_ != nullptr) {
            lv_obj_delete(bottom_);
            bottom_ = nullptr;
            bottom_text_.clear();
            bottom_big_ = -1;
        }
        return;
    }
    if (bottom_ == nullptr) {
        bottom_ = lv_label_create(layer);
        lv_obj_set_style_text_color(bottom_, lv_color_hex(kOrange), 0);
        lv_obj_set_style_text_align(bottom_, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_width(bottom_, kW);
        bottom_text_.clear();
        bottom_big_ = -1;
    }
    if (bottom_big_ != static_cast<int>(big)) {
        bottom_big_ = big;
        lv_obj_set_style_text_font(bottom_, big ? fonts_.large : fonts_.text, 0);
        lv_obj_set_style_text_opa(bottom_, big ? LV_OPA_COVER : LV_OPA_80, 0);
        lv_obj_set_pos(bottom_, 0, big ? kH - 44 : kH - 26);
    }
    if (text != bottom_text_) {
        bottom_text_ = text;
        lv_label_set_text(bottom_, text.c_str());
    }
}

namespace {
// The Pulse's beat (LatiddoPulse/screen.h ccBeat): «lub-dub» once a second, 0..1
float PulseBeat(uint32_t t) {
    const uint32_t p = t % 1000;
    if (p < 70) return p / 70.0f;
    if (p < 170) return 1.0f - (p - 70) / 100.0f;
    if (p < 230) return 0.0f;
    if (p < 290) return 0.6f * (p - 230) / 60.0f;
    if (p < 390) return 0.6f * (1.0f - (p - 290) / 100.0f);
    return 0.0f;
}
}  // namespace

void LatiddoClaudeUi::WorkingBeat(lv_timer_t* timer) {
    auto* self = static_cast<LatiddoClaudeUi*>(lv_timer_get_user_data(timer));
    if (self->working_dot_ == nullptr) {
        return;
    }
    const int r = 3 + static_cast<int>(PulseBeat(lv_tick_get()) * 2.0f + 0.5f);
    if (r != self->working_r_) {
        self->working_r_ = r;
        lv_obj_set_size(self->working_dot_, 2 * r + 1, 2 * r + 1);
        lv_obj_center(self->working_dot_);
    }
}

void LatiddoClaudeUi::ShowWorking(lv_obj_t* layer, bool on, int count, const std::string& project) {
    const std::string text = on ? std::to_string(count) + "|" + (count == 1 ? project : std::string()) : std::string();
    if (on && working_ != nullptr && text != working_text_) {
        ShowWorking(layer, false);  // another count or project: drawn again
    }
    if (!on) {
        if (working_timer_ != nullptr) {
            lv_timer_delete(working_timer_);
            working_timer_ = nullptr;
        }
        if (working_ != nullptr) {
            lv_obj_delete(working_);
            working_ = nullptr;
            working_dot_ = nullptr;
            working_r_ = -1;
        }
        working_text_.clear();
        return;
    }
    if (working_ != nullptr) {
        return;
    }
    working_text_ = text;
    // The Pulse's colours: the dot and «trabajando» #FFB000 (ccColor), «Claude Code» #8B98A5
    constexpr uint32_t kAmber = 0xFFB000;
    constexpr uint32_t kGreyText = 0x8B98A5;
    working_ = lv_obj_create(layer);
    lv_obj_remove_style_all(working_);
    lv_obj_set_size(working_, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(working_, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(working_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(working_, 0, 0);
    lv_obj_remove_flag(working_, LV_OBJ_FLAG_CLICKABLE);
    // The dot's square (11 x 11, its largest radius 5), then 7 px, as the Pulse
    lv_obj_t* box = lv_obj_create(working_);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, 11, 11);
    lv_obj_set_style_margin_right(box, 7, 0);
    working_dot_ = lv_obj_create(box);
    lv_obj_remove_style_all(working_dot_);
    lv_obj_set_style_radius(working_dot_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(working_dot_, lv_color_hex(kAmber), 0);
    lv_obj_set_style_bg_opa(working_dot_, LV_OPA_COVER, 0);
    lv_obj_set_size(working_dot_, 7, 7);
    lv_obj_center(working_dot_);
    working_r_ = 3;
    auto part = [&](uint32_t color, const std::string& s) {
        lv_obj_t* l = lv_label_create(working_);
        lv_obj_set_style_text_font(l, fonts_.text, 0);
        lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
        lv_label_set_text(l, s.c_str());
        return l;
    };
    if (count >= 2) {
        part(kGreyText, "Claude Code · ");
        part(kAmber, std::to_string(count) + " trabajando");
    } else if (!project.empty()) {
        // «Claude Code trabajando» already takes the whole width (240 px): the project in its place,
        // «● latiddo-web · trabajando», cut with dots so that the line stays within the screen
        lv_obj_t* name = part(kGreyText, project);
        part(kGreyText, " · ");
        part(kAmber, "trabajando");
        lv_obj_update_layout(working_);
        const int32_t over = lv_obj_get_width(working_) - (kW - 16);
        if (over > 0) {
            lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
            // one line: with its height fixed LVGL cuts it with dots instead of wrapping it
            lv_obj_set_size(name, std::max<int32_t>(24, lv_obj_get_width(name) - over),
                            lv_font_get_line_height(fonts_.text));
        }
    } else {
        part(kGreyText, "Claude Code ");
        part(kAmber, "trabajando");
    }
    lv_obj_update_layout(working_);
    lv_obj_set_pos(working_, (kW - lv_obj_get_width(working_)) / 2, kWorkingY);
    working_timer_ = lv_timer_create(WorkingBeat, 30, this);
}

void LatiddoClaudeUi::ShowDot(lv_obj_t* layer, bool on) {
    if (!on) {
        if (dot_ != nullptr) {
            lv_obj_delete(dot_);
            dot_ = nullptr;
        }
        return;
    }
    if (dot_ == nullptr) {
        dot_ = lv_obj_create(layer);
        lv_obj_remove_style_all(dot_);
        lv_obj_set_size(dot_, 8, 8);
        lv_obj_set_pos(dot_, kW - 14, kH - 14);
        lv_obj_set_style_radius(dot_, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot_, lv_color_hex(kOrange), 0);
        lv_obj_set_style_bg_opa(dot_, LV_OPA_COVER, 0);
        lv_obj_remove_flag(dot_, LV_OBJ_FLAG_CLICKABLE);
    }
}
