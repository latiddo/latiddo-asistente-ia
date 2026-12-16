#include "latiddo_draw_rules.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace latiddo_draw_rules {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kMargin = 4;         // the canvas' edge
constexpr int kBottom = kSize - 8;  // the lowest pixel of the content

const Color kCycle[] = {Color::kAmber, Color::kCyan, Color::kGreen, Color::kOrange, Color::kRed, Color::kGray};
Color Cycle(size_t i) { return kCycle[i % (sizeof(kCycle) / sizeof(kCycle[0]))]; }

// ---- UTF-8
// The code point at s[i] and its length; -1 / 1 for a broken byte
uint32_t Next(const std::string& s, size_t i, size_t* len) {
    const auto c = static_cast<unsigned char>(s[i]);
    int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
    if (n == 0 || i + n > s.size()) {
        *len = 1;
        return 0xFFFFFFFF;
    }
    uint32_t cp = n == 1 ? c : n == 2 ? (c & 0x1F) : n == 3 ? (c & 0x0F) : (c & 0x07);
    for (int k = 1; k < n; k++) {
        const auto b = static_cast<unsigned char>(s[i + k]);
        if ((b >> 6) != 2) {
            *len = 1;
            return 0xFFFFFFFF;
        }
        cp = (cp << 6) | (b & 0x3F);
    }
    *len = n;
    return cp;
}

void Put(std::string* out, uint32_t cp) {
    if (cp < 0x80) {
        *out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        *out += static_cast<char>(0xC0 | (cp >> 6));
        *out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        *out += static_cast<char>(0xE0 | (cp >> 12));
        *out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        *out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        *out += static_cast<char>(0xF0 | (cp >> 18));
        *out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        *out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        *out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

std::string Trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\n' || s[a] == '\r')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\n' || s[b - 1] == '\r')) b--;
    return s.substr(a, b - a);
}

