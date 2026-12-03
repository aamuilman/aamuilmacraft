#include "splash.h"
#include "gfx.h"
#include "hw.h"
#include "png_psram.h"
#include <SD_MMC.h>
#include <esp_heap_caps.h>
#include <PNGdec.h>

static PNG*     g_png     = nullptr;
static uint8_t* g_fileBuf = nullptr;
static uint8_t* g_img     = nullptr;
static int      g_imgW    = 0;
static int      g_imgH    = 0;
static int      g_srcW    = 0;
static int      g_srcH    = 0;

static const char* kPowerOnPaths[]  = { POWERON_PATH,  "/img/poweron.png",  "/icons/poweron.png"  };
static const char* kPowerOffPaths[] = { POWEROFF_PATH, "/img/poweroff.png", "/icons/poweroff.png" };

#define PATH_COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

static inline int pngIndexAt(const uint8_t* row, int x, int bpp) {
    switch (bpp) {
        case 8:  return row[x];
        case 4:  return (row[x >> 1] >> ((x & 1) ? 0 : 4)) & 0x0F;
        case 2:  return (row[x >> 2] >> (6 - 2 * (x & 3))) & 0x03;
        case 1:  return (row[x >> 3] >> (7 - (x & 7))) & 0x01;
        default: return 0;
    }
}

static int pngDrawLine(PNGDRAW* pDraw) {
    if (!g_img || g_imgH <= 0 || g_srcH <= 0 || g_srcW <= 0) return 1;

    int sy = pDraw->y;
    int dy0 = (sy * g_imgH) / g_srcH;
    int dy1 = ((sy + 1) * g_imgH) / g_srcH;
    if (dy1 <= dy0) dy1 = dy0 + 1;

    const uint8_t* s0 = pDraw->pPixels;
    const int bpp = pDraw->iBpp;

    for (int dy = dy0; dy < dy1 && dy < g_imgH; dy++) {
        uint8_t* row = g_img + (size_t)dy * g_imgW;
        for (int dx = 0; dx < g_imgW; dx++) {
            int sx = (dx * g_srcW) / g_imgW;
            if (sx >= pDraw->iWidth) sx = pDraw->iWidth - 1;

            int lum = 255, a = 255;
            const uint8_t* s = s0;
            switch (pDraw->iPixelType) {
                case PNG_PIXEL_TRUECOLOR_ALPHA:
                    s += (size_t)sx * 4;
                    lum = (s[0] * 299 + s[1] * 587 + s[2] * 114) / 1000;
                    a   = s[3];
                    break;
                case PNG_PIXEL_GRAY_ALPHA:
                    s += (size_t)sx * 2;
                    lum = s[0];
                    a   = s[1];
                    break;
                case PNG_PIXEL_TRUECOLOR:
                    s += (size_t)sx * 3;
                    lum = (s[0] * 299 + s[1] * 587 + s[2] * 114) / 1000;
                    break;
                case PNG_PIXEL_GRAYSCALE:
                    if (bpp < 8) {
                        int maxV = (1 << bpp) - 1;
                        lum = pngIndexAt(s, sx, bpp) * 255 / maxV;
                    } else {
                        s += (size_t)sx * ((bpp + 7) / 8);
                        lum = s[0];
                    }
                    break;
                case PNG_PIXEL_INDEXED: {
                    int idx = pngIndexAt(s, sx, bpp);
                    const uint8_t* pal = &pDraw->pPalette[idx * 3];
                    lum = (pal[0] * 299 + pal[1] * 587 + pal[2] * 114) / 1000;
                    if (pDraw->iHasAlpha) a = pDraw->pPalette[768 + idx];
                    break;
                }
                default:
                    return 0;
            }
            row[dx] = (a >= 128) ? (uint8_t)lum : 255;
        }
    }
    return 1;
}

