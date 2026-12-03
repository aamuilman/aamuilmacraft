#include "icons.h"
#include "gfx.h"
#include "hw.h"
#include <SD_MMC.h>
#include <esp_heap_caps.h>
#include <new>
#include <PNGdec.h>

struct Icon {
    uint8_t* ink;
    uint8_t* opaque;
    int      w, h;
    int      stride;
};

static Icon g_icon[ICON_COUNT];

static const char* kIconFile[ICON_COUNT] = {
    "bat_usb.png",
    "bat_10.png", "bat_25.png", "bat_50.png", "bat_75.png", "bat_100.png",
    "wifi_yes.png", "wifi_no.png", "power.png"
};

#define SRC_STRIDE  (ICON_SRC_MAX / 8)

static uint8_t g_srcInk   [ICON_SRC_MAX * SRC_STRIDE];
static uint8_t g_srcOpaque[ICON_SRC_MAX * SRC_STRIDE];

static bool g_decBad = false;

static PNG* g_png = nullptr;

static inline bool maskGet(const uint8_t* buf, int stride, int x, int y) {
    return (buf[(size_t)y * stride + (x >> 3)] & (uint8_t)(0x80 >> (x & 7))) != 0;
}

static inline void maskSet(uint8_t* buf, int stride, int x, int y) {
    buf[(size_t)y * stride + (x >> 3)] |= (uint8_t)(0x80 >> (x & 7));
}

static int iconLine(PNGDRAW* pDraw) {
    if (pDraw->y < 0 || pDraw->y >= ICON_SRC_MAX) return 1;

    int w = pDraw->iWidth;
    if (w > ICON_SRC_MAX) w = ICON_SRC_MAX;

    uint8_t* inkBase = g_srcInk;
    uint8_t* opBase  = g_srcOpaque;
    const uint8_t* s = pDraw->pPixels;

    for (int x = 0; x < w; x++) {
        int lum = 0, a = 255;
        switch (pDraw->iPixelType) {
            case PNG_PIXEL_TRUECOLOR_ALPHA:
                lum = (s[0] * 299 + s[1] * 587 + s[2] * 114) / 1000;
                a   = s[3];
                s  += 4;
                break;
            case PNG_PIXEL_GRAY_ALPHA:
                lum = s[0];
                a   = s[1];
                s  += 2;
                break;
            case PNG_PIXEL_TRUECOLOR:
                lum = (s[0] * 299 + s[1] * 587 + s[2] * 114) / 1000;
                s  += 3;
                break;
            case PNG_PIXEL_GRAYSCALE:
                lum = s[0];
                s  += (pDraw->iBpp + 7) / 8;
                break;
            default:
                g_decBad = true;
                return 0;
        }

        if (a < ICON_ALPHA_MIN) continue;

        maskSet(opBase, SRC_STRIDE, x, pDraw->y);

        if (lum >= 128) maskSet(inkBase, SRC_STRIDE, x, pDraw->y);
    }
    return 1;
}

static void iconCrop(IconId id, int srcW, int srcH) {
    int x0 = srcW, y0 = srcH, x1 = -1, y1 = -1;
    for (int y = 0; y < srcH; y++) {
        for (int x = 0; x < srcW; x++) {
            if (!maskGet(g_srcOpaque, SRC_STRIDE, x, y)) continue;
            if (x < x0) x0 = x;
            if (x > x1) x1 = x;
            if (y < y0) y0 = y;
            if (y > y1) y1 = y;
        }
    }
    if (x1 < x0 || y1 < y0) return;

    const int cw = x1 - x0 + 1;
    const int ch = y1 - y0 + 1;
    const int cstride = (cw + 7) / 8;

    uint8_t* ink = (uint8_t*)calloc((size_t)ch * cstride, 1);
    uint8_t* op  = (uint8_t*)calloc((size_t)ch * cstride, 1);
    if (!ink || !op) {
        free(ink); free(op);
        return;
    }

    for (int y = 0; y < ch; y++) {
        for (int x = 0; x < cw; x++) {
            if (!maskGet(g_srcOpaque, SRC_STRIDE, x0 + x, y0 + y)) continue;
            maskSet(op, cstride, x, y);
            if (maskGet(g_srcInk, SRC_STRIDE, x0 + x, y0 + y)) maskSet(ink, cstride, x, y);
        }
    }

    Icon& ic = g_icon[id];
    free(ic.ink); free(ic.opaque);
    ic.ink    = ink;
    ic.opaque = op;
    ic.w      = cw;
    ic.h      = ch;
    ic.stride = cstride;
}