// Lowercase, without accents, «_» and repeated spaces as one space: for names (tipo, angle names)
std::string Fold(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size();) {
        size_t len;
        uint32_t cp = Next(s, i, &len);
        i += len;
        if (cp >= 'A' && cp <= 'Z') cp += 32;
        switch (cp) {
            case 0xE1: case 0xC1: cp = 'a'; break;
            case 0xE9: case 0xC9: cp = 'e'; break;
            case 0xED: case 0xCD: cp = 'i'; break;
            case 0xF3: case 0xD3: cp = 'o'; break;
            case 0xFA: case 0xDA: case 0xFC: case 0xDC: cp = 'u'; break;
            case 0xF1: case 0xD1: cp = 'n'; break;
            case '_': case '-': case '\t': cp = ' '; break;
            default: break;
        }
        if (cp == ' ' && (out.empty() || out.back() == ' ')) continue;
        if (cp < 0x80) out += static_cast<char>(cp);
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

// ---- building the drawing
struct Builder {
    const Metrics& m;
    Drawing d;
    int top = 8;  // the content's first pixel, below the title

    void Line(double x1, double y1, double x2, double y2, Color c, int width) {
        Prim p;
        p.kind = Kind::kLine;
        p.x1 = (int)std::lround(x1), p.y1 = (int)std::lround(y1);
        p.x2 = (int)std::lround(x2), p.y2 = (int)std::lround(y2);
        p.color = c;
        p.width = width;
        d.prims.push_back(p);
    }
    void Tri(double x1, double y1, double x2, double y2, double x3, double y3, Color c, uint8_t opa) {
        Prim p;
        p.kind = Kind::kTri;
        p.x1 = (int)std::lround(x1), p.y1 = (int)std::lround(y1);
        p.x2 = (int)std::lround(x2), p.y2 = (int)std::lround(y2);
        p.x3 = (int)std::lround(x3), p.y3 = (int)std::lround(y3);
        p.color = c;
        p.opa = opa;
        d.prims.push_back(p);
    }
    void Arc(double cx, double cy, int r, int a1, int a2, Color c, int width) {
        Prim p;
        p.kind = Kind::kArc;
        p.x1 = (int)std::lround(cx), p.y1 = (int)std::lround(cy);
        p.r = r;
        p.a1 = a1;
        p.a2 = a2;
        p.color = c;
        p.width = width;
        d.prims.push_back(p);
    }
    void Rect(int x1, int y1, int x2, int y2, int radius, Color fill, uint8_t opa, Color border, int width) {
        Prim p;
        p.kind = Kind::kRect;
        p.x1 = x1, p.y1 = y1, p.x2 = x2, p.y2 = y2;
        p.r = radius;
        p.color = fill;
        p.opa = opa;
        p.border = border;
        p.width = width;
        d.prims.push_back(p);
    }
    void Dot(double cx, double cy, int r, Color c) {
        const int x = (int)std::lround(cx), y = (int)std::lround(cy);
        Rect(x - r, y - r, x + r, y + r, r, c, 255, c, 0);
    }
    // A text in the box (x, y) of width w, in up to max_lines lines; returns its height
    int Text(const std::string& raw, int x, int y, int w, int prefer, Color c, int align = 0, int max_lines = 1) {
        Prim p;
        p.kind = Kind::kText;
        p.text = Clean(CutUtf8(raw, kMaxLabel), m);
        p.size = prefer;
        if (Fit(&p.text, &p.size, w, prefer, m, max_lines)) d.shortened = true;
        p.lines = 1 + (int)std::count(p.text.begin(), p.text.end(), '\n');
        p.x1 = x, p.y1 = y, p.w = w;
        p.color = c;
        p.align = align;
        d.prims.push_back(p);
        return p.lines * m.line_height(p.size);
    }
    // The same, centred on cy once its lines are known
    void TextMid(const std::string& raw, int x, double cy, int w, int prefer, Color c, int align = 0, int max_lines = 1) {
        const int h = Text(raw, x, 0, w, prefer, c, align, max_lines);
        d.prims.back().y1 = (int)std::lround(cy - h / 2.0);
    }
    // The same text, its top so that it is centred on cy
    void TextAt(const std::string& raw, double cx, double cy, int w, int size, Color c) {
        Text(raw, (int)std::lround(cx - w / 2.0), (int)std::lround(cy - m.line_height(size) / 2.0), w, size, c);
    }
    Drawing Error(const std::string& why) {
        Drawing e;
        e.error = why;
        return e;
    }
};

// ---- the templates

bool Triangle(Builder& b, const std::vector<std::string>& items) {
    double s[3];
    if (items.size() != 3) return false;
    for (int i = 0; i < 3; i++) {
        if (!Number(items[i], &s[i]) || s[i] <= 0 || s[i] > 1000) return false;
    }
    double p = s[0], q = s[1], r = s[2];  // p <= q <= r
    if (p > q) std::swap(p, q);
    if (q > r) std::swap(q, r);
    if (p > q) std::swap(p, q);
    if (p + q <= r * 1.0001) {
        b.d.error = "Esos lados no forman un triángulo.";
        return true;
    }
    const bool right = std::fabs(p * p + q * q - r * r) <= 0.01 * r * r;
    // vertices in units, y up: right: the right angle at (0,0), q along x, p along y;
    // otherwise r along x and the third vertex above it
    double vx[3], vy[3];
    double lp, lq, lr;  // which side between which vertices: 0-1, 1-2, 2-0
    if (right) {
        vx[0] = 0, vy[0] = 0, vx[1] = q, vy[1] = 0, vx[2] = 0, vy[2] = p;
        lp = q, lq = r, lr = p;  // the hypotenuse as given
    } else {
        const double cx = (q * q + r * r - p * p) / (2 * r);
        vx[0] = 0, vy[0] = 0, vx[1] = r, vy[1] = 0, vx[2] = cx, vy[2] = std::sqrt(std::max(0.0, q * q - cx * cx));
        lp = r, lq = p, lr = q;
    }
    const double side[3] = {lp, lq, lr};
    double minx = 1e9, maxx = -1e9, maxy = -1e9;
    for (int i = 0; i < 3; i++) {
        minx = std::min(minx, vx[i]);
        maxx = std::max(maxx, vx[i]);
        maxy = std::max(maxy, vy[i]);
    }
    const int lh = b.m.line_height(kMedium);
    const int formula_h = right ? b.m.line_height(kLarge) + 4 : 0;
    const double box_l = 36, box_r = kSize - 36;
    const double box_t = b.top + lh / 2.0 + 2, box_b = kBottom - formula_h - lh - 2;
    const double w = maxx - minx, h = std::max(maxy, 1e-9);
    const double k = std::min((box_r - box_l) / w, (box_b - box_t) / h);
    const double ox = box_l + ((box_r - box_l) - w * k) / 2 - minx * k;
    const double oy = box_t + ((box_b - box_t) + h * k) / 2;  // the baseline (y = 0)
    double X[3], Y[3];
    for (int i = 0; i < 3; i++) X[i] = ox + vx[i] * k, Y[i] = oy - vy[i] * k;
    b.Tri(X[0], Y[0], X[1], Y[1], X[2], Y[2], Color::kOrange, 153);
    for (int i = 0; i < 3; i++) b.Line(X[i], Y[i], X[(i + 1) % 3], Y[(i + 1) % 3], Color::kAmber, 3);
    if (right) {
        const double m = std::min(14.0, std::min(X[1] - X[0], Y[0] - Y[2]) / 3);
        b.Line(X[0] + m, Y[0], X[0] + m, Y[0] - m, Color::kWhite, 2);
        b.Line(X[0], Y[0] - m, X[0] + m, Y[0] - m, Color::kWhite, 2);
    }
    // the sides' lengths, outside the triangle
    const double gx = (X[0] + X[1] + X[2]) / 3, gy = (Y[0] + Y[1] + Y[2]) / 3;
    for (int i = 0; i < 3; i++) {
        const double mx = (X[i] + X[(i + 1) % 3]) / 2, my = (Y[i] + Y[(i + 1) % 3]) / 2;
        double nx = -(Y[(i + 1) % 3] - Y[i]), ny = X[(i + 1) % 3] - X[i];
        const double len = std::hypot(nx, ny);
        if (len < 1e-9) continue;
        nx /= len, ny /= len;
        if (nx * (mx - gx) + ny * (my - gy) < 0) nx = -nx, ny = -ny;
        const std::string t = Format(side[i]);
        const double off = 6 + std::max(std::fabs(nx) * b.m.width(t, kMedium) / 2, std::fabs(ny) * lh / 2);
        b.TextAt(t, mx + nx * off, my + ny * off, 64, kMedium, Color::kWhite);
    }
    if (right) {
        b.Text(Format(p) + "² + " + Format(q) + "² = " + Format(r) + "²", kMargin, kBottom - b.m.line_height(kLarge),
               kSize - 2 * kMargin, kLarge, Color::kCyan);
    }
    return true;
}

// An angle's degrees from its name, or 0
double AngleByName(const std::string& folded) {
    if (folded == "agudo") return 45;
    if (folded == "recto") return 90;
    if (folded == "obtuso") return 135;
    if (folded == "llano") return 180;
    if (folded == "concavo" || folded == "reflejo") return 270;
    if (folded == "completo") return 360;
    return 0;
}

std::string AngleName(double deg) {
    if (deg < 89.95) return "Agudo";
    if (deg <= 90.05) return "Recto";
    if (deg < 179.95) return "Obtuso";
    if (deg <= 180.05) return "Llano";
    if (deg < 359.95) return "Cóncavo";
    return "Completo";
}

void OneAngle(Builder& b, double deg, Color c, int x0, int y0, int w, int h) {
    const int lh = b.m.line_height(kSmall);
    const std::string one = AngleName(deg) + " · " + Format(deg) + "°";
    int label_y;
    if (b.m.width(Clean(one, b.m), kSmall) <= w - 4) {
        label_y = y0 + h - lh - 2;
        b.Text(one, x0 + 2, label_y, w - 4, kSmall, Color::kWhite);
    } else {  // the name, and the degrees below it
        label_y = y0 + h - 2 * lh - 2;
        b.Text(AngleName(deg), x0 + 2, label_y, w - 4, kSmall, Color::kWhite);
        b.Text(Format(deg) + "°", x0 + 2, label_y + lh, w - 4, kSmall, Color::kWhite);
    }
    // the drawing in units (rays of 1, the arc at 0.35), y up; its box, then scaled into the cell
    const double rad = deg * kPi / 180, arc = 0.35;
    double minx = 0, maxx = 1, miny = 0, maxy = 0;
    auto grow = [&](double x, double y) {
        minx = std::min(minx, x), maxx = std::max(maxx, x), miny = std::min(miny, y), maxy = std::max(maxy, y);
    };
    grow(std::cos(rad), std::sin(rad));
    for (double a = 0; a <= deg; a += 5) grow(arc * std::cos(a * kPi / 180), arc * std::sin(a * kPi / 180));
    const double top = y0 + 6, bottom = label_y - 6;
    const double k = std::min(std::min((w - 20) / (maxx - minx), (bottom - top) / std::max(maxy - miny, 0.3)), 90.0);
    const double vx = x0 + (w - (maxx - minx) * k) / 2 - minx * k;
    const double vy = top + ((bottom - top) - (maxy - miny) * k) / 2 + maxy * k;
    b.Line(vx, vy, vx + k, vy, c, 3);
    b.Line(vx, vy, vx + k * std::cos(rad), vy - k * std::sin(rad), c, 3);
    const int r = std::max(8, (int)std::lround(arc * k));
    if (std::fabs(deg - 90) < 0.05) {
        const double m = r * 0.75;
        b.Line(vx + m, vy, vx + m, vy - m, Color::kWhite, 2);
        b.Line(vx, vy - m, vx + m, vy - m, Color::kWhite, 2);
    } else {
        const int d = (int)std::lround(deg);
        b.Arc(vx, vy, r, d >= 360 ? 0 : 360 - d, 360, Color::kWhite, 2);
    }
    if (deg > 179.95) b.Dot(vx, vy, 3, Color::kWhite);
}

bool Angles(Builder& b, const std::vector<std::string>& items) {
    if (items.empty() || items.size() > 4) return false;
    double deg[4];
    for (size_t i = 0; i < items.size(); i++) {
        deg[i] = AngleByName(Fold(items[i]));
        if (deg[i] == 0) {
            std::string t = items[i];
            if (t.size() >= 2 && t.compare(t.size() - 2, 2, "°") == 0) t.resize(t.size() - 2);  // «30°»
            if (!Number(t, &deg[i]) || deg[i] <= 0 || deg[i] > 360) return false;
        }
    }
    const int n = (int)items.size();
    const int area = kBottom - b.top;
    for (int i = 0; i < n; i++) {
        int x0, y0, w, h;
        if (n == 1) {
            x0 = 0, y0 = b.top, w = kSize, h = area;
        } else {
            const int rows = n <= 2 ? 1 : 2;
            h = area / rows, w = kSize / 2;
            y0 = b.top + (i / 2) * h;
            x0 = (i % 2) * w;
            if (n == 3 && i == 2) x0 = 0, w = kSize;  // the third one alone, across
        }
        static const Color kAngle[4] = {Color::kAmber, Color::kGreen, Color::kCyan, Color::kRed};
        OneAngle(b, deg[i], kAngle[i], x0, y0, w, h);
    }
    if (n >= 2) b.Line(kSize / 2, b.top + 6, kSize / 2, n == 3 ? b.top + area / 2 - 4 : kBottom, Color::kGray, 1);
    if (n >= 3) b.Line(kMargin + 4, b.top + area / 2, kSize - kMargin - 4, b.top + area / 2, Color::kGray, 1);
    return true;
}

bool Fraction(Builder& b, const std::string& datos) {
    const size_t slash = datos.find('/');
    if (slash == std::string::npos) return false;
    double a, c;
    if (!Number(Trim(datos.substr(0, slash)), &a) || !Number(Trim(datos.substr(slash + 1)), &c)) return false;
    if (a != std::floor(a) || c != std::floor(c) || c < 1 || c > 12 || a < 0 || a > c) return false;
    const int num = (int)a, den = (int)c;
    const int area = kBottom - b.top;
    const int r = std::min(62, (area - 8) / 2);
    const int cx = 76, cy = b.top + area / 2;
    if (num == den) {
        b.Arc(cx, cy, r, 0, 360, Color::kAmber, r);
    } else if (num > 0) {
        b.Arc(cx, cy, r, 270, (270 + 360 * num / den) % 360, Color::kAmber, r);
    }
    if (den > 1) {
        for (int i = 0; i < den; i++) {
            const double t = (-90 + 360.0 * i / den) * kPi / 180;
            b.Line(cx, cy, cx + r * std::cos(t), cy + r * std::sin(t), Color::kWhite, 2);
        }
    }
    b.Arc(cx, cy, r, 0, 360, Color::kWhite, 3);
    const int lh = b.m.line_height(kLarge);
    const int tx = 150, tw = kSize - tx - kMargin;
    b.Text(Format(num), tx, cy - lh - 3, tw, kLarge, Color::kAmber);
    b.Line(tx + 14, cy, tx + tw - 14, cy, Color::kWhite, 3);
    b.Text(Format(den), tx, cy + 3, tw, kLarge, Color::kAmber);
    b.Text(Format(100.0 * num / den) + " %", tx - 6, cy + lh + 8, tw + 6, kSmall, Color::kGray);
    return true;
}

bool LabelValue(const std::string& item, std::string* label, std::string* value) {
    const size_t colon = item.rfind(':');
    if (colon == std::string::npos) return false;
    *label = Trim(item.substr(0, colon));
    *value = Trim(item.substr(colon + 1));
    return !label->empty() && !value->empty();
}

bool Bars(Builder& b, const std::vector<std::string>& items) {
    if (items.empty() || items.size() > 6) return false;
    std::vector<std::string> labels;
    std::vector<double> values;
    double top_value = 0;
    for (const auto& it : items) {
        std::string l, v;
        double x;
        if (!LabelValue(it, &l, &v) || !Number(v, &x) || x < 0 || x > 1e9) return false;
        labels.push_back(l);
        values.push_back(x);
        top_value = std::max(top_value, x);
    }
    const size_t n = items.size();
    const int lh = b.m.line_height(kSmall);
    const int cell = (kSize - 2 * kMargin) / (int)n;
    bool vertical = n <= 4;
    for (const auto& l : labels) {
        if (b.m.width(Clean(l, b.m), kSmall) > cell - 4) vertical = false;
    }
    if (vertical) {
        const int label_y = kBottom - lh, base = label_y - 4, high = b.top + lh + 4;
        const int bw = std::min(48, cell * 3 / 5);
        b.Line(kMargin, base, kSize - kMargin, base, Color::kGray, 1);
        for (size_t i = 0; i < n; i++) {
            const int cx = kMargin + cell * (int)i + cell / 2;
            int h = top_value > 0 ? (int)std::lround((base - high) * values[i] / top_value) : 0;
            if (values[i] > 0) h = std::max(h, 2);
            if (h > 0) b.Rect(cx - bw / 2, base - h, cx + bw / 2, base - 1, 3, Cycle(i), 255, Cycle(i), 0);
            b.Text(Format(values[i]), cx - cell / 2 + 1, base - h - lh - 2, cell - 2, kSmall, Color::kWhite);
            b.Text(labels[i], cx - cell / 2 + 1, label_y, cell - 2, kSmall, Color::kWhite);
        }
    } else {
        // in rows: the name and its value on a line, the bar below them, across the screen
        const int row = (kBottom - b.top) / (int)n;
        const int th = std::max(4, std::min(12, row - lh - 6));
        const int value_w = 56, full = kSize - 2 * kMargin;
        for (size_t i = 0; i < n; i++) {
            const int y = b.top + row * (int)i + (row - (lh + 2 + th)) / 2;
            b.Text(labels[i], kMargin, y, full - value_w - 4, kSmall, Color::kWhite, -1);
            b.Text(Format(values[i]), kSize - kMargin - value_w, y, value_w, kSmall, Color::kWhite, 1);
            const int len = top_value > 0 ? (int)std::lround(full * values[i] / top_value) : 0;
            if (len > 0) b.Rect(kMargin, y + lh + 2, kMargin + std::max(len, 2), y + lh + 2 + th, 3, Cycle(i), 255, Cycle(i), 0);
        }
    }
    return true;
}

bool Timeline(Builder& b, const std::vector<std::string>& items) {
    if (items.empty() || items.size() > 5) return false;
    std::vector<std::string> dates, facts;
    for (const auto& it : items) {
        const size_t colon = it.find(':');
        if (colon == std::string::npos) return false;
        dates.push_back(Trim(it.substr(0, colon)));
        facts.push_back(Trim(it.substr(colon + 1)));
        if (dates.back().empty() || facts.back().empty()) return false;
    }
    const int n = (int)items.size();
    const int row = (kBottom - b.top) / n, x = 58;
    const int lines = row >= 2 * b.m.line_height(kSmall) + 2 ? 2 : 1;
    auto cy = [&](int i) { return b.top + row * i + row / 2; };
    if (n > 1) b.Line(x, cy(0), x, cy(n - 1), Color::kGray, 2);
    for (int i = 0; i < n; i++) {
        b.Dot(x, cy(i), 6, Color::kAmber);
        b.TextMid(dates[i], kMargin, cy(i), x - 10 - kMargin, kMedium, Color::kAmber, 1);
        b.TextMid(facts[i], x + 10, cy(i), kSize - kMargin - x - 10, kMedium, Color::kWhite, -1, lines);
    }
    return true;
}

bool Steps(Builder& b, const std::vector<std::string>& items) {
    if (items.size() < 2 || items.size() > 5) return false;
    const int n = (int)items.size(), gap = 18;
    const int box = std::min(56, ((kBottom - b.top) - (n - 1) * gap) / n);
    const int size = box >= b.m.line_height(kMedium) + 6 ? kMedium : kSmall;
    const int lines = box >= 2 * b.m.line_height(kSmall) + 6 ? 2 : 1;
    int y = b.top + ((kBottom - b.top) - (n * box + (n - 1) * gap)) / 2;
    for (int i = 0; i < n; i++) {
        b.Rect(20, y, kSize - 20, y + box, 8, Cycle(i), 60, Cycle(i), 2);
        b.TextMid(items[i], 26, y + box / 2.0, kSize - 52, size, Color::kWhite, 0, lines);
        if (i + 1 < n) {
            const int a = y + box + 3, z = y + box + gap - 3;
            b.Line(kSize / 2, a, kSize / 2, z, Color::kWhite, 2);
            b.Line(kSize / 2, z, kSize / 2 - 6, z - 6, Color::kWhite, 2);
            b.Line(kSize / 2, z, kSize / 2 + 6, z - 6, Color::kWhite, 2);
        }
        y += box + gap;
    }
    return true;
}

bool Formula(Builder& b, const std::string& datos) {
    std::vector<std::string> lines;
    size_t from = 0;
    while (from <= datos.size() && lines.size() < 3) {
        const size_t semi = datos.find(';', from);
        const std::string t = Trim(datos.substr(from, semi == std::string::npos ? std::string::npos : semi - from));
        if (!t.empty()) lines.push_back(t);
        if (semi == std::string::npos) break;
        from = semi + 1;
    }
    if (lines.empty()) return false;
    if (lines.size() == 1) {
        b.TextMid(lines[0], kMargin, b.top + (kBottom - b.top) / 2.0, kSize - 2 * kMargin, kLarge, Color::kCyan, 0, 2);
        return true;
    }
    const int lh = b.m.line_height(kLarge), gap = 10;
    const int total = (int)lines.size() * lh + ((int)lines.size() - 1) * gap;
    int y = b.top + ((kBottom - b.top) - total) / 2;
    for (size_t i = 0; i < lines.size(); i++) {
        b.Text(lines[i], kMargin, y, kSize - 2 * kMargin, kLarge, i == 0 ? Color::kCyan : Color::kWhite);
        y += lh + gap;
    }
    return true;
}

int Clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void ClampAll(Drawing* d, const Metrics& m) {
    if (d->prims.size() > kMaxPrims) d->prims.resize(kMaxPrims);
    for (auto& p : d->prims) {
        switch (p.kind) {
            case Kind::kTri:
                p.x3 = Clamp(p.x3, 0, kSize - 1), p.y3 = Clamp(p.y3, 0, kSize - 1);
                [[fallthrough]];
            case Kind::kLine:
            case Kind::kRect:
                p.x1 = Clamp(p.x1, 0, kSize - 1), p.y1 = Clamp(p.y1, 0, kSize - 1);
                p.x2 = Clamp(p.x2, 0, kSize - 1), p.y2 = Clamp(p.y2, 0, kSize - 1);
                break;
            case Kind::kArc:
                p.x1 = Clamp(p.x1, 0, kSize - 1), p.y1 = Clamp(p.y1, 0, kSize - 1);
                p.r = Clamp(p.r, 1, kSize / 2);
                p.a1 = Clamp(p.a1, 0, 360), p.a2 = Clamp(p.a2, 0, 360);
                p.width = Clamp(p.width, 1, p.r);
                break;
            case Kind::kText:
                p.x1 = Clamp(p.x1, 0, kSize - 1);
                p.w = Clamp(p.w, 1, kSize - p.x1);
                p.y1 = Clamp(p.y1, 0, kSize - p.lines * m.line_height(p.size));
                break;
        }
    }
}

}  // namespace

