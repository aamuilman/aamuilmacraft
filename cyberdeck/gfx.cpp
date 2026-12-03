#include "gfx.h"

#include "hw.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <esp_heap_caps.h>
#include <esp_memory_utils.h>

#include "JetBrainsMono-SemiBold.h"
#include "JetBrainsMonoNL-ExtraBold.h"
#include "Literata-Medium.h"

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

static UBYTE*  g_frame        = nullptr;
static UBYTE*  g_shadow       = nullptr;
static uint32_t g_frameSize   = 0;
static bool    g_baseValid    = false;
static uint8_t g_partialRun   = 0;
static bool    g_ready        = false;

static uint8_t g_maxPartialRun = MAX_PARTIAL_RUN;
static uint8_t g_diffPercent   = FULL_REFRESH_DIFF_PERCENT;

static stbtt_fontinfo g_fontSemi;
static stbtt_fontinfo g_fontXBold;
static stbtt_fontinfo g_fontRead;
static bool g_ttfReady = false;

static bool g_readFont = false;

#define GFX_TEXT_THRESHOLD 100

#define GLYPH_BUF_W 176
#define GLYPH_BUF_H 176
static uint8_t g_glyphBuf[GLYPH_BUF_W * GLYPH_BUF_H];

static void* allocFrameBuffer(size_t n) {
#if GFX_FB_IN_PSRAM

    void* p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (p) return p;
    return heap_caps_malloc(n, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
#else

    void* p = heap_caps_malloc(n, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!p) p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) p = malloc(n);
    return p;
#endif
}

bool gfxBegin() {
    if (g_ready) return true;

    DEV_Module_Init();
    EPD_3IN97_Init();

    g_frameSize = (uint32_t)EPD_3IN97_HEIGHT * (EPD_3IN97_WIDTH / 8);
    g_frame  = (UBYTE*)allocFrameBuffer(g_frameSize);
    g_shadow = (UBYTE*)allocFrameBuffer(g_frameSize);
    if (!g_frame || !g_shadow) {
        return false;
    }
    memset(g_frame,  WHITE, g_frameSize);
    memset(g_shadow, WHITE, g_frameSize);

    Paint_NewImage(g_frame, EPD_3IN97_WIDTH, EPD_3IN97_HEIGHT, FRAME_ROTATE, WHITE);
    Paint_SelectImage(g_frame);
    Paint_SetRotate(FRAME_ROTATE);
    Paint_SetMirroring(FRAME_MIRROR);

    const uint8_t* sb = (const uint8_t*)JetBrainsMono_SemiBold;
    const uint8_t* xb = (const uint8_t*)JetBrainsMonoNL_ExtraBold;
    bool okSemi = stbtt_InitFont(&g_fontSemi, sb, stbtt_GetFontOffsetForIndex(sb, 0)) != 0;
    bool okXB   = stbtt_InitFont(&g_fontXBold, xb, stbtt_GetFontOffsetForIndex(xb, 0)) != 0;

    g_ttfReady = okSemi && okXB;

    const uint8_t* rd = (const uint8_t*)Literata_Medium;
    stbtt_InitFont(&g_fontRead, rd, stbtt_GetFontOffsetForIndex(rd, 0));

    g_baseValid  = false;
    g_partialRun = 0;
    g_ready      = true;

    return true;
}

bool gfxReady() { return g_ready; }

bool gfxFramesInPsram() {
    return g_frame && g_shadow &&
           esp_ptr_external_ram(g_frame) && esp_ptr_external_ram(g_shadow);
}

void gfxInvalidateBase() {
    g_baseValid  = false;
    g_partialRun = 0;
}

static void flushFullInternal() {
    EPD_3IN97_UpdateWait();
    EPD_3IN97_Init_Base();
    EPD_3IN97_Display_Base(g_frame);
    memcpy(g_shadow, g_frame, g_frameSize);
    g_baseValid  = true;
    g_partialRun = 0;
}

void gfxFlushFull() {
    if (!g_ready) return;
    flushFullInternal();
}