static bool loadImage(const char* path) {
    if (!hwSDReady()) return false;
    if (!SD_MMC.exists(path)) return false;

    File f = SD_MMC.open(path, FILE_READ);
    if (!f) return false;
    size_t size = f.size();
    if (size < 64 || size > 8 * 1024 * 1024) {
        f.close();
        return false;
    }

    g_fileBuf = (uint8_t*)heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g_fileBuf) g_fileBuf = (uint8_t*)malloc(size);
    if (!g_fileBuf) { f.close(); return false; }

    size_t got = f.read(g_fileBuf, size);
    f.close();
    if (got != size) {
        free(g_fileBuf); g_fileBuf = nullptr;
        return false;
    }

    if (!g_png && !(g_png = pngPsramNew())) {
        free(g_fileBuf); g_fileBuf = nullptr;
        return false;
    }

    if (g_png->openRAM(g_fileBuf, size, pngDrawLine) != PNG_SUCCESS) {
        free(g_fileBuf); g_fileBuf = nullptr;
        return false;
    }

    if (!pngLineBufferFits(g_png->getPixelType(), g_png->getBpp(), g_png->getWidth())) {
        g_png->close();
        free(g_fileBuf); g_fileBuf = nullptr;
        return false;
    }

    g_srcW = g_png->getWidth();
    g_srcH = g_png->getHeight();
    if (g_srcW <= 0 || g_srcH <= 0) {
        g_png->close();
        free(g_fileBuf); g_fileBuf = nullptr;
        return false;
    }

    int w = SCREEN_W, h = (g_srcH * SCREEN_W) / g_srcW;
    if (h > SCREEN_H) { h = SCREEN_H; w = (g_srcW * SCREEN_H) / g_srcH; }
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    g_imgW = w;
    g_imgH = h;

    g_img = (uint8_t*)heap_caps_malloc((size_t)w * h, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g_img) g_img = (uint8_t*)malloc((size_t)w * h);
    if (!g_img) {
        g_png->close();
        free(g_fileBuf); g_fileBuf = nullptr;
        return false;
    }
    memset(g_img, 0xFF, (size_t)w * h);

    int rc = g_png->decode(nullptr, 0);
    g_png->close();
    free(g_fileBuf); g_fileBuf = nullptr;

    if (rc != PNG_SUCCESS) {
        free(g_img); g_img = nullptr;
        return false;
    }
    return true;
}

static void freeImage() {
    if (g_img) { free(g_img); g_img = nullptr; }
}

static void blitDithered(int x0, int y0) {
    static const uint8_t bayer[4][4] = {
        {  0,  8,  2, 10 },
        { 12,  4, 14,  6 },
        {  3, 11,  1,  9 },
        { 15,  7, 13,  5 },
    };
    for (int y = 0; y < g_imgH; y++) {
        const uint8_t* row = g_img + (size_t)y * g_imgW;
        int py = y0 + y;
        if (py < 0 || py >= SCREEN_H) continue;
        for (int x = 0; x < g_imgW; x++) {
            int px = x0 + x;
            if (px < 0 || px >= SCREEN_W) continue;
            int t = bayer[py & 3][px & 3] * 16 + 8;
            gfxPixel(px, py, (row[x] > t) ? WHITE : BLACK);
        }
    }
}

static uint8_t* g_stripSave = nullptr;
static int      g_stripX0   = 0;
static int      g_stripX1   = 0;
static int      g_stripY0   = 0;
static int      g_stripY1   = 0;
static int      g_stripB0   = 0;
static int      g_stripBb   = 0;

static void loaderGeometry() {
    g_stripX0 = (SCREEN_W - LOADER_W) / 2;
    g_stripX1 = g_stripX0 + LOADER_W - 1;
    g_stripY1 = SCREEN_H - LOADER_BOTTOM;
    g_stripY0 = g_stripY1 - LOADER_H + 1;
    g_stripB0 = g_stripX0 >> 3;
    g_stripBb = (g_stripX1 >> 3) - g_stripB0 + 1;
}

static bool loaderBegin() {
    loaderGeometry();
    int rows = g_stripY1 - g_stripY0 + 1;
    g_stripSave = (uint8_t*)malloc((size_t)rows * g_stripBb);
    if (!g_stripSave) return false;

    uint8_t* fb = gfxFrame();
    int stride = gfxStride();
    for (int i = 0; i < rows; i++) {
        memcpy(g_stripSave + (size_t)i * g_stripBb,
               fb + (size_t)(g_stripY0 + i) * stride + g_stripB0,
               g_stripBb);
    }
    return true;
}

