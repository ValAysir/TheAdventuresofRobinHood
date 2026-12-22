#include "hud.h"

#include <algorithm>

namespace rh {

namespace {
constexpr int H = 200;
struct Layout {
    int cx, cy, dx, dy;          // diamond centre and spacing
    int portraitX, portraitY;    // portrait, energy bar and money
    int barX, barY, barW, barH;
    int moneyX, moneyY;
};
// Wide: the portrait, bar and money group is drawn at the bottom right; the
// x values here are moved right by statusShift().
constexpr Layout kWide{36, 168, 22, 20, 80, 148, 76, 168, 24, 3, 68, 176};
// Compact (the 64-pixel strip): portrait, bar and money above the diamond.
constexpr Layout kCompact{31, 168, 20, 20, 24, 70, 20, 89, 24, 3, 10, 96};

// The wide status group spans x 68..112 in the table above; put its right
// edge 8 pixels in from the frame's right edge.
int statusShift(int width, bool compact) { return compact ? 0 : width - 120; }

uint8_t nearest(const Palette& p, int r, int g, int b) {
    int best = 0, bestD = 1 << 30;
    for (int i = 0; i < 256; ++i) {
        const int dr = p.rgb[i * 3] - r, dg = p.rgb[i * 3 + 1] - g, db = p.rgb[i * 3 + 2] - b;
        const int d = dr * dr + dg * dg + db * db;
        if (d < bestD) { bestD = d; best = i; }
    }
    return uint8_t(best);
}

struct Canvas {
    uint8_t* f;
    int w;
    int ox = 0;  // origin
    void put(int x, int y, uint8_t c) const {
        x += ox;
        if (x >= 0 && x < w && y >= 0 && y < H) f[y * w + x] = c;
    }
    void fill(int x0, int y0, int ww, int hh, uint8_t c) const {
        for (int y = y0; y < y0 + hh; ++y)
            for (int x = x0; x < x0 + ww; ++x) put(x, y, c);
    }
    void sprite(int x0, int y0, const uint8_t* s, int sw, int sh) const {
        for (int y = 0; y < sh; ++y)
            for (int x = 0; x < sw; ++x)
                if (uint8_t c = s[y * sw + x]) put(x0 + x, y0 + y, c);
    }
    // A backing square with rounded corners.
    void backing(int x0, int y0, int ww, int hh, uint8_t c) const {
        for (int y = 0; y < hh; ++y)
            for (int x = 0; x < ww; ++x) {
                const bool corner = (x == 0 || x == ww - 1) && (y == 0 || y == hh - 1);
                if (!corner) put(x0 + x, y0 + y, c);
            }
    }
};

// 3x5 glyphs for the labels.
struct Glyph { char ch; uint16_t bits; };  // 15 bits, row-major, top-left = bit 14
constexpr Glyph kFont[] = {
    {'A', 0b010101111101101}, {'B', 0b110101110101110}, {'X', 0b101101010101101},
    {'Y', 0b101101010010010}, {'L', 0b100100100100111}, {'R', 0b110101110101101},
    {'2', 0b110001010100111}, {'+', 0b000010111010000},
};

void text(const Canvas& cv, int x, int y, const char* s, uint8_t c) {
    for (; *s; ++s, x += 4)
        for (const Glyph& g : kFont)
            if (g.ch == *s)
                for (int k = 0; k < 15; ++k)
                    if (g.bits & (1 << (14 - k))) cv.put(x + k % 3, y + k / 3, c);
}

// A 9x9 coloured disc with the button's letter.
void buttonGlyph(const Canvas& cv, int cx, int cy, Face f, const Palette& pal) {
    static const int rgb[4][3] = {{255, 230, 40}, {40, 90, 230}, {220, 40, 40}, {40, 200, 60}};  // Y X B A
    static const char* letter[4] = {"Y", "X", "B", "A"};
    const int i = int(f);
    const uint8_t disc = nearest(pal, rgb[i][0], rgb[i][1], rgb[i][2]);
    const uint8_t ink = nearest(pal, 16, 16, 16);
    for (int y = -4; y <= 4; ++y)
        for (int x = -4; x <= 4; ++x)
            if (x * x + y * y <= 18) cv.put(cx + x, cy + y, x * x + y * y >= 14 ? ink : disc);
    text(cv, cx - 1, cy - 2, letter[i], ink);
}
void iconPos(const Layout& L, Face f, int& x, int& y) {
    const int off[4][2] = {{0, -L.dy}, {-L.dx, 0}, {L.dx, 0}, {0, L.dy}};  // Y X B A
    x = L.cx - 8 + off[int(f)][0];
    y = L.cy - 8 + off[int(f)][1];
}
}  // namespace

void hudIconPos(Face f, int& x, int& y) { iconPos(kWide, f, x, y); }

void hudBarRect(int width, int& x, int& y, int& w, int& h) {
    x = kWide.barX + statusShift(width, false);
    y = kWide.barY;
    w = kWide.barW;
    h = kWide.barH;
}

void drawHud(uint8_t* frame, int width, const Palette& pal, const HudInput& in, int ox, bool compact) {
    const Layout& L = compact ? kCompact : kWide;
    const Canvas cv{frame, width, ox};
    const uint8_t back = nearest(pal, 12, 20, 12);
    const uint8_t edge = nearest(pal, 0, 0, 0);

    // The diamond: only icons Robin has (state >= 2), as in the original.
    for (Face f : {Face::Y, Face::X, Face::B, Face::A}) {
        const int icon = iconFor(in.layer, f);
        if (icon < 0 || in.iconState[icon] < 2 || !in.iconSprite[icon]) continue;
        int x, y;
        iconPos(L, f, x, y);
        cv.backing(x - 2, y - 2, 20, 20, back);
        cv.sprite(x, y, in.iconSprite[icon], 16, 16);
        buttonGlyph(cv, x + 16, y + 16, f, pal);
    }
    // Which trigger layer is showing.
    if (in.layer != BASE) {
        const char* label = in.layer == L2 ? "L2" : in.layer == R2 ? "R2" : "L2+R2";
        int n = 0;
        while (label[n]) ++n;
        const int w = n * 4 + 3, x = L.cx - w / 2, y = L.cy - L.dy - 8 - 12;
        cv.backing(x, y, w, 9, back);
        text(cv, x + 2, y + 2, label, nearest(pal, 255, 255, 255));
    }

    // Portrait with the energy bar under it, then the money.
    const int sx = statusShift(width, compact);
    if (in.portrait) {
        cv.backing(L.portraitX + sx - 2, L.portraitY - 2, 20, 20, back);
        cv.sprite(L.portraitX + sx, L.portraitY, in.portrait, 16, 16);
    }
    if (in.energy >= 0) {
        const int fillW = int(std::clamp(in.energy, 0.f, 1.f) * L.barW + 0.5f);
        cv.fill(L.barX + sx - 1, L.barY - 1, L.barW + 2, L.barH + 2, edge);
        cv.fill(L.barX + sx, L.barY, L.barW, L.barH, nearest(pal, 70, 70, 70));
        cv.fill(L.barX + sx, L.barY, fillW, L.barH, nearest(pal, 220, 40, 40));
    }
    if (in.hasMoney) cv.sprite(L.moneyX + sx, L.moneyY, in.money, HudInput::MONEY_W, HudInput::MONEY_H);
}

}  // namespace rh