void gfxFlush() {
    if (!g_ready) return;

    EPD_3IN97_UpdateWait();

    if (g_baseValid && memcmp(g_frame, g_shadow, g_frameSize) == 0) return;

    if (!g_baseValid) {
        flushFullInternal();
        return;
    }

    uint32_t diff = 0;
    for (uint32_t i = 0; i < g_frameSize; i++) {
        if (g_frame[i] != g_shadow[i]) diff++;
    }

    const uint32_t pct100 = (uint32_t)((uint64_t)diff * 10000ULL / g_frameSize);

    if (diff * 100 >= (uint32_t)g_frameSize * g_diffPercent) {
        flushFullInternal();
        return;
    }

    if (g_partialRun >= g_maxPartialRun) {
        flushFullInternal();
        return;
    }

    EPD_3IN97_Init_Partial();
    EPD_3IN97_Display_Partial_Both(g_shadow, g_frame);
    memcpy(g_shadow, g_frame, g_frameSize);
    g_partialRun++;
}

void gfxSetRefreshPolicy(uint8_t maxPartialRun, uint8_t diffPercent) {
    g_maxPartialRun = maxPartialRun;
    g_diffPercent   = diffPercent;
}

void gfxResetRefreshPolicy() {
    g_maxPartialRun = MAX_PARTIAL_RUN;
    g_diffPercent   = FULL_REFRESH_DIFF_PERCENT;
}

void gfxSleep() {
    if (!g_ready) return;
    EPD_3IN97_Sleep();
    g_baseValid  = false;
    g_partialRun = 0;
}

uint8_t* gfxFrame()  { return g_frame; }
int      gfxStride() { return SCREEN_W / 8; }

static uint32_t g_videoFrames = 0;

int gfxVideoKick() {
    if (!g_ready) return GFX_VIDEO_BUSY;

    if (EPD_3IN97_UpdatePoll() == 1) return GFX_VIDEO_BUSY;

    const bool needFull = !g_baseValid;

    if (needFull) {
        EPD_3IN97_Init_Base();
        EPD_3IN97_UpdateStart_Full(g_frame);
        g_partialRun = 0;
    } else {
        EPD_3IN97_Init_Partial();
        EPD_3IN97_UpdateStart_Partial(g_shadow, g_frame);
        g_partialRun++;
    }

    memcpy(g_shadow, g_frame, g_frameSize);
    g_baseValid = true;
    g_videoFrames++;
    return GFX_VIDEO_STARTED;
}

void gfxVideoLeave() {

    gfxInvalidateBase();
    g_videoFrames = 0;
}

void gfxPixel(int x, int y, uint16_t color) {
    if (x < 0 || y < 0 || x >= SCREEN_W || y >= SCREEN_H) return;

    Paint_SetPixel((UWORD)x, (UWORD)y, color);
}

void gfxClear(uint16_t color) {
    if (!g_ready) return;
    memset(g_frame, color ? 0xFF : 0x00, g_frameSize);
}

void gfxFillRect(int x0, int y0, int x1, int y1, uint16_t color) {
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= SCREEN_W) x1 = SCREEN_W - 1;
    if (y1 >= SCREEN_H) y1 = SCREEN_H - 1;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++)
            Paint_SetPixel((UWORD)x, (UWORD)y, color);
}

void gfxFillRectGray(int x0, int y0, int x1, int y1) {
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= SCREEN_W) x1 = SCREEN_W - 1;
    if (y1 >= SCREEN_H) y1 = SCREEN_H - 1;
    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++) {
            if (((x & 1) == 0) && ((y & 1) == 0))
                Paint_SetPixel((UWORD)x, (UWORD)y, BLACK);
        }
    }
}

void gfxRect(int x0, int y0, int x1, int y1, uint16_t color) {
    gfxHLine(x0, x1, y0, color);
    gfxHLine(x0, x1, y1, color);
    gfxVLine(x0, y0, y1, color);
    gfxVLine(x1, y0, y1, color);
}

void gfxHLine(int x0, int x1, int y, uint16_t color) {
    if (y < 0 || y >= SCREEN_H) return;
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (x0 < 0) x0 = 0;
    if (x1 >= SCREEN_W) x1 = SCREEN_W - 1;
    for (int x = x0; x <= x1; x++) Paint_SetPixel((UWORD)x, (UWORD)y, color);
}

void gfxVLine(int x, int y0, int y1, uint16_t color) {
    if (x < 0 || x >= SCREEN_W) return;
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
    if (y0 < 0) y0 = 0;
    if (y1 >= SCREEN_H) y1 = SCREEN_H - 1;
    for (int y = y0; y <= y1; y++) Paint_SetPixel((UWORD)x, (UWORD)y, color);
}