static void loadIcon(IconId id, const char* path) {
    if (!SD_MMC.exists(path)) {
        return;
    }

    File f = SD_MMC.open(path, FILE_READ);
    if (!f) {
        return;
    }
    const size_t size = f.size();
    if (size < 32 || size > ICON_FILE_MAX) {
        f.close();
        return;
    }

    uint8_t* buf = (uint8_t*)heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) buf = (uint8_t*)malloc(size);
    if (!buf) { f.close(); ; return; }

    const size_t got = f.read(buf, size);
    f.close();
    if (got != size) {
        free(buf);
        return;
    }

    memset(g_srcInk, 0, sizeof(g_srcInk));
    memset(g_srcOpaque, 0, sizeof(g_srcOpaque));
    g_decBad = false;

    if (g_png->openRAM(buf, size, iconLine) != PNG_SUCCESS) {
        free(buf);
        return;
    }

    const int sw = g_png->getWidth();
    const int sh = g_png->getHeight();
    if (sw <= 0 || sh <= 0 || sw > ICON_SRC_MAX || sh > ICON_SRC_MAX) {
        g_png->close();
        free(buf);
        return;
    }

    const int rc = g_png->decode(nullptr, 0);
    g_png->close();
    free(buf);

    if (g_decBad || rc != PNG_SUCCESS) {
        return;
    }

    iconCrop(id, sw, sh);
    const Icon& ic = g_icon[id];
    if (!ic.opaque) {
        return;
    }
}

void iconsLoad() {
    if (!hwSDReady()) {
        return;
    }
    if (!SD_MMC.exists(ICONS_DIR)) {
        return;
    }

    void* mem = heap_caps_malloc(sizeof(PNG), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!mem) mem = malloc(sizeof(PNG));
    if (!mem) {
        return;
    }
    g_png = new (mem) PNG();

    for (int i = 0; i < ICON_COUNT; i++) {
        char path[64];
        snprintf(path, sizeof(path), ICONS_DIR "/%s", kIconFile[i]);
        loadIcon((IconId)i, path);
    }

    free(g_png);
    g_png = nullptr;
}

bool iconsHave(IconId id) {
    if (id < 0 || id >= ICON_COUNT) return false;
    return g_icon[id].opaque != nullptr && g_icon[id].h > 0;
}

int iconsWidth(IconId id, int h) {
    if (!iconsHave(id) || h <= 0) return 0;
    const Icon& ic = g_icon[id];
    int w = (ic.w * h + ic.h / 2) / ic.h;
    return (w < 1) ? 1 : w;
}

bool iconsDraw(IconId id, int x, int y, int h, uint16_t color) {
    if (!iconsHave(id) || h <= 0) return false;
    const Icon& ic = g_icon[id];
    const int w = iconsWidth(id, h);

    for (int dy = 0; dy < h; dy++) {
        int sy = (dy * ic.h) / h;
        if (sy >= ic.h) sy = ic.h - 1;
        for (int dx = 0; dx < w; dx++) {
            int sx = (dx * ic.w) / w;
            if (sx >= ic.w) sx = ic.w - 1;
            if (!maskGet(ic.opaque, ic.stride, sx, sy)) continue;

            const bool glyphInk = maskGet(ic.ink, ic.stride, sx, sy);
            const uint16_t px = (color == BLACK)
                                ? (glyphInk ? WHITE : BLACK)
                                : (glyphInk ? BLACK : WHITE);
            gfxPixel(x + dx, y + dy, px);
        }
    }
    return true;
}

