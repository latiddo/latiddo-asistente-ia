// Unit tests of the eyes' colour (latiddo_face_rules.h, 0.6.6), on the PC. Standard library only.
//
//   g++ -std=c++20 -I.. face_test.cc -o face_test && ./face_test

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

#include "latiddo_face_rules.h"

namespace rules = latiddo_face_rules;

namespace {

int failures = 0;
int checks = 0;

void Expect(bool ok, const char* what, uint32_t got, uint32_t want) {
    checks++;
    if (!ok) failures++;
    if (ok) {
        printf("ok    %-46s 0x%06X\n", what, static_cast<unsigned>(got));
    } else {
        printf("FAIL  %-46s 0x%06X (want 0x%06X)\n", what, static_cast<unsigned>(got), static_cast<unsigned>(want));
    }
}

bool Near(uint32_t a, uint32_t b, int tol) {
    for (int s = 0; s <= 16; s += 8) {
        const int x = (a >> s) & 0xFF, y = (b >> s) & 0xFF;
        if (abs(x - y) > tol) return false;
    }
    return true;
}

}  // namespace

int main() {
    // Every colour of every palette of emoji/*.gif (21): the 7 eye shades change, nothing else
    const uint32_t eyes[] = {0x7DF0FF, 0x447F8C, 0x61B8C6, 0x3E7880, 0x5EB4BF, 0x1F3C40, 0x284653};
    const uint32_t others[] = {0x000000, 0x0C0E1A, 0x34202A, 0x3A2500, 0x402C00, 0x423014, 0x734A00,
                               0x79520D, 0x805800, 0xAC7000, 0xB07306, 0xBF8400, 0xE69500, 0xFFB000};
    printf("-- the faces' palettes, eyes amber\n");
    for (uint32_t c : eyes) {
        const uint32_t now = rules::RecolorRgb(c, 0xFFB000);
        Expect(now != c, "eye shade recoloured", now, c);
    }
    for (uint32_t c : others) {
        const uint32_t now = rules::RecolorRgb(c, 0xFFB000);
        Expect(now == c, "other colour kept", now, c);
    }
    printf("-- the blends kept\n");
    Expect(rules::RecolorRgb(0x7DF0FF, 0xFFB000) == 0xFFB000, "full cyan -> the colour", rules::RecolorRgb(0x7DF0FF, 0xFFB000), 0xFFB000);
    // 50 % between the fill and the cyan -> 50 % between the fill and green
    const uint32_t half = rules::RecolorRgb(0x447F8C, 0x3DDC84);
    Expect(Near(half, 0x25754F, 3), "50 % shade on the fill -> 50 % green", half, 0x25754F);
    // 50 % between black and the cyan -> 50 % between black and white
    const uint32_t half_black = rules::RecolorRgb(0x3E7880, 0xF6EFE4);
    Expect(Near(half_black, 0x7B7872, 3), "50 % shade on black -> 50 % white", half_black, 0x7B7872);
    printf("-- cyan: nothing changes\n");
    for (uint32_t c : eyes) {
        Expect(rules::RecolorRgb(c, rules::kCyan) == c, "cyan eyes", rules::RecolorRgb(c, rules::kCyan), c);
    }
    printf("-- a palette in place\n");
    uint8_t pal[] = {0x7D, 0xF0, 0xFF, 0xE6, 0x95, 0x00};
    rules::RecolorPalette(pal, 2, 0xFF8FC8);
    Expect(pal[0] == 0xFF && pal[1] == 0x8F && pal[2] == 0xC8, "entry 0 pink", pal[0] << 16 | pal[1] << 8 | pal[2], 0xFF8FC8);
    Expect(pal[3] == 0xE6 && pal[4] == 0x95 && pal[5] == 0x00, "entry 1 amber kept", pal[3] << 16 | pal[4] << 8 | pal[5], 0xE69500);
    printf("-- the wink (RGB565): its three eye pixels\n");
    for (uint16_t px : {static_cast<uint16_t>(0x7F9F), static_cast<uint16_t>(0x65D8), static_cast<uint16_t>(0x43F1)}) {
        const uint16_t now = rules::Recolor565(px, 0xFFB000);
        Expect(now != px, "565 eye pixel recoloured", now, px);
    }
    Expect(rules::Recolor565(0x7F9F, 0xFFB000) == 0xFD80, "565 full cyan -> amber", rules::Recolor565(0x7F9F, 0xFFB000), 0xFD80);
    Expect(rules::Recolor565(0x0000, 0xFFB000) == 0x0000, "565 black kept", 0, 0);
    printf("-- the tables\n");
    Expect(rules::FaceIndex("neutral") == 0 && rules::FaceIndex("sleepy") == 10 && rules::FaceIndex("x") < 0 &&
               rules::kFaceCount == 11,
           "11 faces, neutral first", rules::kFaceCount, 11);
    Expect(rules::EyesIndex("cyan") == 0 && rules::kEyesCount == 5 && rules::EyesIndex("aqua") < 0,
           "5 eye colours, cyan first", rules::kEyesCount, 5);

    printf("\n-- «Dejar esta cara fija» (0.6.14)\n");
    {
        auto same = [](const char* a, const char* b) { return std::strcmp(a, b) == 0; };
        auto expect = [&](const char* what, const char* got, const char* want) {
            const bool ok = same(got, want);
            checks++;
            if (!ok) failures++;
            printf("%s  %-46s %s\n", ok ? "ok  " : "FAIL", what, got);
        };
        expect("standby, fixed «Contento»", rules::FixedFace("neutral", true, "happy", true), "happy");
        expect("setting off: the standby face", rules::FixedFace("neutral", false, "happy", true), "neutral");
        expect("listening (not standby): neutral", rules::FixedFace("neutral", true, "happy", false), "neutral");
        expect("a face of the answer: as it is", rules::FixedFace("laughing", true, "happy", true), "laughing");
        expect("a scene asked by voice: as it is", rules::FixedFace("idle_run", true, "happy", true), "idle_run");
        expect("«Sueño» asked by voice: as it is", rules::FixedFace("sleepy", true, "happy", true), "sleepy");
        expect("fixed «Sueño»: the standby face is sleepy", rules::FixedFace("neutral", true, "sleepy", true), "sleepy");
        expect("an unknown chosen face: neutral", rules::FixedFace("neutral", true, "robot", true), "neutral");
        expect("fixed «Reposo»: neutral", rules::FixedFace("neutral", true, "neutral", true), "neutral");
        expect("no chosen face: neutral", rules::FixedFace("neutral", true, nullptr, true), "neutral");
    }

    printf("\n-- «En reposo, mostrar» (0.6.14)\n");
    {
        auto check = [&](const char* what, bool ok) {
            checks++;
            if (!ok) failures++;
            printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
        };
        using rules::Rest;
        using rules::RestView;
        check("5 options, «Cara» first (the default)", rules::kRestCount == 5 && rules::kRests[0].rest == Rest::kFace);
        check("ids: face fixed claude clock weather",
              rules::RestIndex("face") == 0 && rules::RestIndex("fixed") == 1 && rules::RestIndex("claude") == 2 &&
              rules::RestIndex("clock") == 3 && rules::RestIndex("weather") == 4);
        check("unknown id or none: -1", rules::RestIndex("robot") < 0 && rules::RestIndex(nullptr) < 0);
        check("the id of each option", std::strcmp(rules::RestId(Rest::kClock), "clock") == 0 &&
                                           std::strcmp(rules::RestId(Rest::kWeather), "weather") == 0);
        check("idle scenes and sleep only with «Cara»",
              rules::IdleScenes(Rest::kFace) && !rules::IdleScenes(Rest::kFixed) && !rules::IdleScenes(Rest::kClaude) &&
              !rules::IdleScenes(Rest::kClock) && !rules::IdleScenes(Rest::kWeather));
        check("«Mostrar Claude» not with Claude on screen",
              !rules::JumpWanted(Rest::kClaude) && rules::JumpWanted(Rest::kClock) && rules::JumpWanted(Rest::kFace));

        rules::RestState s;
        s.free = true;
        s.has_claude = true;
        s.rest = Rest::kFace;
        check("Cara: no info screen", rules::RestViewNow(s) == RestView::kNone);
        s.rest = Rest::kFixed;
        check("Cara fija: no info screen (the face)", rules::RestViewNow(s) == RestView::kNone);
        s.rest = Rest::kClaude;
        check("Claude with data: Claude", rules::RestViewNow(s) == RestView::kClaude);
        s.has_claude = false;
        check("Claude without data yet: the face", rules::RestViewNow(s) == RestView::kNone);
        s.has_claude = true;
        s.rest = Rest::kClock;
        check("Reloj: the clock", rules::RestViewNow(s) == RestView::kClock);
        s.rest = Rest::kWeather;
        check("Tiempo: Inicio", rules::RestViewNow(s) == RestView::kWeather);
        rules::RestState b = s;
        b.free = false;
        check("a conversation / alert / Focus (not free): the face", rules::RestViewNow(b) == RestView::kNone);
        b = s;
        b.flight = true;
        check("travel mode: its own face", rules::RestViewNow(b) == RestView::kNone);
        b = s;
        b.page_open = true;
        check("an info screen opened with the button: that one", rules::RestViewNow(b) == RestView::kNone);
        b = s;
        b.face_busy = true;
        check("«Listo» / a bottom notice / a portal face: the face for those seconds",
              rules::RestViewNow(b) == RestView::kNone);
        b.face_busy = false;
        check("... and then the chosen screen again", rules::RestViewNow(b) == RestView::kWeather);
    }

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