void gfxFillGray(int x0, int y0, int x1, int y1, GrayLevel level) {
    if (level == GRAY_WHITE) { gfxFillRect(x0, y0, x1, y1, WHITE); return; }
    if (level == GRAY_BLACK) { gfxFillRect(x0, y0, x1, y1, BLACK); return; }

    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= SCREEN_W) x1 = SCREEN_W - 1;
    if (y1 >= SCREEN_H) y1 = SCREEN_H - 1;

    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++) {
            int d = (x + y) & 3;
            bool ink;
            switch (level) {
                case GRAY_LIGHT: ink = ((x & 1) == 0) && ((y & 1) == 0); break;
                case GRAY_MED:   ink = ((x + y) & 1) == 0; break;
                default:         ink = (d != 0);          break;
            }
            Paint_SetPixel((UWORD)x, (UWORD)y, ink ? BLACK : WHITE);
        }
    }
}

void gfxLoadMono(const uint8_t* src) {
    if (!g_ready || !src) return;
    memcpy(g_frame, src, g_frameSize);
}

void gfxBlitMono(int x, int y, int w, int h,
                 const uint8_t* ink, const uint8_t* opaque, int stride) {
    if (!g_ready || !ink || !opaque || w <= 0 || h <= 0) return;

    int sx0 = (x < 0) ? -x : 0;
    int sy0 = (y < 0) ? -y : 0;
    int sx1 = (x + w > SCREEN_W) ? SCREEN_W - x : w;
    int sy1 = (y + h > SCREEN_H) ? SCREEN_H - y : h;
    if (sx1 <= sx0 || sy1 <= sy0) return;

    const int dstStride = SCREEN_W / 8;

    for (int sy = sy0; sy < sy1; sy++) {
        const uint8_t* inRow = ink    + (size_t)sy * stride;
        const uint8_t* opRow = opaque + (size_t)sy * stride;
        uint8_t*       dst   = g_frame + (size_t)(y + sy) * dstStride;

        for (int sx = sx0; sx < sx1; sx++) {

            if (!(opRow[sx >> 3] & (0x80 >> (sx & 7)))) continue;

            int dx = x + sx;

            if (inRow[sx >> 3] & (0x80 >> (sx & 7)))
                dst[dx >> 3] |=  (uint8_t)(0x80 >> (dx & 7));
            else
                dst[dx >> 3] &= (uint8_t)~(0x80 >> (dx & 7));
        }
    }
}

static int utf8Next(const char*& p) {
    unsigned char c = (unsigned char)*p;
    if (c < 0x80) { p++; return c; }
    int n, cp;
    if ((c & 0xE0) == 0xC0)      { n = 1; cp = c & 0x1F; }
    else if ((c & 0xF0) == 0xE0) { n = 2; cp = c & 0x0F; }
    else if ((c & 0xF8) == 0xF0) { n = 3; cp = c & 0x07; }
    else { p++; return '?'; }
    p++;
    for (int i = 0; i < n; i++) {
        if (((unsigned char)*p & 0xC0) != 0x80) return '?';
        cp = (cp << 6) | ((unsigned char)*p & 0x3F);
        p++;
    }
    return cp;
}

static stbtt_fontinfo* pickFont(bool bold) {
    if (g_readFont && g_fontRead.data) return &g_fontRead;
    return (bold && g_fontXBold.data) ? &g_fontXBold : &g_fontSemi;
}

void gfxReadFont(bool on) { g_readFont = on; }

static float kernFor(stbtt_fontinfo* f, int prev, int cp, float scale) {
    return prev ? stbtt_GetCodepointKernAdvance(f, prev, cp) * scale : 0.0f;
}

static float glyphAdv(stbtt_fontinfo* f, int cp, float scale) {
    int adv = 0, lsb = 0;
    stbtt_GetCodepointHMetrics(f, cp, &adv, &lsb);
    return adv * scale;
}

static float advFor(stbtt_fontinfo* f, int prev, int cp, float scale) {
    return kernFor(f, prev, cp, scale) + glyphAdv(f, cp, scale);
}