uint32_t Rgb(Color c) {
    switch (c) {
        case Color::kAmber: return 0xFFB000;
        case Color::kOrange: return 0xE69500;
        case Color::kCyan: return 0x7DF0FF;
        case Color::kGreen: return 0x3DDC84;
        case Color::kRed: return 0xFF2A1A;
        case Color::kWhite: return 0xF6EFE4;
        case Color::kGray: return 0x8A8FA3;
        case Color::kBlack: return 0x000000;
    }
    return 0xF6EFE4;
}

std::vector<std::string> Items(const std::string& datos) {
    const char sep = datos.find(';') != std::string::npos ? ';' : ',';
    std::vector<std::string> out;
    size_t from = 0;
    while (true) {
        const size_t at = datos.find(sep, from);
        const std::string t = Trim(datos.substr(from, at == std::string::npos ? std::string::npos : at - from));
        if (!t.empty()) out.push_back(t);
        if (at == std::string::npos) break;
        from = at + 1;
    }
    return out;
}

bool Number(const std::string& raw, double* out) {
    std::string s = Trim(raw);
    if (s.empty() || s.size() > 24) return false;
    int marks = 0;
    for (auto& ch : s) {
        if (ch == ',' || ch == '.') {
            ch = '.';
            marks++;
        } else if (!(ch >= '0' && ch <= '9') && !(ch == '-' && &ch == &s[0])) {
            return false;
        }
    }
    if (marks > 1 || s == "-" || s == "." || s == "-.") return false;
    char* end = nullptr;
    const double v = std::strtod(s.c_str(), &end);
    if (end == nullptr || *end != '\0' || !std::isfinite(v)) return false;
    *out = v;
    return true;
}

