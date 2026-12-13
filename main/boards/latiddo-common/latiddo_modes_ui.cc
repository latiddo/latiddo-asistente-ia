#include "latiddo_modes_ui.h"

#include "latiddo_menu_ui.h"  // the bar of the keys

#include <cmath>
#include <cstdio>

namespace {

constexpr int32_t kW = 240;
constexpr int32_t kH = 240;
constexpr uint32_t kText = LatiddoInfoUi::kText;
constexpr uint32_t kMuted = LatiddoInfoUi::kMuted;
constexpr uint32_t kTrack = LatiddoInfoUi::kTrack;

lv_obj_t* Plain(lv_obj_t* parent) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    return o;
}

lv_obj_t* Line(lv_obj_t* parent, const lv_font_t* font, uint32_t color, const std::string& text, int32_t y,
               int32_t width = kW - 16) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(l, width);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
    lv_label_set_text(l, text.c_str());
    lv_obj_set_pos(l, (kW - width) / 2, y);
    return l;
}

// The habit's ring: 64 px, centre (120, 50)
constexpr int32_t kRingD = 64;
constexpr int32_t kRingCy = 50;

void ArcValue(void* arc, int32_t v) {
    lv_arc_set_value(static_cast<lv_obj_t*>(arc), v);
}

// A dot of the burst. User data: its angle (bits 0-9), where it starts and ends (bits 10-17,
// 18-25); the anim value is its distance from the centre. Solid for the first half, then it fades.
void DotStep(void* obj, int32_t r) {
    lv_obj_t* dot = static_cast<lv_obj_t*>(obj);
    const uint32_t data = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(lv_obj_get_user_data(dot)));
    const int32_t deg = static_cast<int32_t>(data & 0x3FF);
    const int32_t r0 = static_cast<int32_t>((data >> 10) & 0xFF), r1 = static_cast<int32_t>((data >> 18) & 0xFF);
    const float rad = static_cast<float>(deg) * 3.14159265f / 180.0f;
    lv_obj_set_pos(dot, 120 + static_cast<int32_t>(std::cos(rad) * r) - 3, kRingCy + static_cast<int32_t>(std::sin(rad) * r) - 3);
    const int32_t mid = (r0 + r1) / 2;
    const int32_t fade = r <= mid || r1 <= mid ? 255 : 255 - (r - mid) * 255 / (r1 - mid);
    lv_obj_set_style_bg_opa(dot, static_cast<lv_opa_t>(fade < 0 ? 0 : fade), 0);
}

void* DotData(int32_t deg, int32_t r0, int32_t r1) {
    return reinterpret_cast<void*>(static_cast<uintptr_t>((deg & 0x3FF) | ((r0 & 0xFF) << 10) | ((r1 & 0xFF) << 18)));
}

}  // namespace

// ---------------------------------------------------------------- habits

lv_obj_t* LatiddoHabitUi::Begin(lv_obj_t* layer, uint32_t bg) {
    Hide();
    root_ = Plain(layer);
    lv_obj_set_size(root_, kW, kH);
    lv_obj_set_pos(root_, 0, 0);
    lv_obj_set_style_bg_color(root_, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);
    lv_obj_move_foreground(root_);
    return root_;
}

void LatiddoHabitUi::Hide() {
    if (root_ != nullptr) {
        lv_obj_delete(root_);  // its animations (the arc, the dots) go with their objects
        root_ = nullptr;
    }
    kind_ = 0;
    timer_arc_ = nullptr;
    timer_text_ = nullptr;
    timer_left_ = -1;
}

