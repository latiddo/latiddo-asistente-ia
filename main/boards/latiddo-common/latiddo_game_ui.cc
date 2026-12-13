#include "latiddo_game_ui.h"

#include <string>

#include "latiddo_menu_ui.h"

LV_IMAGE_DECLARE(latiddo_heart);         // latiddo_heart.c: 132 x 132 on #0c0e1a
LV_IMAGE_DECLARE(latiddo_heart_happy);   // the same with the eyes of «Contento» (tools/gen_heart.py --happy)
LV_IMAGE_DECLARE(latiddo_heart_scared);  // the same with the eyes of a fright (tools/gen_heart.py --scared)

namespace {

using latiddo_game_rules::State;

constexpr int32_t kW = 240;
constexpr int32_t kH = 240;
// The five lights: in a dark housing at the top
constexpr int32_t kHousingX = 8;
constexpr int32_t kHousingY = 16;
constexpr int32_t kHousingW = kW - 2 * kHousingX;
constexpr int32_t kHousingH = 54;
constexpr int32_t kLightD = 34;
constexpr int32_t kLightStep = 44;
// The start screen and the lights
constexpr int32_t kQuestionY = 92;       // «¿Tienes reflejos / de piloto?», two lines
constexpr int32_t kStartKeyY = 164;      // «PWR para empezar»
constexpr int32_t kLeaveY = 192;         // «Mantén PWR para salir»
constexpr int32_t kAttentionY = 122;     // «Atento…»
// A result: the heart small at the top, the time, the record, the keys at the bottom
constexpr int32_t kHeartY = 48;          // its centre
constexpr int32_t kHeartScale = 128;     // 256 = 132 px: 66 px
constexpr int32_t kTimeY = 86;
constexpr int32_t kRecordY = 150;
constexpr int32_t kMissY = 100;          // «Salida en falso», «Se acabó el tiempo»
constexpr int32_t kMissHintY = 142;

lv_obj_t* Plain(lv_obj_t* parent) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

lv_obj_t* Label(lv_obj_t* parent, const lv_font_t* font, uint32_t color, const std::string& text, int32_t y) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(l, kW);
    lv_label_set_text(l, text.c_str());
    lv_obj_set_pos(l, 0, y);
    return l;
}

lv_obj_t* Text(lv_obj_t* parent, const lv_font_t* font, uint32_t color, const char* text) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text(l, text);
    return l;
}

lv_obj_t* Row(lv_obj_t* parent, int32_t gap) {
    lv_obj_t* row = Plain(parent);
    lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, gap, 0);
    return row;
}

void Centre(lv_obj_t* row, int32_t y) {
    lv_obj_update_layout(row);
    lv_obj_set_pos(row, (kW - lv_obj_get_width(row)) / 2, y);
}

// The heart beating: about a tenth bigger and back, every 420 ms
void Beat(lv_obj_t* heart, int32_t scale) {
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, heart);
    lv_anim_set_values(&a, scale, scale * 11 / 10);
    lv_anim_set_duration(&a, 140);
    lv_anim_set_playback_duration(&a, 280);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_exec_cb(&a, [](void* obj, int32_t v) { lv_image_set_scale(static_cast<lv_obj_t*>(obj), v); });
    lv_anim_start(&a);
}

}  // namespace

void LatiddoGameUi::Hide() {
    if (root_ != nullptr) {
        lv_obj_delete(root_);  // its heart's beat goes with it (LVGL deletes an object's animations)
        root_ = nullptr;
    }
    for (auto& l : lights_) {
        l = nullptr;
    }
    state_ = State::kOff;
}

void LatiddoGameUi::StyleLight(lv_obj_t* l, bool on) {
    lv_obj_set_style_bg_color(l, lv_color_hex(on ? kRed : kLightOff), 0);
    lv_obj_set_style_border_color(l, lv_color_hex(on ? kRedRim : kLightRim), 0);
    lv_obj_set_style_border_width(l, on ? 3 : 2, 0);
}

bool LatiddoGameUi::SetLights(const latiddo_game_rules::View& v) {
    if (root_ == nullptr || state_ != State::kLights || v.state != State::kLights || lights_[0] == nullptr) {
        return false;
    }
    for (int i = 0; i < latiddo_game_rules::kLights; i++) {
        StyleLight(lights_[i], i < v.lights);
    }
    return true;
}