std::string Format(double v) {
    char buf[48];
    const double r = std::round(v * 100) / 100;
    if (std::fabs(r - std::round(r)) < 1e-9) {
        std::snprintf(buf, sizeof(buf), "%.0f", r);
    } else {
        std::snprintf(buf, sizeof(buf), "%.2f", r);
        std::string s = buf;
        while (!s.empty() && s.back() == '0') s.pop_back();
        for (auto& ch : s) {
            if (ch == '.') ch = ',';
        }
        return s;
    }
    std::string s = buf;
    return s == "-0" ? "0" : s;
}

std::string CutUtf8(const std::string& s, size_t bytes) {
    if (s.size() <= bytes) return s;
    size_t end = bytes;
    while (end > 0 && (static_cast<unsigned char>(s[end]) & 0xC0) == 0x80) end--;
    return s.substr(0, end);
}

std::string Clean(const std::string& s, const Metrics& m) {
    std::string out;
    for (size_t i = 0; i < s.size();) {
        size_t len;
        const uint32_t cp = Next(s, i, &len);
        if (cp == '^' && i + 1 < s.size() && (s[i + 1] == '1' || s[i + 1] == '2' || s[i + 1] == '3')) {
            Put(&out, s[i + 1] == '1' ? 0xB9 : s[i + 1] == '2' ? 0xB2 : 0xB3);
            i += 2;
            continue;
        }
        i += len;
        switch (cp) {
            case 0x221A: out += i < s.size() && s[i] == '(' ? "raíz" : "raíz "; continue;
            case 0x2192: out += "->"; continue;
            case 0x2026: out += "..."; continue;
            case 0x2212: case 0x2013: case 0x2014: out += '-'; continue;
            case 0x201C: case 0x201D: out += '"'; continue;
            case 0x2018: case 0x2019: out += '\''; continue;
            default: break;
        }
        if (cp == 0xFFFFFFFF) {
            out += '?';
        } else if (cp < 0x20 || cp == 0x7F) {
            out += ' ';
        } else if (cp >= 0x80 && !m.has_glyph(cp)) {
            out += '?';
        } else {
            Put(&out, cp);
        }
    }
    return out;
}

