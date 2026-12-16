#ifndef LATIDDO_DRAW_RULES_H
#define LATIDDO_DRAW_RULES_H

// Drawings on the screen while Latiddo explains (0.6.31, self.screen.draw): one of seven templates
// (tipo) filled with the AI's data (datos) and an optional title, laid out by the firmware on a
// 240x240 canvas with a black background and a closed palette. Plain C++ (no ESP-IDF, no LVGL):
// the PC tests use it (tests/draw_test.cc); latiddo_draw_ui.cc paints the result with LVGL.
//
// datos: items separated by «;» («3;4;5», «Lunes:3;Martes:5», «agudo;recto»). A decimal number
// takes «,» or «.» («1,5», «1.5»). Without any «;» a «,» separates the items instead (the AI's old
// habit, «3,4,5»), and then only «.» is a decimal point.
//
// Text widths come from Metrics (the real fonts on the device, a fixed width per character on the
// PC), so a text that does not fit gets a smaller font, then «...», never a cut half-word.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace latiddo_draw_rules {

constexpr int kSize = 240;            // the canvas, square
constexpr size_t kMaxData = 200;      // bytes of datos
constexpr size_t kMaxTitle = 40;      // bytes of titulo (cut on a character)
constexpr size_t kMaxLabel = 40;      // bytes of one item's text (cut on a character)
constexpr size_t kMaxPrims = 40;      // primitives of one drawing (the templates stay well below)

// The closed palette (Latiddo's colours, RGB 0xRRGGBB)
enum class Color : uint8_t { kAmber, kOrange, kCyan, kGreen, kRed, kWhite, kGray, kBlack };
uint32_t Rgb(Color c);

// Font sizes there are (Noto 16, 20, 30)
constexpr int kSmall = 16, kMedium = 20, kLarge = 30;

enum class Kind : uint8_t {
    kLine,  // x1,y1 → x2,y2, width
    kTri,   // filled triangle x1,y1 x2,y2 x3,y3, opa
    kArc,   // centre x1,y1, radius r, angles a1→a2 (degrees, clockwise from 3 o'clock), width
            // (width == r: a filled sector)
    kRect,  // x1,y1 → x2,y2 (inclusive), radius r, filled with color at opa, border2 of width
    kText,  // the text in the box x1,y1 (top-left) of width w, centred (align 0), left (-1) or
            // right (1); size = the font; `lines` lines, split by «\n»
};

struct Prim {
    Kind kind = Kind::kLine;
    int x1 = 0, y1 = 0, x2 = 0, y2 = 0, x3 = 0, y3 = 0;
    int r = 0, a1 = 0, a2 = 0;
    int width = 1;
    int w = 0;
    int size = kSmall;
    int align = 0;
    int lines = 1;
    uint8_t opa = 255;
    Color color = Color::kWhite;
    Color border = Color::kWhite;
    std::string text;
};

struct Drawing {
    std::vector<Prim> prims;  // the title is its first kText, when there is one
    std::string error;        // not empty: nothing to draw; the reason for the AI (Spanish)
    bool shortened = false;   // a text did not fit whole and ends in «...»
};

// How wide a text is in a font size, its line height, and whether the fonts have a character
struct Metrics {
    std::function<int(const std::string& text, int size)> width;
    std::function<int(int size)> line_height;
    std::function<bool(uint32_t codepoint)> has_glyph;
};

// The drawing for tipo / datos / titulo, or an error. Never throws, never more than kMaxPrims,
// every coordinate inside the canvas.
Drawing Layout(const std::string& tipo, const std::string& datos, const std::string& titulo,
               const Metrics& m);

// The tool's answer to the AI: the error, or that it is drawn (and, when a text was shortened,
// to use shorter ones next time)
std::string Reply(const Drawing& d);

// The answer when nothing is drawn (0.6.31): a Telegram turn (the user does not see Latiddo's
// screen: the AI must not say it drew), flight mode or the WiFi setup, a screen without the fonts
enum class NotDrawn { kTelegram, kNotNow, kNoScreen };
std::string NotDrawnReply(NotDrawn why);

// ---- the pieces, for the tests
// datos split into trimmed items (see the top); empty items dropped
std::vector<std::string> Items(const std::string& datos);
// A number with «,» or «.» as its decimal mark; false when it is not one (or not finite)
bool Number(const std::string& s, double* out);
// A number as Latiddo writes it: «5», «1,5», «0,33» (at most 2 decimals, no trailing zeros)
std::string Format(double v);
// At most `bytes` bytes, never half a UTF-8 character
std::string CutUtf8(const std::string& s, size_t bytes);
// The text for the screen: «^1»/«^2»/«^3» → «¹»/«²»/«³», «√» → «raíz » («raíz» before «(»), «→» → «->»,
// «…» → «...», «−»/«–»/«—» → «-», curly quotes → straight ones, control characters → a space,
// broken UTF-8 or a character the fonts lack → «?»
std::string Clean(const std::string& s, const Metrics& m);
// The largest size from `prefer` down to kSmall at which the text fits `w` in one line; else, with
// max_lines 2, the largest (20 at most) at which it fits two lines broken at a space (as even as
// possible); else at kSmall it ends in «...» (on a character). size and text are written back;
// true when it had to end in «...».
bool Fit(std::string* text, int* size, int w, int prefer, const Metrics& m, int max_lines = 1);

}  // namespace latiddo_draw_rules

#endif  // LATIDDO_DRAW_RULES_H