static void measureCore(const char* s, uint32_t len, float px, bool bold,
                        int* outW, int* outTop, int* outBottom) {
    int w = 0, top = 0, bottom = 0;
    if (g_ttfReady && s && len) {
        stbtt_fontinfo* f = pickFont(bold);
        float scale = stbtt_ScaleForPixelHeight(f, px);
        float x = 0;
        bool any = false;
        int prev = 0;
        const char* p = s;
        const char* end = s + len;
        while (p < end && *p) {
            const char* before = p;
            int cp = utf8Next(p);
            if (p > end) { p = before; break; }

            if (cp != ' ') {
                int x0, y0, x1, y1;
                stbtt_GetCodepointBitmapBox(f, cp, scale, scale, &x0, &y0, &x1, &y1);
                if (!any) { top = y0; bottom = y1; any = true; }
                else {
                    if (y0 < top)    top = y0;
                    if (y1 > bottom) bottom = y1;
                }
            }
            x += advFor(f, prev, cp, scale);
            prev = cp;
        }
        w = (int)ceilf(x);
        if (!any) { top = 0; bottom = 0; }
    }
    if (outW)      *outW = w;
    if (outTop)    *outTop = top;
    if (outBottom) *outBottom = bottom;
}

static void measureText(const char* s, float px, bool bold,
                        int* outW, int* outTop, int* outBottom) {
    measureCore(s, s ? (uint32_t)strlen(s) : 0, px, bold, outW, outTop, outBottom);
}

int gfxTextAdvW(const char* text, uint32_t len, float pixelHeight, bool bold) {
    if (!g_ttfReady || !text || !len) return 0;
    stbtt_fontinfo* f = pickFont(bold);
    const float scale = stbtt_ScaleForPixelHeight(f, pixelHeight);
    float x = 0;
    int prev = 0;
    const char* p = text;
    const char* end = text + len;
    while (p < end && *p) {
        const char* before = p;
        const int cp = utf8Next(p);
        if (p > end) { p = before; break; }
        x += advFor(f, prev, cp, scale);
        prev = cp;
    }
    return (int)ceilf(x);
}

int gfxTextLineHeight(float pixelHeight, bool bold) {
    if (!g_ttfReady) return 0;
    stbtt_fontinfo* f = pickFont(bold);
    int asc = 0, desc = 0, gap = 0;
    stbtt_GetFontVMetrics(f, &asc, &desc, &gap);
    const float scale = stbtt_ScaleForPixelHeight(f, pixelHeight);
    return (int)ceilf((float)(asc - desc + gap) * scale);
}

int gfxTextAscent(float pixelHeight, bool bold) {
    if (!g_ttfReady) return 0;
    stbtt_fontinfo* f = pickFont(bold);
    int asc = 0, desc = 0, gap = 0;
    stbtt_GetFontVMetrics(f, &asc, &desc, &gap);
    return (int)ceilf((float)asc * stbtt_ScaleForPixelHeight(f, pixelHeight));
}

int gfxTextW(const char* text, float pixelHeight, bool bold) {
    int w = 0;
    measureText(text, pixelHeight, bold, &w, nullptr, nullptr);
    return w;
}

int gfxTextH(float pixelHeight, bool bold) {
    int top = 0, bottom = 0;

    measureText("Ag", pixelHeight, bold, nullptr, &top, &bottom);
    return bottom - top;
}

void gfxTextFit(char* s, size_t n, int maxPx, float pixelHeight, bool bold) {
    if (!s || !*s) return;
    if (gfxTextW(s, pixelHeight, bold) <= maxPx) return;

    char trimmed[192];
    snprintf(trimmed, sizeof(trimmed), "%s", s);
    size_t len = strlen(trimmed);

    while (len > 0) {

        do { len--; } while (len > 0 && ((unsigned char)trimmed[len] & 0xC0) == 0x80);
        trimmed[len] = 0;

        char with[196];
        snprintf(with, sizeof(with), "%s...", trimmed);
        if (gfxTextW(with, pixelHeight, bold) <= maxPx) {
            snprintf(s, n, "%s", with);
            return;
        }
    }
    snprintf(s, n, "...");
}