void LatiddoGameUi::Lights(int on) {
    lv_obj_t* housing = Plain(root_);
    lv_obj_set_size(housing, kHousingW, kHousingH);
    lv_obj_set_pos(housing, kHousingX, kHousingY);
    lv_obj_set_style_radius(housing, 14, 0);
    lv_obj_set_style_bg_color(housing, lv_color_hex(kHousing), 0);
    lv_obj_set_style_bg_opa(housing, LV_OPA_COVER, 0);
    const int32_t first = (kW - (4 * kLightStep)) / 2;  // the centre of the first light
    for (int i = 0; i < latiddo_game_rules::kLights; i++) {
        lv_obj_t* l = Plain(root_);
        lv_obj_set_size(l, kLightD, kLightD);
        lv_obj_set_pos(l, first + i * kLightStep - kLightD / 2, kHousingY + (kHousingH - kLightD) / 2);
        lv_obj_set_style_radius(l, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(l, LV_OPA_COVER, 0);
        StyleLight(l, i < on);
        lights_[i] = l;
    }
}

void LatiddoGameUi::KeyLine(int32_t y, const char* one_button, const char* with_key, uint32_t color,
                            latiddo_menu::Keys keys) {
    if (keys == latiddo_menu::Keys::kOneButton) {
        Label(root_, fonts_.text, color, one_button, y);
        return;
    }
    // «PWR para empezar» or «● para empezar» (the fonts have no «●»: a drawn dot); «Mantén PWR
    // para salir» or «Mantén ● para salir»
    lv_obj_t* row = Row(root_, 5);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    const std::string text = with_key;
    const size_t at = text.find('*');
    // the gap of the row stands for the spaces around the key
    std::string before = at == std::string::npos ? "" : text.substr(0, at);
    std::string after = at == std::string::npos ? text : text.substr(at + 1);
    while (!before.empty() && before.back() == ' ') {
        before.pop_back();
    }
    while (!after.empty() && after.front() == ' ') {
        after.erase(after.begin());
    }
    if (!before.empty()) {
        Text(row, fonts_.text, color, before.c_str());
    }
    if (pwr_key_) {
        Text(row, fonts_.text, color, "PWR");
    } else {
        lv_obj_t* d = Plain(row);
        lv_obj_set_size(d, 9, 9);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(d, lv_color_hex(color), 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    }
    Text(row, fonts_.text, color, after.c_str());
    Centre(row, y);
}

void LatiddoGameUi::Show(lv_obj_t* layer, const latiddo_game_rules::View& v, latiddo_menu::Keys keys) {
    Hide();
    root_ = lv_obj_create(layer);
    lv_obj_remove_style_all(root_);
    lv_obj_remove_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(root_, kW, kH);
    lv_obj_set_pos(root_, 0, 0);
    lv_obj_set_style_bg_color(root_, lv_color_hex(kBg), 0);
    lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);
    lv_obj_move_foreground(root_);
    state_ = v.state;

    switch (v.state) {
        case State::kStart:
            Lights(0);
            Label(root_, fonts_.title, kText, "¿Tienes reflejos\nde piloto?", kQuestionY);
            KeyLine(kStartKeyY, "Clic para empezar", "*para empezar", kAmber, keys);
            KeyLine(kLeaveY, "Mantén para salir", "Mantén *para salir", kMuted, keys);
            return;
        case State::kLights:
            Lights(v.lights);
            Label(root_, fonts_.large, kText, "Atento...", kAttentionY);
            return;
        case State::kGo:
            Lights(0);  // all out at once: the cue, nothing else on screen
            return;
        case State::kOff:
            return;
        default:
            break;
    }

    // A result: the heart at the top (happy on a record, scared on a false start, faint when slow)
    const lv_image_dsc_t* src = v.state == State::kResult && v.record ? &latiddo_heart_happy
                              : v.state == State::kEarly              ? &latiddo_heart_scared
                                                                      : &latiddo_heart;
    lv_obj_t* heart = lv_image_create(root_);
    lv_image_set_src(heart, src);
    lv_image_set_pivot(heart, latiddo_heart.header.w / 2, latiddo_heart.header.h / 2);
    lv_image_set_scale(heart, kHeartScale);
    lv_obj_set_pos(heart, (kW - latiddo_heart.header.w) / 2, kHeartY - latiddo_heart.header.h / 2);
    lv_obj_set_style_image_opa(heart, v.state == State::kSlow ? LV_OPA_30 : LV_OPA_COVER, 0);
    if (v.state == State::kResult && v.record) {
        Beat(heart, kHeartScale);
    }

    switch (v.state) {
        case State::kResult: {
            // the time big, in the 7-segment digits, «ms» beside it
            lv_obj_t* row = Row(root_, 6);
            const uint32_t color = v.record ? kAmber : kText;
            Text(row, fonts_.clock, color, std::to_string(v.ms).c_str());
            lv_obj_t* unit = Text(row, fonts_.title, color, "ms");
            lv_obj_set_style_pad_bottom(unit, 6, 0);
            Centre(row, kTimeY);
            if (v.record) {
                Label(root_, fonts_.title, kAmber, "¡Récord!", kRecordY);
            } else {
                Label(root_, fonts_.text, kMuted, "Récord: " + std::to_string(v.best) + " ms", kRecordY + 2);
            }
            break;
        }
        case State::kEarly:
            Label(root_, fonts_.large, kAmber, "Salida en falso", kMissY);
            Label(root_, fonts_.text, kMuted, "Espera a que se apaguen", kMissHintY);
            break;
        case State::kSlow:
            Label(root_, fonts_.title, kText, "Se acabó el tiempo", kMissY + 6);
            Label(root_, fonts_.text, kMuted, "Pulsa al apagarse las luces", kMissHintY);
            break;
        default:
            break;
    }
    LatiddoMenuUi::DrawKeyBar(root_, fonts_, keys, LatiddoKeyBar::kGame, kH - LatiddoMenuUi::kBarH);
}