bool Fit(std::string* text, int* size, int w, int prefer, const Metrics& m, int max_lines) {
    const int sizes[] = {kLarge, kMedium, kSmall};
    for (int s : sizes) {
        if (s > prefer) continue;
        if (m.width(*text, s) <= w) {
            *size = s;
            return false;
        }
    }
    if (max_lines >= 2) {
        for (int s : sizes) {
            if (s > std::min(prefer, kMedium)) continue;
            // the break at a space that leaves the wider line the narrowest
            int best = -1;
            size_t at = 0;
            for (size_t i = 0; i < text->size(); i++) {
                if ((*text)[i] != ' ') continue;
                const int a = m.width(text->substr(0, i), s), z = m.width(text->substr(i + 1), s);
                if (a <= w && z <= w && (best < 0 || std::max(a, z) < best)) best = std::max(a, z), at = i;
            }
            if (best >= 0) {
                *text = text->substr(0, at) + "\n" + text->substr(at + 1);
                *size = s;
                return false;
            }
        }
    }
    *size = kSmall;
    std::string t = *text;
    while (!t.empty() && m.width(t + "...", kSmall) > w) {
        size_t end = t.size() - 1;
        while (end > 0 && (static_cast<unsigned char>(t[end]) & 0xC0) == 0x80) end--;
        t.resize(end);
        while (!t.empty() && t.back() == ' ') t.pop_back();
    }
    *text = t + "...";
    return true;
}