static void loaderEnd() {
    if (g_stripSave) { free(g_stripSave); g_stripSave = nullptr; }
}

static void loaderRestore() {
    if (!g_stripSave) return;
    uint8_t* fb = gfxFrame();
    int stride = gfxStride();
    int rows = g_stripY1 - g_stripY0 + 1;
    for (int i = 0; i < rows; i++) {
        memcpy(fb + (size_t)(g_stripY0 + i) * stride + g_stripB0,
               g_stripSave + (size_t)i * g_stripBb,
               g_stripBb);
    }
}

static void loaderFrame(int step) {
    loaderRestore();

    gfxRect(g_stripX0, g_stripY0, g_stripX1, g_stripY1, BLACK);

    int inner = LOADER_W - 4;
    int span  = inner + LOADER_FILL_W;
    int pos   = (step * 24) % span;
    int fx0   = g_stripX0 + 2 + pos - LOADER_FILL_W;
    int fx1   = fx0 + LOADER_FILL_W - 1;

    if (fx0 < g_stripX0 + 2) fx0 = g_stripX0 + 2;
    if (fx1 > g_stripX1 - 2) fx1 = g_stripX1 - 2;
    if (fx1 >= fx0) gfxFillRect(fx0, g_stripY0 + 2, fx1, g_stripY1 - 2, BLACK);
}

static void drawFallbackMark(int cx, int cy) {
    const int w = 280, h = 190;
    gfxRect(cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2, BLACK);
    gfxRect(cx - w / 2 + 5, cy - h / 2 + 5, cx + w / 2 - 5, cy + h / 2 - 5, BLACK);
    gfxHLine(cx - w / 2 + 16, cx + w / 2 - 16, cy, BLACK);
    gfxVLine(cx, cy - h / 2 + 16, cy + h / 2 - 16, BLACK);
}

static void drawFallbackScreen() {
    const int cx = SCREEN_W / 2;
    drawFallbackMark(cx, 140);
    gfxTextCenter(cx, 268, "CYBERDECK", FS_SPLASH, BLACK, true);
    gfxHLine(cx - 240, cx + 240, 346, BLACK);
    gfxTextCenter(cx, 356, FW_VERSION, FS_BODY, BLACK);
    gfxTextCenter(cx, SCREEN_H - 66, "starting up", FS_SECTION, BLACK);
}

static const char* firstExisting(const char** paths, int n) {
    if (!hwSDReady()) return nullptr;
    for (int i = 0; i < n; i++) {
        if (SD_MMC.exists(paths[i])) return paths[i];
    }
    return nullptr;
}

static bool showImage(const char* path) {
    if (!gfxReady()) return false;
    if (!loadImage(path)) return false;

    gfxClear(WHITE);
    blitDithered((SCREEN_W - g_imgW) / 2, (SCREEN_H - g_imgH) / 2);
    freeImage();
    return true;
}

bool splashShowPowerOff() {
    const char* path = firstExisting(kPowerOffPaths, PATH_COUNT(kPowerOffPaths));
    if (!path) {
        return false;
    }
    if (!showImage(path)) return false;

    gfxFlushFull();
    return true;
}

void splashShow() {
    if (!gfxReady()) return;

    gfxClear(WHITE);

    const char* path = firstExisting(kPowerOnPaths, PATH_COUNT(kPowerOnPaths));
    bool haveImage = false;

    if (path) haveImage = showImage(path);

    if (!haveImage) drawFallbackScreen();

    gfxFlushFull();

    uint32_t t0 = millis();
    int frames = 0;

    if (loaderBegin()) {
        while (millis() - t0 < BOOT_SPLASH_MS) {
            loaderFrame(frames++);
            gfxFlush();
            delay(LOADER_STEP_MS);
        }
        loaderEnd();
    } else {
        delay(BOOT_SPLASH_MS);
    }

}

