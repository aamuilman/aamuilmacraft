#pragma once

#include "gfx.h"

#define PLATE_PAD 6

static inline void plateTextCenter(int cx, int y, const char* s, float font,
                                   bool bold = false) {
    const int w = gfxTextW(s, font, bold);
    const int h = gfxTextH(font, bold);
    const int x0 = cx - w / 2;

    gfxFillRect(x0 - PLATE_PAD, y - PLATE_PAD,
                x0 + w - 1 + PLATE_PAD, y + h - 1 + PLATE_PAD, WHITE);
    gfxTextCenter(cx, y, s, font, BLACK, bold);
}

static inline int plateW(const char* s, float font, bool bold = false) {
    return gfxTextW(s, font, bold) + 2 * PLATE_PAD;
}

static inline int plateH(float font, bool bold = false) {
    return gfxTextH(font, bold) + 2 * PLATE_PAD;
}