int gfxTextWrap2(const char* s, int maxPx, float pixelHeight, bool bold,
                 char* out1, size_t n1, char* out2, size_t n2) {
    if (out1 && n1) out1[0] = 0;
    if (out2 && n2) out2[0] = 0;
    if (!s || !*s || !out1 || !out2 || n1 == 0 || n2 == 0) return 0;

    if (gfxTextW(s, pixelHeight, bold) <= maxPx) {
        snprintf(out1, n1, "%s", s);
        return 1;
    }

    char line[192];
    snprintf(line, sizeof(line), "%s", s);

    int cut      = -1;
    int cutDiff  = 0;
    int fallback = -1;

    for (char* p = line; *p; p++) {
        if (*p != ' ') continue;
        const char save = *p;
        *p = 0;
        const int w1 = gfxTextW(line, pixelHeight, bold);
        if (w1 <= maxPx) {
            fallback = (int)(p - line);
            const int w2 = gfxTextW(p + 1, pixelHeight, bold);
            if (w2 <= maxPx) {
                const int diff = (w1 > w2) ? (w1 - w2) : (w2 - w1);
                if (cut < 0 || diff < cutDiff) {
                    cut     = (int)(p - line);
                    cutDiff = diff;
                }
            }
        }
        *p = save;
    }

    if (cut < 0) cut = fallback;

    if (cut < 0) {

        snprintf(out1, n1, "%s", s);
        gfxTextFit(out1, n1, maxPx, pixelHeight, bold);
        return 1;
    }

    snprintf(out1, n1, "%.*s", cut, line);
    snprintf(out2, n2, "%s", line + cut + 1);
    gfxTextFit(out1, n1, maxPx, pixelHeight, bold);
    gfxTextFit(out2, n2, maxPx, pixelHeight, bold);
    return 2;
}

static void drawTextCore(int x, float baseline, const char* text, uint32_t len,
                         stbtt_fontinfo* f, float scale, uint16_t color) {
    float penX = (float)x;
    int prev = 0;
    const char* p = text;
    const char* end = text + len;

    while (p < end && *p) {
        const char* before = p;
        int cp = utf8Next(p);
        if (p > end) { p = before; break; }

        penX += kernFor(f, prev, cp, scale);

        int x0, y0, x1, y1;
        stbtt_GetCodepointBitmapBox(f, cp, scale, scale, &x0, &y0, &x1, &y1);
        int gw = x1 - x0, gh = y1 - y0;

        if (gw > 0 && gh > 0 && gw <= GLYPH_BUF_W && gh <= GLYPH_BUF_H) {
            stbtt_MakeCodepointBitmap(f, g_glyphBuf, gw, gh, gw, scale, scale, cp);
            int dx = (int)lroundf(penX) + x0;
            int dy = (int)lroundf(baseline) + y0;
            for (int row = 0; row < gh; row++) {
                const uint8_t* src = g_glyphBuf + (size_t)row * gw;
                for (int col = 0; col < gw; col++) {
                    if (src[col] > GFX_TEXT_THRESHOLD) gfxPixel(dx + col, dy + row, color);
                }
            }
        }

        penX += glyphAdv(f, cp, scale);
        prev = cp;
    }
}

void gfxTextN(int x, int y, const char* text, uint32_t len, float pixelHeight,
              uint16_t color, bool bold) {
    if (!g_ready || !g_ttfReady || !text || !len) return;

    stbtt_fontinfo* f = pickFont(bold);
    const float scale = stbtt_ScaleForPixelHeight(f, pixelHeight);

    int top = 0, bottom = 0;
    measureCore(text, len, pixelHeight, bold, nullptr, &top, &bottom);

    drawTextCore(x, (float)y - (float)top, text, len, f, scale, color);
}

void gfxTextBase(int x, int baseline, const char* text, uint32_t len,
                 float pixelHeight, uint16_t color, bool bold) {
    if (!g_ready || !g_ttfReady || !text || !len) return;
    stbtt_fontinfo* f = pickFont(bold);
    drawTextCore(x, (float)baseline, text, len, f,
                 stbtt_ScaleForPixelHeight(f, pixelHeight), color);
}

void gfxText(int x, int y, const char* text, float pixelHeight,
             uint16_t color, bool bold) {
    if (!text) return;
    gfxTextN(x, y, text, (uint32_t)strlen(text), pixelHeight, color, bold);
}

void gfxTextCenter(int cx, int y, const char* text, float pixelHeight,
                   uint16_t color, bool bold) {
    gfxText(cx - gfxTextW(text, pixelHeight, bold) / 2, y, text, pixelHeight, color, bold);
}

void gfxTextRight(int rx, int y, const char* text, float pixelHeight,
                  uint16_t color, bool bold) {
    gfxText(rx - gfxTextW(text, pixelHeight, bold), y, text, pixelHeight, color, bold);
}