// value 0..100
lv_obj_t* LatiddoHabitUi::Ring(int32_t cy, int32_t d, int32_t width, int value) {
    lv_obj_t* arc = lv_arc_create(root_);
    lv_obj_set_size(arc, d, d);
    lv_obj_set_pos(arc, (kW - d) / 2, cy - d / 2);
    lv_arc_set_rotation(arc, 270);
    lv_arc_set_bg_angles(arc, 0, 360);
    lv_arc_set_range(arc, 0, 100);
    lv_arc_set_value(arc, value);
    lv_obj_remove_style(arc, nullptr, LV_PART_KNOB);
    lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_pad_all(arc, 0, 0);
    lv_obj_set_style_arc_width(arc, width, LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, width, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, lv_color_hex(kDim), LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc, lv_color_hex(kHabit), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
    return arc;
}

void LatiddoHabitUi::Burst(int32_t cx, int32_t cy, int32_t r0, int32_t r1) {
    for (int k = 0; k < 12; k++) {
        lv_obj_t* dot = Plain(root_);
        lv_obj_set_size(dot, 6, 6);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, lv_color_hex(k % 2 ? kStreak : kHabit), 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        lv_obj_set_user_data(dot, DotData(k * 30 + 15, r0, r1));
        lv_obj_set_style_translate_x(dot, cx - 120, 0);
        lv_obj_set_style_translate_y(dot, cy - kRingCy, 0);
        DotStep(dot, r0);
        lv_anim_t d;
        lv_anim_init(&d);
        lv_anim_set_var(&d, dot);
        lv_anim_set_exec_cb(&d, DotStep);
        lv_anim_set_values(&d, r0, r1);
        lv_anim_set_delay(&d, 250);
        lv_anim_set_duration(&d, 800);
        lv_anim_set_path_cb(&d, lv_anim_path_ease_out);
        lv_anim_start(&d);
    }
}

void LatiddoHabitUi::ShowAlert(lv_obj_t* layer, const Notice& n, uint32_t seq) {
    if (root_ != nullptr && kind_ == 1 && seq_ == seq) {
        lv_obj_move_foreground(root_);
        return;
    }
    Begin(layer);
    kind_ = 1;
    seq_ = seq;
    // the ring still to fill; an amount shows its progress inside
    int value = 0;
    if (n.kind == 1) {
        int done = 0, goal = 1;
        if (std::sscanf(n.progress.c_str(), "%d/%d", &done, &goal) == 2 && goal > 0) {
            value = done * 100 / goal;
        }
    }
    Ring(kRingCy, kRingD, 7, value);
    if (n.kind == 1) {
        lv_obj_t* p = Line(root_, fonts_.title, kText, n.progress, 0, 60);
        lv_obj_update_layout(p);
        lv_obj_set_y(p, kRingCy - lv_obj_get_height(p) / 2);
    }
    Line(root_, fonts_.text, kMuted, "Hábito · " + n.time + (n.snoozed ? " · pospuesto" : ""), 86);
    // 30 px, two lines at most; one line sits lower
    lv_obj_t* l = Line(root_, fonts_.large, kText, n.name, 108);
    lv_obj_update_layout(l);
    const int32_t line = lv_font_get_line_height(fonts_.large);
    if (lv_obj_get_height(l) > 2 * line) {
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_height(l, 2 * line);
    } else if (lv_obj_get_height(l) <= line) {
        lv_obj_set_y(l, 108 + line / 2);
    }
    const std::string key = n.vol_keys ? "PWR: " : "Un clic: ";
    const std::string click = n.kind == 1 ? key + "+1"
                            : n.kind == 2 ? key + "empezar " + n.goal
                                          : key + "hecho";
    Line(root_, fonts_.title, kHabit, click, 188);
    Line(root_, fonts_.text, kMuted, n.vol_keys ? "VOL+: 15 min · VOL-: hoy no" : "Doble: 15 min · 3 clics: hoy no", 214);
}

void LatiddoHabitUi::ShowCelebration(lv_obj_t* layer, const std::string& name, const std::string& headline,
                                     bool all_done, int streak, uint32_t seq) {
    if (root_ != nullptr && kind_ == 2 && seq_ == seq) {
        lv_obj_move_foreground(root_);
        return;
    }
    const std::string racha = "Racha: " + std::to_string(streak) + (streak == 1 ? " día" : " días");
    if (all_done) {
        // the day complete: the Latiddo heart in a burst of amber dots (its own background, #0c0e1a)
        Begin(layer, 0x0C0E1A);
        kind_ = 2;
        seq_ = seq;
        lv_obj_t* heart = lv_image_create(root_);
        lv_image_set_src(heart, &latiddo_heart);
        lv_image_set_pivot(heart, latiddo_heart.header.w / 2, latiddo_heart.header.h / 2);
        lv_image_set_scale(heart, 190);
        lv_obj_set_pos(heart, (kW - latiddo_heart.header.w) / 2, 80 - latiddo_heart.header.h / 2);
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, heart);
        lv_anim_set_exec_cb(&a, [](void* obj, int32_t v) { lv_image_set_scale(static_cast<lv_obj_t*>(obj), v); });
        lv_anim_set_values(&a, 150, 200);
        lv_anim_set_duration(&a, 420);
        lv_anim_set_playback_duration(&a, 420);
        lv_anim_set_repeat_count(&a, 2);
        lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
        lv_anim_start(&a);
        Burst(120, 80, 52, 96);
        Line(root_, fonts_.title, kHabit, "¡Todo hecho hoy!", 152);
        Line(root_, fonts_.large, kStreak, racha, 184);
        return;
    }
    Begin(layer);
    kind_ = 2;
    seq_ = seq;
    // the ring fills (0.45 s), then the check; a burst of 12 dots
    lv_obj_t* arc = Ring(kRingCy, kRingD, 7, 0);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, arc);
    lv_anim_set_exec_cb(&a, ArcValue);
    lv_anim_set_values(&a, 0, 100);
    lv_anim_set_duration(&a, 450);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
    lv_obj_t* check = lv_label_create(root_);
    lv_obj_set_style_text_font(check, fonts_.big, 0);
    lv_obj_set_style_text_color(check, lv_color_hex(kHabit), 0);
    lv_label_set_text(check, LV_SYMBOL_OK);
    lv_obj_update_layout(check);
    lv_obj_set_pos(check, 120 - lv_obj_get_width(check) / 2, kRingCy - lv_obj_get_height(check) / 2);
    Burst(120, kRingCy, 34, 74);
    lv_obj_t* l = Line(root_, fonts_.large, kText, name, 112);
    lv_obj_update_layout(l);
    if (lv_obj_get_height(l) > 2 * lv_font_get_line_height(fonts_.large)) {
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_height(l, 2 * lv_font_get_line_height(fonts_.large));
    }
    Line(root_, fonts_.large, kHabit, headline, 194);
}