std::string Reply(const Drawing& d) {
    if (!d.error.empty()) return d.error;
    if (d.shortened) return "Dibujado, pero algún texto no cabía: la próxima vez, textos más cortos. No lo describas; sigue explicando.";
    return "Dibujado. No lo describas; sigue explicando.";
}

std::string NotDrawnReply(NotDrawn why) {
    switch (why) {
        case NotDrawn::kTelegram:
            return "No se ha dibujado en este mensaje: el usuario escribe por Telegram y no ve la pantalla de "
                   "Latiddo. No digas que has dibujado; explícalo con palabras. Si escribe desde el portal o habla en "
                   "voz alta, sí ve la pantalla.";
        case NotDrawn::kNotNow:
            return "Ahora no se puede dibujar: explícalo de palabra.";
        case NotDrawn::kNoScreen:
            break;
    }
    return "Esta pantalla no puede dibujar: explícalo de palabra.";
}

Drawing Layout(const std::string& tipo_raw, const std::string& datos_raw, const std::string& titulo,
               const Metrics& m) {
    Builder b{m, {}, 8};
    const std::string tipo = Fold(tipo_raw);
    const std::string datos = Trim(datos_raw);
    if (datos.empty()) return b.Error("Faltan los datos del dibujo.");
    if (datos.size() > kMaxData) return b.Error("Datos demasiado largos (máximo 200 caracteres).");
    const std::string title = Trim(CutUtf8(titulo, kMaxTitle));
    if (!title.empty()) {
        Prim p;
        p.kind = Kind::kText;
        p.text = Clean(title, m);
        if (Fit(&p.text, &p.size, kSize - 2 * kMargin, kLarge, m, 2)) b.d.shortened = true;
        p.lines = 1 + (int)std::count(p.text.begin(), p.text.end(), '\n');
        p.x1 = kMargin, p.y1 = 2, p.w = kSize - 2 * kMargin;
        p.color = Color::kAmber;
        b.d.prims.push_back(p);
        b.top = 2 + p.lines * m.line_height(p.size) + 4;
    }
    const auto items = Items(datos);
    bool ok;
    const char* how;
    if (tipo == "triangulo") {
        ok = Triangle(b, items), how = "triangulo: tres lados, p. ej. «3;4;5».";
    } else if (tipo == "angulos" || tipo == "angulo") {
        ok = Angles(b, items), how = "angulos: de 1 a 4, nombres «agudo;recto;obtuso;llano» o grados «30;90».";
    } else if (tipo == "fraccion" || tipo == "fracciones") {
        ok = Fraction(b, datos), how = "fraccion: «3/4», denominador de 1 a 12 y numerador hasta el denominador.";
    } else if (tipo == "barras" || tipo == "barra") {
        ok = Bars(b, items), how = "barras: de 1 a 6, «Lunes:3;Martes:5», valores de 0 en adelante.";
    } else if (tipo == "tiempo" || tipo == "linea de tiempo" || tipo == "cronologia") {
        ok = Timeline(b, items), how = "tiempo: de 1 a 5, «1492:Colón;1789:Revolución».";
    } else if (tipo == "pasos" || tipo == "proceso") {
        ok = Steps(b, items), how = "pasos: de 2 a 5, «Agua;Vapor;Nube».";
    } else if (tipo == "formula" || tipo == "formulas") {
        ok = Formula(b, datos), how = "formula: el texto, p. ej. «E=mc^2»; varias con «;» (hasta 3).";
    } else {
        return b.Error("tipo: triangulo, angulos, fraccion, barras, tiempo, pasos o formula.");
    }
    if (!ok) return b.Error(std::string("Datos no válidos. ") + how);
    if (!b.d.error.empty()) return b.Error(b.d.error);
    ClampAll(&b.d, m);
    return b.d;
}

}  // namespace latiddo_draw_rules
