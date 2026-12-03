#include "ui_kit.h"

static int isqrt(int v) {
    if (v <= 0) return 0;
    int r = 0;
    for (int b = 1 << 12; b; b >>= 1)
        if ((r + b) * (r + b) <= v) r += b;
    return r;
}

static int cornerDx(int y, int y0, int y1, int r) {
    if (r <= 0) return 0;
    int d;
    if (y < y0 + r)      d = (y0 + r) - y;
    else if (y > y1 - r) d = y - (y1 - r);
    else return 0;
    if (d > r) d = r;
    return r - isqrt(r * r - d * d);
}

static GrayLevel grayLevelOf(UiFill f) {
    switch (f) {
        case UI_FILL_GRAY_LIGHT: return GRAY_LIGHT;
        case UI_FILL_GRAY_MED:   return GRAY_MED;
        default:                 return GRAY_DARK;
    }
}

static void roundOutline(int x, int y, int w, int h, int r, uint16_t color) {
    const int x1 = x + w - 1, y1 = y + h - 1;

    gfxHLine(x + r, x1 - r, y, color);
    gfxHLine(x + r, x1 - r, y1, color);
    gfxVLine(x, y + r, y1 - r, color);
    gfxVLine(x1, y + r, y1 - r, color);

    int prev = r;
    for (int dy = 0; dy < r; dy++) {
        const int dx = cornerDx(y + dy, y, y1, r);
        gfxHLine(x + dx, x + prev,  y + dy,  color);
        gfxHLine(x1 - prev, x1 - dx, y + dy,  color);
        gfxHLine(x + dx, x + prev,  y1 - dy, color);
        gfxHLine(x1 - prev, x1 - dx, y1 - dy, color);
        prev = dx;
    }
}

static int circleDx(int r, int dy) { return isqrt(r * r - dy * dy); }

static void discFill(int cx, int cy, int r, uint16_t color) {
    if (r < 0) return;
    for (int dy = -r; dy <= r; dy++)
        gfxHLine(cx - circleDx(r, dy), cx + circleDx(r, dy), cy + dy, color);
}

void uiRect(int x, int y, int w, int h, UiFill fill,
            uint16_t color, UiStroke stroke) {
    if (w <= 0 || h <= 0) return;
    const int x1 = x + w - 1, y1 = y + h - 1;

    if (fill == UI_FILL_BLACK)      gfxFillRect(x, y, x1, y1, color);
    else if (fill != UI_FILL_NONE)  gfxFillGray(x, y, x1, y1, grayLevelOf(fill));

    if (stroke == UI_STROKE_0) return;

    gfxRect(x, y, x1, y1, color);

    if (stroke == UI_STROKE_2 && w >= 3 && h >= 3)
        gfxRect(x + 1, y + 1, x1 - 1, y1 - 1, color);
}

void uiRoundRect(int x, int y, int w, int h, int r, UiFill fill,
                 uint16_t color, UiStroke stroke) {
    if (w <= 0 || h <= 0) return;

    const int maxr = (w < h ? w : h) / 2;
    if (r > maxr) r = maxr;
    if (r <= 0) { uiRect(x, y, w, h, fill, color, stroke); return; }

    const int x1 = x + w - 1, y1 = y + h - 1;

    if (fill != UI_FILL_NONE) {
        for (int yy = y; yy <= y1; yy++) {
            const int dx = cornerDx(yy, y, y1, r);
            const int lx = x + dx, rx = x1 - dx;
            if (lx > rx) continue;
            if (fill == UI_FILL_BLACK) gfxHLine(lx, rx, yy, color);
            else                       gfxFillGray(lx, yy, rx, yy, grayLevelOf(fill));
        }
    }

    if (stroke == UI_STROKE_0) return;

    roundOutline(x, y, w, h, r, color);
    if (stroke == UI_STROKE_2 && w >= 5 && h >= 5)
        roundOutline(x + 1, y + 1, w - 2, h - 2, r > 1 ? r - 1 : 1, color);
}

int uiToggleW(int h) { return (h * 51 + 15) / 31; }

void uiToggle(int x, int y, int h, bool on, uint16_t color) {

    if (h < 16) return;

    const int w  = uiToggleW(h);
    const int r  = h / 2;

    const int gap = (h >= 24) ? 4 : 3;
    const int kr  = (h - 2 * gap) / 2;

    const uint16_t knob = (color == BLACK) ? WHITE : BLACK;

    if (on) {

        uiRoundRect(x, y, w, h, r, UI_FILL_BLACK, color, UI_STROKE_1);
        discFill(x + w - gap - kr, y + r, kr, knob);
    } else {

        uiRoundRect(x, y, w, h, r, UI_FILL_NONE, color, UI_STROKE_2);
        discFill(x + gap + kr, y + r, kr, color);
    }
}

int uiSliderKnobH(int h) { return (h * 5) / 2; }

void uiIcon(const UiIcon& ic, int x, int y, uint16_t color) {
    if (!ic.mask || ic.w == 0 || ic.h == 0 || ic.stride == 0) return;

    const int sx0 = (x < 0) ? -x : 0;
    const int sy0 = (y < 0) ? -y : 0;
    const int sx1 = (x + ic.w > SCREEN_W) ? SCREEN_W - x : ic.w;
    const int sy1 = (y + ic.h > SCREEN_H) ? SCREEN_H - y : ic.h;
    if (sx1 <= sx0 || sy1 <= sy0) return;

    uint8_t* frame = gfxFrame();
    const int fs = gfxStride();
    const bool white = (color != BLACK);

    for (int sy = sy0; sy < sy1; sy++) {
        const uint8_t* row = ic.mask + (size_t)sy * ic.stride;
        uint8_t* dst = frame + (size_t)(y + sy) * fs;
        for (int sx = sx0; sx < sx1; sx++) {
            if (!(row[sx >> 3] & (uint8_t)(0x80 >> (sx & 7)))) continue;
            const int dx = x + sx;

            if (white) dst[dx >> 3] |=  (uint8_t)(0x80 >> (dx & 7));
            else       dst[dx >> 3] &= (uint8_t)~(0x80 >> (dx & 7));
        }
    }
}