void LatiddoHabitUi::ShowTimer(lv_obj_t* layer, const std::string& name, int left_s, int total_s) {
    if (root_ == nullptr || kind_ != 3 || timer_name_ != name) {
        Begin(layer);
        kind_ = 3;
        timer_name_ = name;
        lv_obj_t* t = Line(root_, fonts_.title, kHabit, name, 8);
        lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_height(t, lv_font_get_line_height(fonts_.title));
        timer_arc_ = Ring(118, 150, 12, 0);
        timer_text_ = lv_label_create(root_);
        lv_obj_set_style_text_font(timer_text_, fonts_.big, 0);
        lv_obj_set_style_text_color(timer_text_, lv_color_hex(kText), 0);
        lv_obj_set_style_text_align(timer_text_, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_width(timer_text_, kW);
        lv_obj_set_pos(timer_text_, 0, 118 - lv_font_get_line_height(fonts_.big) / 2);
        Line(root_, fonts_.text, kMuted, "Doble: parar", 214);
        timer_left_ = -1;
    }
    lv_obj_move_foreground(root_);
    if (left_s == timer_left_) {
        return;
    }
    timer_left_ = left_s;
    char buf[16];
    lv_snprintf(buf, sizeof(buf), "%d:%02d", left_s / 60, left_s % 60);
    lv_label_set_text(timer_text_, buf);
    const int done = total_s > 0 ? (total_s - left_s) * 100 / total_s : 0;
    lv_arc_set_value(timer_arc_, done < 0 ? 0 : done > 100 ? 100 : done);
}

// ---------------------------------------------------------------- flight: the band

void LatiddoFlightUi::ShowBand(lv_obj_t* parent, const Band& b) {
    if (band_ == nullptr) {
        band_ = Plain(parent);
        lv_obj_set_size(band_, kW, kH - kBandY);
        lv_obj_set_pos(band_, 0, kBandY);
        lv_obj_set_style_bg_color(band_, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(band_, LV_OPA_COVER, 0);  // hides the bottom message behind it
        band_icon_ = lv_image_create(band_);
        lv_image_set_src(band_icon_, &latiddo_plane_22);
        band_approx_ = lv_image_create(band_);
        lv_image_set_src(band_approx_, &latiddo_approx_16);
        band_main_ = lv_label_create(band_);
        lv_obj_set_style_text_font(band_main_, fonts_.title, 0);
        lv_obj_set_style_text_color(band_main_, lv_color_hex(kCyan), 0);
        band_sub_ = lv_label_create(band_);
        lv_obj_set_style_text_font(band_sub_, fonts_.text, 0);
        lv_obj_set_style_text_color(band_sub_, lv_color_hex(kMuted), 0);
        lv_obj_set_style_text_align(band_sub_, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_width(band_sub_, kW);
        lv_obj_set_pos(band_sub_, 0, 29);
        band_track_ = Plain(band_);
        lv_obj_set_size(band_track_, 180, 4);
        lv_obj_set_pos(band_track_, 30, 78);
        lv_obj_set_style_radius(band_track_, 2, 0);
        lv_obj_set_style_bg_color(band_track_, lv_color_hex(kCyan), 0);
        lv_obj_set_style_bg_opa(band_track_, LV_OPA_30, 0);
        band_fill_ = Plain(band_track_);
        lv_obj_set_size(band_fill_, 0, 4);
        lv_obj_set_style_radius(band_fill_, 2, 0);
        lv_obj_set_style_bg_color(band_fill_, lv_color_hex(kCyan), 0);
        lv_obj_set_style_bg_opa(band_fill_, LV_OPA_COVER, 0);
        band_valid_ = false;
    }
    lv_obj_remove_flag(band_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(band_);
    if (band_valid_ && b == band_view_) {
        return;
    }
    band_view_ = b;
    band_valid_ = true;
    // The plane (and «≈») and the main text centred together on one line
    lv_label_set_text(band_main_, b.main.c_str());
    lv_obj_update_layout(band_main_);
    const int32_t approx_w = b.approx ? 16 + 4 : 0;
    const int32_t w = 22 + 8 + approx_w + lv_obj_get_width(band_main_);
    const int32_t x = (kW - w) / 2;
    lv_obj_set_pos(band_icon_, x, 6);
    if (b.approx) {
        lv_obj_remove_flag(band_approx_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(band_approx_, x + 30, 10);
    } else {
        lv_obj_add_flag(band_approx_, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_set_pos(band_main_, x + 30 + approx_w, 5);
    lv_label_set_text(band_sub_, b.sub.c_str());
    if (b.progress < 0) {
        lv_obj_add_flag(band_track_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_remove_flag(band_track_, LV_OBJ_FLAG_HIDDEN);
        const int p = b.progress > 1000 ? 1000 : b.progress;
        lv_obj_set_width(band_fill_, 180 * p / 1000);
    }
}

void LatiddoFlightUi::HideBand() {
    if (band_ != nullptr) {
        lv_obj_add_flag(band_, LV_OBJ_FLAG_HIDDEN);
    }
}

// ---------------------------------------------------------------- flight: full screens

std::string LatiddoFlightUi::HintText(Hint hint) const {
    const bool vol = keys_ == latiddo_menu::Keys::kVolume;
    switch (hint) {
        case Hint::kClose: return vol ? "PWR: cerrar" : "Clic: cerrar";
        case Hint::kNext: return vol ? "VOL: siguiente · PWR: salir" : "Clic: siguiente · Mantén: salir";
        case Hint::kBack: return vol ? "PWR: volver" : "Clic: volver";
        case Hint::kBreathe: return vol ? "VOL: respirar · PWR: salir" : "Clic: respirar · Mantén: salir";
        case Hint::kCount: return vol ? "PWR: hecho · Mantén: salir" : "Clic: hecho · Mantén: salir";
        case Hint::kGuide: return vol ? "PWR: seguir · Mantén: atrás" : "Doble: seguir · Mantén: atrás";
    }
    return "";
}

lv_obj_t* LatiddoFlightUi::FullScreen(lv_obj_t* parent) {
    lv_obj_t* o = Plain(parent);
    lv_obj_set_size(o, kW, kH);
    lv_obj_set_pos(o, 0, 0);
    lv_obj_set_style_bg_color(o, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_move_foreground(o);
    return o;
}

void LatiddoFlightUi::ShowNotice(lv_obj_t* parent, const std::string& lead, const std::string& text, uint32_t seq) {
    if (notice_ != nullptr && notice_seq_ == seq) {
        lv_obj_move_foreground(notice_);
        return;
    }
    HideNotice();
    notice_ = FullScreen(parent);
    notice_seq_ = seq;
    lv_obj_set_style_bg_color(notice_, lv_color_hex(0x0C0E1A), 0);  // as the other screens
    lv_obj_t* plane = lv_image_create(notice_);
    lv_image_set_src(plane, &latiddo_plane_40);
    lv_obj_set_pos(plane, (kW - 40) / 2, 12);
    Line(notice_, fonts_.title, kCyan, lead, 56);
    lv_obj_t* body = Line(notice_, fonts_.title, kText, text, 84, kW - 20);
    lv_obj_update_layout(body);
    const int32_t room = 208 - 84;  // 4 lines
    if (lv_obj_get_height(body) > room) {
        lv_label_set_long_mode(body, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_height(body, room);
    }
    Line(notice_, fonts_.text, kMuted, HintText(Hint::kClose), 214);
}

void LatiddoFlightUi::ShowAnchor(lv_obj_t* parent, int step, int left) {
    if (anchor_ != nullptr && anchor_step_ == step && anchor_left_ == left) {
        lv_obj_move_foreground(anchor_);
        return;
    }
    HideAnchor();
    anchor_ = FullScreen(parent);
    anchor_step_ = step;
    anchor_left_ = left;
    lv_obj_set_style_bg_color(anchor_, lv_color_hex(0x0C0E1A), 0);  // as the breathing
    Line(anchor_, fonts_.text, kMuted, "Anclarme · 5-4-3-2-1", 8);
    if (step >= latiddo_flight_rules::kAnchorSteps) {
        Line(anchor_, fonts_.large, kCyan, "Bien hecho.", 78);
        Line(anchor_, fonts_.large, kText, "Sigues aquí", 122);
        LatiddoMenuUi::DrawKeyBar(anchor_, fonts_, keys_, LatiddoKeyBar::kBack, kH - LatiddoMenuUi::kBarH);
        return;
    }
    // five dots: the steps done and this one in cyan
    constexpr int32_t kDot = 8, kGap = 10;
    const int32_t x0 = (kW - (5 * kDot + 4 * kGap)) / 2;
    for (int k = 0; k < latiddo_flight_rules::kAnchorSteps; k++) {
        lv_obj_t* d = Plain(anchor_);
        lv_obj_set_size(d, kDot, kDot);
        lv_obj_set_pos(d, x0 + k * (kDot + kGap), 38);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(d, lv_color_hex(k <= step ? kCyan : kTrack), 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    }
    const latiddo_flight_rules::AnchorStep a = latiddo_flight_rules::Anchor(step);
    Line(anchor_, fonts_.big, kCyan, std::to_string(left > 0 ? left : a.count), 58);
    lv_obj_t* text = Line(anchor_, fonts_.large, kText, a.text, 116);
    lv_obj_update_layout(text);
    if (lv_obj_get_height(text) <= lv_font_get_line_height(fonts_.large)) {
        lv_obj_set_y(text, 132);  // one line: in the middle of the room
    }
    LatiddoMenuUi::DrawKeyBar(anchor_, fonts_, keys_, LatiddoKeyBar::kCount, kH - LatiddoMenuUi::kBarH);
}

void LatiddoFlightUi::ShowAsk(lv_obj_t* parent, const std::string& duration) {
    if (ask_ == nullptr) {
        ask_ = FullScreen(parent);
        lv_obj_set_style_bg_color(ask_, lv_color_hex(0x0C0E1A), 0);
        lv_obj_t* plane = lv_image_create(ask_);
        lv_image_set_src(plane, &latiddo_plane_40);
        lv_obj_set_pos(plane, (kW - 40) / 2, 16);
        Line(ask_, fonts_.large, kCyan, "¿Modo viaje?", 62);
        ask_duration_ = Line(ask_, fonts_.title, kText, "", 108);
        Line(ask_, fonts_.text, kMuted, "PLUS: +10 min", 140);
        Line(ask_, fonts_.text, kMuted, "Doble PLUS: -10 min", 160);
        Line(ask_, fonts_.title, LatiddoInfoUi::kAmber, "Clic: sí · Doble: no", 196);
        ask_text_.clear();
    }
    lv_obj_move_foreground(ask_);
    if (duration != ask_text_) {
        ask_text_ = duration;
        lv_label_set_text(ask_duration_, ("Vuelo de " + duration).c_str());
    }
}

void LatiddoFlightUi::HideAsk() {
    if (ask_ != nullptr) {
        lv_obj_delete(ask_);
        ask_ = nullptr;
        ask_duration_ = nullptr;
    }
}

void LatiddoFlightUi::ShowGuide(lv_obj_t* parent, latiddo_flight_rules::Guide guide, int step,
                                const std::string& countdown) {
    if (guide_ != nullptr && guide_kind_ == guide && guide_step_ == step && guide_countdown_ == countdown) {
        lv_obj_move_foreground(guide_);
        return;
    }
    HideGuide();
    guide_ = FullScreen(parent);
    guide_kind_ = guide;
    guide_step_ = step;
    guide_countdown_ = countdown;
    lv_obj_set_style_bg_color(guide_, lv_color_hex(0x0C0E1A), 0);
    const latiddo_flight_rules::GuideStep g = latiddo_flight_rules::GuideAt(guide, step);
    // the countdown is on: the plane and «Faltan 2 h 05» at the top, as the menu's state
    lv_obj_t* left = lv_label_create(guide_);
    lv_obj_set_style_text_font(left, fonts_.title, 0);
    lv_obj_set_style_text_color(left, lv_color_hex(kCyan), 0);
    lv_label_set_text(left, countdown.c_str());
    lv_obj_update_layout(left);
    const int32_t x = (kW - 22 - 8 - lv_obj_get_width(left)) / 2;
    lv_obj_t* plane = lv_image_create(guide_);
    lv_image_set_src(plane, &latiddo_plane_22);
    lv_obj_set_pos(plane, x, 5);
    lv_obj_set_pos(left, x + 22 + 8, 4);
    // the steps: done and this one in cyan
    const int n = latiddo_flight_rules::GuideSteps(guide);
    constexpr int32_t kDot = 6, kGap = 8;
    const int32_t x0 = (kW - (n * kDot + (n - 1) * kGap)) / 2;
    for (int k = 0; k < n; k++) {
        lv_obj_t* d = Plain(guide_);
        lv_obj_set_size(d, kDot, kDot);
        lv_obj_set_pos(d, x0 + k * (kDot + kGap), 34);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(d, lv_color_hex(k <= step ? kCyan : kTrack), 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    }
    // the text, 20 px (16 px when it does not fit), in the middle of the room between the dots and
    // the button
    constexpr int32_t kTop = 44, kBottom = 152;
    lv_obj_t* text = Line(guide_, fonts_.title, kText, g.text, 0, kW - 20);
    lv_obj_update_layout(text);
    if (lv_obj_get_height(text) > kBottom - kTop) {
        lv_obj_set_style_text_font(text, fonts_.text, 0);
        lv_obj_update_layout(text);
    }
    lv_obj_set_y(text, kTop + (kBottom - kTop - lv_obj_get_height(text)) / 2);
    // its button, in Latiddo's amber
    lv_obj_t* box = Plain(guide_);
    lv_obj_set_size(box, 160, 38);
    lv_obj_set_pos(box, (kW - 160) / 2, 158);
    lv_obj_set_style_radius(box, 12, 0);
    lv_obj_set_style_bg_color(box, lv_color_hex(LatiddoInfoUi::kAmber), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_t* label = lv_label_create(box);
    lv_obj_set_style_text_font(label, fonts_.title, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(0x241800), 0);
    lv_label_set_text(label, g.button);
    lv_obj_center(label);
    LatiddoMenuUi::DrawKeyBar(guide_, fonts_, keys_, LatiddoKeyBar::kGuide, kH - LatiddoMenuUi::kBarH);
}

void LatiddoFlightUi::HideGuide() {
    if (guide_ != nullptr) {
        lv_obj_delete(guide_);
        guide_ = nullptr;
    }
    guide_step_ = -1;
    guide_countdown_.clear();
}

void LatiddoFlightUi::ShowTurbulence(lv_obj_t* parent, int step) {
    if (turbulence_ != nullptr && turbulence_step_ == step) {
        lv_obj_move_foreground(turbulence_);
        return;
    }
    HideTurbulence();
    turbulence_ = FullScreen(parent);
    turbulence_step_ = step;
    lv_obj_set_style_bg_color(turbulence_, lv_color_hex(0x0C0E1A), 0);  // as the breathing
    const latiddo_flight_rules::TurbulenceStep t = latiddo_flight_rules::Turbulence(step);
    const bool title = t.title[0] != '\0';
    if (!title) {
        Line(turbulence_, fonts_.text, kMuted, "Turbulencia", 8);  // the first screen has it big
    }
    constexpr int32_t kDot = 8, kGap = 10;
    const int n = latiddo_flight_rules::kTurbulenceSteps;
    const int32_t x0 = (kW - (n * kDot + (n - 1) * kGap)) / 2;
    for (int k = 0; k < n; k++) {
        lv_obj_t* d = Plain(turbulence_);
        lv_obj_set_size(d, kDot, kDot);
        lv_obj_set_pos(d, x0 + k * (kDot + kGap), 38);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(d, lv_color_hex(k <= step ? kCyan : kTrack), 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    }
    lv_obj_t* head = title ? Line(turbulence_, fonts_.large, kCyan, t.title, 0) : nullptr;
    lv_obj_t* text = Line(turbulence_, fonts_.title, kText, t.text, 0, 200);
    lv_obj_set_style_text_line_space(text, 4, 0);
    lv_obj_update_layout(text);
    // the title and the text, centred together in the room between the dots and the hint
    const int32_t head_h = head != nullptr ? lv_font_get_line_height(fonts_.large) + 6 : 0;
    const int32_t top = 56 + (198 - 56 - head_h - lv_obj_get_height(text)) / 2;
    if (head != nullptr) {
        lv_obj_set_y(head, top);
    }
    lv_obj_set_y(text, top + head_h);
    LatiddoMenuUi::DrawKeyBar(turbulence_, fonts_, keys_, LatiddoKeyBar::kNext, kH - LatiddoMenuUi::kBarH);
}

void LatiddoFlightUi::HideTurbulence() {
    if (turbulence_ != nullptr) {
        lv_obj_delete(turbulence_);
        turbulence_ = nullptr;
    }
    turbulence_step_ = -1;
}

void LatiddoFlightUi::HideAnchor() {
    if (anchor_ != nullptr) {
        lv_obj_delete(anchor_);
        anchor_ = nullptr;
    }
    anchor_step_ = -1;
    anchor_left_ = -1;
}

void LatiddoFlightUi::HideNotice() {
    if (notice_ != nullptr) {
        lv_obj_delete(notice_);
        notice_ = nullptr;
    }
}

void LatiddoFlightUi::ShowBreath(lv_obj_t* parent, latiddo_flight_rules::Rhythm rhythm, int64_t elapsed_ms,
                                 int total_s, bool step) {
    if (breath_ != nullptr && rhythm == rhythm_ && step == breath_step_) {
        lv_obj_move_foreground(breath_);
        return;  // its own timer animates it
    }
    HideBreath();
    rhythm_ = rhythm;
    breath_step_ = step;
    breath_total_s_ = total_s;
    breath_start_tick_ = lv_tick_get() - static_cast<uint32_t>(elapsed_ms);
    breath_ = FullScreen(parent);
    // the heart's own background (#0c0e1a, latiddo_heart.c), so its square does not show
    lv_obj_set_style_bg_color(breath_, lv_color_hex(0x0C0E1A), 0);
    breath_left_ = Line(breath_, fonts_.text, kMuted, "", 6);
    breath_heart_ = lv_image_create(breath_);
    lv_image_set_src(breath_heart_, &latiddo_heart);
    lv_image_set_pivot(breath_heart_, latiddo_heart.header.w / 2, latiddo_heart.header.h / 2);
    lv_obj_set_pos(breath_heart_, (kW - latiddo_heart.header.w) / 2, 80 - latiddo_heart.header.h / 2);
    breath_word_ = Line(breath_, fonts_.large, kCyan, "", 134);
    breath_second_ = Line(breath_, fonts_.pct, kText, "", 172);
    // the bar of the keys, always: «Volver» (a step's breaths: «Seguir»)
    LatiddoMenuUi::DrawKeyBar(breath_, fonts_, keys_, step ? LatiddoKeyBar::kGuide : LatiddoKeyBar::kBack, kH - LatiddoMenuUi::kBarH);
    breath_word_text_.clear();
    breath_second_value_ = -1;
    breath_left_value_ = -1;
    BreathFrame();
    breath_timer_ = lv_timer_create(BreathTimer, 40, this);
}

void LatiddoFlightUi::HideBreath() {
    if (breath_timer_ != nullptr) {
        lv_timer_delete(breath_timer_);
        breath_timer_ = nullptr;
    }
    if (breath_ != nullptr) {
        lv_obj_delete(breath_);
        breath_ = nullptr;
    }
}

void LatiddoFlightUi::BreathTimer(lv_timer_t* t) {
    static_cast<LatiddoFlightUi*>(lv_timer_get_user_data(t))->BreathFrame();
}

void LatiddoFlightUi::BreathFrame() {
    if (breath_ == nullptr) {
        return;
    }
    const uint32_t ms = lv_tick_elaps(breath_start_tick_);
    const latiddo_flight_rules::BreathView v = latiddo_flight_rules::BreathAt(rhythm_, ms);
    // 50 % .. 80 % of the 132 px heart (room for the bar of the keys)
    const int32_t scale = 256 * (500 + 300 * v.size / 1000) / 1000;
    if (lv_image_get_scale(breath_heart_) != scale) {
        lv_image_set_scale(breath_heart_, scale);
    }
    if (breath_word_text_ != v.word) {
        breath_word_text_ = v.word;
        lv_label_set_text(breath_word_, v.word);
    }
    if (breath_second_value_ != v.second) {
        breath_second_value_ = v.second;
        lv_label_set_text(breath_second_, std::to_string(v.second).c_str());
    }
    int left = breath_total_s_ - static_cast<int>(ms / 1000);
    left = left < 0 ? 0 : left;
    if (left != breath_left_value_) {
        breath_left_value_ = left;
        char buf[24];
        lv_snprintf(buf, sizeof(buf), "Respira · %d:%02d", left / 60, left % 60);
        lv_label_set_text(breath_left_, buf);
    }
}

void LatiddoServerUi::Show(lv_obj_t* layer, const std::string& host, bool local, int left_s) {
    if (root_ != nullptr && host != host_) {
        Hide();  // another request (the last one expired): drawn again
    }
    if (root_ == nullptr) {
        host_ = host;
        root_ = Plain(layer);
        lv_obj_set_size(root_, kW, kH);
        lv_obj_set_pos(root_, 0, 0);
        lv_obj_set_style_bg_color(root_, lv_color_hex(0x0C0E1A), 0);
        lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);
        Line(root_, fonts_.large, LatiddoInfoUi::kAmber, "¿Cambiar de servidor?", 18);
        Line(root_, fonts_.title, kText, local ? "Servidor en casa" : "Servidor propio", 104);
        lv_obj_t* h = Line(root_, fonts_.text, kMuted, host, 132);
        lv_label_set_long_mode(h, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_height(h, 20);
        left_ = Line(root_, fonts_.text, kMuted, "", 162);
        Line(root_, fonts_.title, LatiddoInfoUi::kAmber, "Clic: sí · Doble: no", 196);
        left_s_ = -1;
    }
    lv_obj_move_foreground(root_);
    if (left_s != left_s_) {
        left_s_ = left_s;
        char buf[32];
        lv_snprintf(buf, sizeof(buf), "Se cancela en %d s", left_s);
        lv_label_set_text(left_, buf);
    }
}

void LatiddoServerUi::Hide() {
    if (root_ != nullptr) {
        lv_obj_delete(root_);
        root_ = nullptr;
        left_ = nullptr;
        host_.clear();
        left_s_ = -1;
    }
}
