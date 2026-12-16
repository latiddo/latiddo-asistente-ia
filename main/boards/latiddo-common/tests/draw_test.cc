// Unit tests of latiddo_draw_rules (0.6.31, self.screen.draw: the seven templates laid out on the
// 240x240 canvas, the data's parsing, the texts that must fit), on the PC:
//   g++ -std=c++20 -Wall -Wextra -I.. draw_test.cc ../latiddo_draw_rules.cc -o draw_test
// The fonts are faked: a fixed width per character and size, and the glyphs the real fonts have
// (Latin-1, Greek lowercase).
#include <algorithm>
#include <cstdio>
#include <string>

#include "latiddo_draw_rules.h"

using namespace latiddo_draw_rules;

namespace {

int checks = 0;
int failures = 0;

void Check(const char* what, bool ok) {
    checks++;
    if (!ok) failures++;
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

void Same(const char* what, const std::string& got, const std::string& want) {
    const bool ok = got == want;
    Check(what, ok);
    if (!ok) printf("      got  «%s»\n      want «%s»\n", got.c_str(), want.c_str());
}

int Chars(const std::string& s) {
    int n = 0;
    for (unsigned char c : s) n += (c & 0xC0) != 0x80;
    return n;
}

Metrics Fake() {
    Metrics m;
    m.width = [](const std::string& t, int size) { return Chars(t) * (size == kLarge ? 16 : size == kMedium ? 11 : 8); };
    m.line_height = [](int size) { return size * 13 / 10; };
    m.has_glyph = [](uint32_t cp) { return cp < 0x100 || (cp >= 0x3B1 && cp <= 0x3C9); };
    return m;
}

const Metrics M = Fake();

// Every primitive inside the canvas, every text fitting its box, at most kMaxPrims
bool Sound(const Drawing& d) {
    if (d.prims.size() > kMaxPrims) return false;
    for (const auto& p : d.prims) {
        auto in = [](int v) { return v >= 0 && v < kSize; };
        switch (p.kind) {
            case Kind::kTri:
                if (!in(p.x3) || !in(p.y3)) return false;
                [[fallthrough]];
            case Kind::kLine:
            case Kind::kRect:
                if (!in(p.x1) || !in(p.y1) || !in(p.x2) || !in(p.y2)) return false;
                break;
            case Kind::kArc:
                if (!in(p.x1) || !in(p.y1) || p.r < 1 || p.r > kSize / 2 || p.width > p.r) return false;
                break;
            case Kind::kText:
                if (!in(p.x1) || p.x1 + p.w > kSize || p.y1 < 0 || p.y1 + p.lines * M.line_height(p.size) > kSize) return false;
                for (size_t from = 0;;) {  // every line fits
                    const size_t nl = p.text.find('\n', from);
                    if (M.width(p.text.substr(from, nl == std::string::npos ? std::string::npos : nl - from), p.size) > p.w) return false;
                    if (nl == std::string::npos) break;
                    from = nl + 1;
                }
                if (p.lines != 1 + (int)std::count(p.text.begin(), p.text.end(), '\n') || p.lines > 2) return false;
                break;
        }
    }
    return true;
}

bool HasText(const Drawing& d, const std::string& t) {
    for (const auto& p : d.prims) {
        if (p.kind == Kind::kText && p.text == t) return true;
    }
    return false;
}

int Count(const Drawing& d, Kind k) {
    int n = 0;
    for (const auto& p : d.prims) n += p.kind == k;
    return n;
}

bool Good(const Drawing& d) { return d.error.empty() && !d.prims.empty() && Sound(d); }

}  // namespace

int main() {
    // ---------------------------------------------------------------- the data
    Check("«;» separates", Items("3;4;5").size() == 3);
    Check("without «;» a «,» separates", Items("3,4,5").size() == 3);
    Check("with «;» the «,» is a decimal", Items("1,5;2;2,5").size() == 3 && Items("1,5;2;2,5")[0] == "1,5");
    Check("trimmed, empty items out", Items(" a ; ;b ").size() == 2 && Items(" a ; ;b ")[1] == "b");
    double v = 0;
    Check("1,5", Number("1,5", &v) && v == 1.5);
    Check("1.5", Number("1.5", &v) && v == 1.5);
    Check("-2", Number("-2", &v) && v == -2);
    Check("two marks: no", !Number("1,2,3", &v) && !Number("1.2,3", &v));
    Check("not numbers", !Number("abc", &v) && !Number("", &v) && !Number("1e5", &v) && !Number("inf", &v) &&
                             !Number("-", &v) && !Number("3-4", &v) && !Number(",", &v));
    Same("format 5", Format(5), "5");
    Same("format 1,5", Format(1.5), "1,5");
    Same("format 0,33", Format(1.0 / 3), "0,33");
    Same("format 2,5", Format(2.50), "2,5");
    Same("format -0", Format(-0.001), "0");
    Same("format 1000000", Format(1e6), "1000000");
    Same("cut on a character", CutUtf8("ñañ", 3), "ña");
    Same("cut on a character (2)", CutUtf8("ñañ", 1), "");
    Same("cut: short stays", CutUtf8("abc", 9), "abc");

    // ---------------------------------------------------------------- the texts
    Same("^2 → ²", Clean("E=mc^2", M), "E=mc²");
    Same("^3, ^1", Clean("x^3 + y^1", M), "x³ + y¹");
    Same("^4 stays", Clean("x^4", M), "x^4");
    Same("√ → raíz", Clean("√2", M), "raíz 2");
    Same("√( → raíz(", Clean("√(x)", M), "raíz(x)");
    Same("→ → ->", Clean("a→b", M), "a->b");
    Same("… → ...", Clean("y…", M), "y...");
    Same("minus and dashes", Clean("a−b–c—d", M), "a-b-c-d");
    Same("curly quotes", Clean("“hola” ‘sí’", M), "\"hola\" 'sí'");
    Same("Spanish stays", Clean("¿Qué? ¡Sí! ñ ü °", M), "¿Qué? ¡Sí! ñ ü °");
    Same("Greek stays", Clean("π θ", M), "π θ");
    Same("a glyph the fonts lack", Clean("漢x", M), "?x");
    Same("broken UTF-8", Clean(std::string("a\xff") + "b", M), "a?b");
    Same("control characters", Clean("a\nb\tc", M), "a b c");
    {
        std::string t = "Hola";
        int size = 0;
        Fit(&t, &size, 200, kLarge, M);
        Check("fits large", size == kLarge && t == "Hola");
        t = "Una frase bastante larga";  // 24 chars: 384 large, 264 medium, 192 small
        Fit(&t, &size, 230, kLarge, M);
        Check("down to small", size == kSmall && t == "Una frase bastante larga");
        t = "Una frase bastante larga que no cabe de ninguna manera";
        Fit(&t, &size, 120, kLarge, M);
        Check("small and «...»", size == kSmall && M.width(t, kSmall) <= 120 && t.size() > 3 &&
                                     t.compare(t.size() - 3, 3, "...") == 0);
        Check("no space before «...»", t[t.size() - 4] != ' ');
        t = "Una frase bastante larga";
        Fit(&t, &size, 120, kLarge, M, 2);
        Check("two lines, at 20 at most, even", size == kSmall && t == "Una frase\nbastante larga");
        t = "Una frase";
        Fit(&t, &size, 200, kLarge, M, 2);
        Check("one line when it fits", size == kLarge && t == "Una frase");
        t = "Escorrentía hacia el mar y los ríos de la región";
        Fit(&t, &size, 150, kMedium, M, 2);
        Check("two lines at 16, or «...»", M.width(t.substr(0, t.find('\n')), size) <= 150);
        t = "Superlarguísimapalabrasinespacios";
        Fit(&t, &size, 100, kMedium, M, 2);
        Check("no space to break: «...»", t.find('\n') == std::string::npos && t.compare(t.size() - 3, 3, "...") == 0);
        t = "ñññññññññññññññññññññññññ";
        Fit(&t, &size, 60, kSmall, M);
        Check("«...» on a character", M.width(t, kSmall) <= 60 && Clean(t, M) == t);
    }

    // ---------------------------------------------------------------- triangulo
    {
        const Drawing d = Layout("triangulo", "3;4;5", "Pitágoras", M);
        Check("3;4;5", Good(d));
        Check("3;4;5: the title first", d.prims[0].kind == Kind::kText && d.prims[0].text == "Pitágoras");
        Check("3;4;5: the formula", HasText(d, "3² + 4² = 5²"));
        Check("3;4;5: the sides", HasText(d, "3") && HasText(d, "4") && HasText(d, "5"));
        Check("3;4;5: filled, 3 sides + the right-angle mark", Count(d, Kind::kTri) == 1 && Count(d, Kind::kLine) == 5);
    }
    Check("3,4,5 (commas)", Good(Layout("triangulo", "3,4,5", "", M)));
    Check("«Triángulo»", Good(Layout("Triángulo", "5;12;13", "", M)) && HasText(Layout("Triángulo", "5;12;13", "", M), "5² + 12² = 13²"));
    Check("1,5;2;2,5", HasText(Layout("triangulo", "1,5;2;2,5", "", M), "1,5² + 2² = 2,5²"));
    Check("the order does not matter", HasText(Layout("triangulo", "5;3;4", "", M), "3² + 4² = 5²"));
    {
        const Drawing d = Layout("triangulo", "3;4;6", "", M);
        Check("3;4;6: no formula, no mark", Good(d) && Count(d, Kind::kLine) == 3 && !HasText(d, "3² + 4² = 6²"));
    }
    Same("1;2;9: no triangle", Layout("triangulo", "1;2;9", "", M).error, "Esos lados no forman un triángulo.");
    Check("1;1;2: flat is no triangle", !Layout("triangulo", "1;1;2", "", M).error.empty());
    Check("0;4;5", !Layout("triangulo", "0;4;5", "", M).error.empty());
    Check("-3;4;5", !Layout("triangulo", "-3;4;5", "", M).error.empty());
    Check("1000000;1;1", !Layout("triangulo", "1000000;1;1", "", M).error.empty());
    Check("3;4 (two sides)", !Layout("triangulo", "3;4", "", M).error.empty());
    Check("3;4;5;6 (four)", !Layout("triangulo", "3;4;5;6", "", M).error.empty());
    Check("a;b;c", !Layout("triangulo", "a;b;c", "", M).error.empty());
    Check("thin: 1;100;100,5", Good(Layout("triangulo", "1;100;100,5", "Muy fino", M)));
    Check("999;999;999", Good(Layout("triangulo", "999;999;999", "", M)));

    // ---------------------------------------------------------------- angulos
    {
        const Drawing d = Layout("angulos", "agudo;recto;obtuso;llano", "Tipos de ángulo", M);
        Check("the four names", Good(d));
        Check("their labels", HasText(d, "Agudo · 45°") && HasText(d, "Recto · 90°") && HasText(d, "Obtuso · 135°") &&
                                  HasText(d, "Llano · 180°"));
    }
    Check("names with capitals and accents", Good(Layout("ángulos", "Agudo;RECTO", "", M)));
    {
        const Drawing d = Layout("angulos", "30;90;200;360", "", M);
        Check("degrees", Good(d) && HasText(d, "Agudo · 30°") && HasText(d, "Recto · 90°") &&
                             HasText(d, "Cóncavo · 200°") && (HasText(d, "Completo · 360°") ||
                                                              (HasText(d, "Completo") && HasText(d, "360°"))));
    }
    Check("«30°» and «22,5»", HasText(Layout("angulos", "30°;22,5", "", M), "Agudo · 22,5°"));
    Check("one", Good(Layout("angulo", "recto", "", M)));
    Check("three", Good(Layout("angulos", "agudo;recto;obtuso", "", M)));
    Check("five: no", !Layout("angulos", "1;2;3;4;5", "", M).error.empty());
    Check("0 and 361: no", !Layout("angulos", "0", "", M).error.empty() && !Layout("angulos", "361", "", M).error.empty());
    Check("unknown name", !Layout("angulos", "agudo;raro", "", M).error.empty());

    // ---------------------------------------------------------------- fraccion
    {
        const Drawing d = Layout("fraccion", "3/4", "", M);
        Check("3/4", Good(d) && HasText(d, "75 %") && HasText(d, "3") && HasText(d, "4"));
    }
    Check("0/3 and 3/3 and 1/12", Good(Layout("fraccion", "0/3", "", M)) && Good(Layout("fraccion", "3/3", "", M)) &&
                                      Good(Layout("fraccion", "1/12", "", M)));
    Check("1/3: 33,33 %", HasText(Layout("fracción", "1 / 3", "", M), "33,33 %"));
    Check("5/4, 1/13, 1/0, a/b, 1,5/3, 3: no",
          !Layout("fraccion", "5/4", "", M).error.empty() && !Layout("fraccion", "1/13", "", M).error.empty() &&
              !Layout("fraccion", "1/0", "", M).error.empty() && !Layout("fraccion", "a/b", "", M).error.empty() &&
              !Layout("fraccion", "1,5/3", "", M).error.empty() && !Layout("fraccion", "3", "", M).error.empty());

    // ---------------------------------------------------------------- barras
    {
        const Drawing d = Layout("barras", "Lunes:3;Martes:5", "Horas", M);
        Check("two bars", Good(d) && Count(d, Kind::kRect) == 2 && HasText(d, "Lunes") && HasText(d, "5"));
    }
    Check("decimal values", HasText(Layout("barras", "A:1,5;B:2", "", M), "1,5"));
    Check("zero: no bar", Count(Layout("barras", "A:0;B:2", "", M), Kind::kRect) == 1);
    Check("all zero", Good(Layout("barras", "A:0;B:0", "", M)));
    {
        const Drawing d = Layout("barras", "Lunes:3;Martes:5;Miércoles:2;Jueves:7;Viernes:4;Sábado:1", "", M);
        Check("six long labels: in rows", Good(d) && Count(d, Kind::kRect) == 6 && HasText(d, "Miércoles"));
    }
    Check("seven: no", !Layout("barras", "a:1;b:1;c:1;d:1;e:1;f:1;g:1", "", M).error.empty());
    Check("no value, negative, text: no", !Layout("barras", "Lunes", "", M).error.empty() &&
                                             !Layout("barras", "A:-1", "", M).error.empty() &&
                                             !Layout("barras", "A:mucho", "", M).error.empty());

    // ---------------------------------------------------------------- tiempo, pasos, formula
    Check("tiempo", Good(Layout("tiempo", "1492:Colón llega a América;1789:Revolución francesa", "", M)));
    Check("tiempo, five", Good(Layout("linea de tiempo", "1:a;2:b;3:c;4:d;5:e", "", M)));
    Check("tiempo: six, or without «:», no", !Layout("tiempo", "1:a;2:b;3:c;4:d;5:e;6:f", "", M).error.empty() &&
                                                 !Layout("tiempo", "1492", "", M).error.empty());
    Check("pasos", Good(Layout("pasos", "Agua;Vapor;Nube", "El ciclo del agua", M)));
    Check("pasos, five", Good(Layout("proceso", "a;b;c;d;e", "", M)));
    Check("pasos: one or six, no", !Layout("pasos", "a", "", M).error.empty() &&
                                       !Layout("pasos", "a;b;c;d;e;f", "", M).error.empty());
    Check("formula", HasText(Layout("formula", "E=mc^2", "", M), "E=mc²"));
    Check("formula with commas", HasText(Layout("fórmula", "f(x,y) = x^2 + y^2", "", M), "f(x,y) = x² + y²"));
    {
        const Drawing d = Layout("formula", "a;b;c;d", "", M);
        Check("formula: three lines at most", Good(d) && Count(d, Kind::kText) == 3);
    }

    // ---------------------------------------------------------------- the answer to the AI
    Same("reply: drawn", Reply(Layout("formula", "E=mc^2", "", M)), "Dibujado. No lo describas; sigue explicando.");
    {
        const Drawing d = Layout("pasos", "Uno;Dos;Tres;Cuatro;Escorrentía hacia el mar y los ríos de toda la región", "Un título", M);
        Check("a shortened text is told", Good(d) && d.shortened && Reply(d).find("textos más cortos") != std::string::npos);
    }
    Same("reply: the error", Reply(Layout("triangulo", "1;2;9", "", M)), "Esos lados no forman un triángulo.");
    {
        // a Telegram turn: never «drawn»; the AI is told the user does not see the screen
        const std::string t = NotDrawnReply(NotDrawn::kTelegram);
        Same("reply: Telegram", t, "No se ha dibujado en este mensaje: el usuario escribe por Telegram y no ve la "
                                   "pantalla de Latiddo. No digas que has dibujado; explícalo con palabras. Si escribe "
                                   "desde el portal o habla en voz alta, sí ve la pantalla.");
        Check("Telegram: only this message (0.6.31: the portal's next message did not draw)",
              t.find("en este mensaje") != std::string::npos && t.find("desde el portal") != std::string::npos);
        Check("Telegram: no «Hecho» nor «Dibujado»", t.find("Hecho") == std::string::npos && t.find("Dibujado") == std::string::npos);
        Same("reply: not now", NotDrawnReply(NotDrawn::kNotNow), "Ahora no se puede dibujar: explícalo de palabra.");
        Same("reply: no screen", NotDrawnReply(NotDrawn::kNoScreen), "Esta pantalla no puede dibujar: explícalo de palabra.");
    }

    // ---------------------------------------------------------------- what is refused
    Same("unknown tipo", Layout("dibujo", "x", "", M).error, "tipo: triangulo, angulos, fraccion, barras, tiempo, pasos o formula.");
    Same("no data", Layout("formula", "  ", "", M).error, "Faltan los datos del dibujo.");
    Check("datos over 200 bytes", !Layout("formula", std::string(201, 'x'), "", M).error.empty());
    Check("datos of 200 bytes", Layout("formula", std::string(200, 'x'), "", M).error.empty());
    {
        const Drawing d = Layout("formula", "x", "Un título larguísimo que no cabe de ninguna manera en la pantalla", M);
        Check("a long title fits", Good(d) && d.prims[0].text.size() <= kMaxTitle + 3);
        const Drawing t2 = Layout("formula", "x", "Triángulo obtusángulo y escaleno", M);
        Check("a long title in two lines", Good(t2) && t2.prims[0].lines == 2 && t2.prims[0].text.find("...") == std::string::npos);
    }

    // ---------------------------------------------------------------- never a broken drawing
    {
        const char* tipos[] = {"triangulo", "angulos", "fraccion", "barras", "tiempo", "pasos", "formula"};
        const char pieces[][8] = {"3", "4", ";", ",", ".", ":", "/", "-", "0", "999", "a", "ñ", "^2", " ", "1,5", "°",
                                  "\xff", "agudo", "9e9", "12"};
        uint32_t seed = 12345;
        int good = 0, refused = 0;
        bool all_sound = true;
        for (int i = 0; i < 20000; i++) {
            std::string datos;
            seed = seed * 1103515245 + 12345;
            const int n = 1 + (seed >> 16) % 12;
            for (int k = 0; k < n; k++) {
                seed = seed * 1103515245 + 12345;
                datos += pieces[(seed >> 16) % (sizeof(pieces) / sizeof(pieces[0]))];
            }
            const Drawing d = Layout(tipos[i % 7], datos, i % 3 ? "" : datos, M);
            if (d.error.empty()) {
                good++;
                if (!Sound(d)) {
                    all_sound = false;
                    printf("      unsound: %s «%s»\n", tipos[i % 7], datos.c_str());
                }
            } else {
                refused++;
                if (!d.prims.empty()) all_sound = false;
            }
        }
        printf("      random data: %d drawn, %d refused\n", good, refused);
        Check("20000 random data: drawn inside the canvas, or refused with nothing", all_sound && good > 0 && refused > 0);
    }

    printf("\n%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
