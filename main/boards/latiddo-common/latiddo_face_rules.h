#ifndef LATIDDO_FACE_RULES_H
#define LATIDDO_FACE_RULES_H

#include <cstdint>
#include <cstring>
#include <initializer_list>

// The faces the portal offers and the colour of the eyes (0.6.6), without ESP-IDF or LVGL: the
// tables and the recolouring (tests/face_test.cc). The robot's part: latiddo_face.h.
//
// Every face of emoji/ draws its eyes in cyan #7DF0FF with softer shades at its edge: 75 %, 50 %
// and 25 % of the way from the heart's fill (#0C0E1A) or from the black background (#000000) to
// the cyan. None of the faces' other colours (amber, the blush, the fill) is one of those.
// Recolour: the same blend towards the new colour, so the edges stay soft.
namespace latiddo_face_rules {

// The 11 faces of «Cara: …» (emoji/<id>.gif), in the order of the portal's list
struct Face {
    const char* id;
    const char* name;
};
constexpr Face kFaces[] = {
    {"neutral", "Reposo"},   {"happy", "Contento"},  {"laughing", "Risa"},     {"loving", "Cariño"},
    {"winking", "Guiño"},    {"sad", "Triste"},      {"surprised", "Sorpresa"}, {"thinking", "Pensando"},
    {"angry", "Enfado"},     {"embarrassed", "Vergüenza"}, {"sleepy", "Sueño"},
};
constexpr int kFaceCount = sizeof(kFaces) / sizeof(kFaces[0]);

inline int FaceIndex(const char* id) {
    for (int i = 0; i < kFaceCount; i++) {
        if (std::strcmp(kFaces[i].id, id) == 0) return i;
    }
    return -1;
}

// «En reposo, mostrar» (0.6.14, Hoy in the portal): what the robot shows in standby.
// - kFace: the face, with its idle scenes and its sleep (as always);
// - kFixed: the face chosen in «Cara: …», always (FixedFace), no scenes, no sleep;
// - kClaude, kClock, kWeather: that info screen (Claude; Inicio without the weather nor the Claude
//   line; Inicio) instead of the face, no scenes, no sleep. Claude with no data yet: the face.
// Whatever comes over it (a notice, a conversation, the Focus, the travel mode, «Reflejos», the
// info screens opened with the button) is as always, and then the chosen screen comes back. The
// notices drawn on the face («Listo», 80 % / 90 %, «Ya tienes Claude otra vez») bring the face
// for their seconds. NVS "latiddo_look" / "rest".
enum class Rest { kFace, kFixed, kClaude, kClock, kWeather };
struct RestOption {
    Rest rest;
    const char* id;    // portal and NVS
    const char* name;  // the portal's list
};
constexpr RestOption kRests[] = {
    {Rest::kFace, "face", "Cara"},       {Rest::kFixed, "fixed", "Cara fija"}, {Rest::kClaude, "claude", "Claude"},
    {Rest::kClock, "clock", "Reloj"},    {Rest::kWeather, "weather", "Tiempo"},
};
constexpr int kRestCount = sizeof(kRests) / sizeof(kRests[0]);

inline int RestIndex(const char* id) {
    for (int i = 0; i < kRestCount; i++) {
        if (id != nullptr && std::strcmp(kRests[i].id, id) == 0) return i;
    }
    return -1;
}
inline const char* RestId(Rest r) {
    for (const auto& o : kRests) {
        if (o.rest == r) return o.id;
    }
    return "face";
}
// Idle scenes and the sleep only with the plain face
inline bool IdleScenes(Rest r) {
    return r == Rest::kFace;
}
// «Mostrar Claude cuando cambie el uso»: not with Claude already on screen
inline bool JumpWanted(Rest r) {
    return r != Rest::kClaude;
}

// The info screen to show now instead of the face
enum class RestView { kNone, kClaude, kClock, kWeather };
struct RestState {
    Rest rest = Rest::kFace;
    bool has_claude = false;  // Claude data has arrived
    bool free = false;        // standby, standard UI, no Focus, no conversation, no alert
    bool flight = false;      // the travel mode is on (its own face)
    bool page_open = false;   // an info screen opened with the button (or the jump)
    bool face_busy = false;   // something on the face now: «Listo», a bottom notice, a notification,
                              // a confirmation, a face asked from the portal
};
inline RestView RestViewNow(const RestState& s) {
    if (!s.free || s.flight || s.page_open || s.face_busy) return RestView::kNone;
    switch (s.rest) {
        case Rest::kClaude: return s.has_claude ? RestView::kClaude : RestView::kNone;
        case Rest::kClock: return RestView::kClock;
        case Rest::kWeather: return RestView::kWeather;
        default: return RestView::kNone;
    }
}

// «Cara fija» (0.6.14): the face to draw for the one asked. In standby (idle, no
// Focus, no travel mode) the standby face "neutral" becomes the chosen one; any other face (a
// conversation, a notice, a scene asked by voice...) stays as it is, and so does everything with
// the setting off or an unknown chosen face.
inline const char* FixedFace(const char* asked, bool fixed, const char* chosen, bool standby) {
    if (!fixed || !standby || asked == nullptr || chosen == nullptr || std::strcmp(asked, "neutral") != 0 ||
        FaceIndex(chosen) < 0) {
        return asked;
    }
    return chosen;
}

// The 5 colours of the eyes; the first is the one of every robot until it is changed
struct Eyes {
    const char* id;
    const char* name;     // «Ojos: cian»
    uint32_t rgb;         // 0xRRGGBB
};
constexpr Eyes kEyes[] = {
    {"cyan", "cian", 0x7DF0FF},
    {"amber", "ámbar", 0xFFB000},
    {"green", "verde", 0x3DDC84},
    {"pink", "rosa", 0xFF8FC8},
    {"white", "blanco", 0xF6EFE4},
};
constexpr int kEyesCount = sizeof(kEyes) / sizeof(kEyes[0]);
constexpr uint32_t kCyan = 0x7DF0FF;

inline int EyesIndex(const char* id) {
    for (int i = 0; i < kEyesCount; i++) {
        if (std::strcmp(kEyes[i].id, id) == 0) return i;
    }
    return -1;
}

// `rgb` drawn again with eyes of colour `to` (0xRRGGBB both): the same colour when it is not one
// of the eyes' shades (or `to` is the cyan)
inline uint32_t RecolorRgb(uint32_t rgb, uint32_t to) {
    if (to == kCyan) {
        return rgb;
    }
    const int r = (rgb >> 16) & 0xFF, g = (rgb >> 8) & 0xFF, b = rgb & 0xFF;
    const int cr = (kCyan >> 16) & 0xFF, cg = (kCyan >> 8) & 0xFF, cb = kCyan & 0xFF;
    const int tr = (to >> 16) & 0xFF, tg = (to >> 8) & 0xFF, tb = to & 0xFF;
    // the background it was blended with: the one that explains the colour best
    float best_err = 1e9f, best_t = 0.0f;
    uint32_t best_bg = 0;
    for (uint32_t bg : {0x0C0E1Au, 0x000000u}) {
        const int br = (bg >> 16) & 0xFF, bgg = (bg >> 8) & 0xFF, bb = bg & 0xFF;
        // how far towards the cyan, by the green (the channel with the widest range)
        const float t = static_cast<float>(g - bgg) / static_cast<float>(cg - bgg);
        if (t < 0.2f || t > 1.1f) {
            continue;
        }
        const float er = br + t * (cr - br), eb = bb + t * (cb - bb);
        if (r < er - 9 || r > er + 9 || b < eb - 9 || b > eb + 9) {
            continue;
        }
        const float err = (r - er) * (r - er) + (b - eb) * (b - eb);
        if (err < best_err) {
            best_err = err;
            best_t = t;
            best_bg = bg;
        }
    }
    if (best_err >= 1e9f) {
        return rgb;
    }
    const int br = (best_bg >> 16) & 0xFF, bgg = (best_bg >> 8) & 0xFF, bb = best_bg & 0xFF;
    const float k = best_t > 1.0f ? 1.0f : best_t;
    auto mix = [k](int from, int too) {
        const int v = static_cast<int>(from + k * (too - from) + 0.5f);
        return static_cast<uint32_t>(v < 0 ? 0 : v > 255 ? 255 : v);
    };
    return mix(br, tr) << 16 | mix(bgg, tg) << 8 | mix(bb, tb);
}

// A GIF palette (count RGB triplets), in place
inline void RecolorPalette(uint8_t* rgb, int count, uint32_t to) {
    if (to == kCyan) {
        return;
    }
    for (int i = 0; i < count; i++) {
        uint8_t* c = rgb + 3 * i;
        const uint32_t was = static_cast<uint32_t>(c[0]) << 16 | static_cast<uint32_t>(c[1]) << 8 | c[2];
        const uint32_t now = RecolorRgb(was, to);
        c[0] = static_cast<uint8_t>(now >> 16);
        c[1] = static_cast<uint8_t>(now >> 8);
        c[2] = static_cast<uint8_t>(now);
    }
}

// An RGB565 pixel (LVGL's LV_COLOR_FORMAT_RGB565: the still wink of latiddo_claude_images.c)
inline uint16_t Recolor565(uint16_t px, uint32_t to) {
    const uint32_t r5 = px >> 11, g6 = (px >> 5) & 0x3F, b5 = px & 0x1F;
    const uint32_t rgb = ((r5 << 3) | (r5 >> 2)) << 16 | ((g6 << 2) | (g6 >> 4)) << 8 | ((b5 << 3) | (b5 >> 2));
    const uint32_t now = RecolorRgb(rgb, to);
    if (now == rgb) {
        return px;
    }
    return static_cast<uint16_t>(((now >> 19) & 0x1F) << 11 | ((now >> 10) & 0x3F) << 5 | ((now >> 3) & 0x1F));
}

}  // namespace latiddo_face_rules

#endif  // LATIDDO_FACE_RULES_H
