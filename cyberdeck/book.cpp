#include "book.h"
#include "config.h"
#include "gfx.h"
#include "hw.h"
#include "ui.h"
#include "epub.h"
#include "booktxt.h"
#include "store.h"

#include <SD_MMC.h>
#include <Arduino.h>
#include <strings.h>
#include <new>
#include <esp_heap_caps.h>
#include <JPEGDEC.h>
#include <PNGdec.h>
#include "png_psram.h"

struct ShelfItem {
    char     file[BOOK_NAME_MAX];
    char     title[BOOK_TITLE_MAX];
    uint32_t bytes;
    bool     epub;
};

static ShelfItem* g_shelf = nullptr;
static int  g_count = 0;
static int  g_sel   = 0;
static int  g_top   = 0;
static bool g_exit  = false;
static BookScreen g_screen = BSCR_LIB;

static char g_title[EPUB_TITLE_MAX];
static char g_author[EPUB_TITLE_MAX];
static int  g_spineCount = 0;
static bool g_isTxt = false;
static bool g_metaOk = false;
static const char* g_problem = "";

static uint8_t*   g_srcBuf  = nullptr;
static char*      g_textBuf = nullptr;
static BookLine*  g_lines   = nullptr;
static uint32_t   g_textLen = 0;
static int        g_lineCount = 0;

static BookAnchor* g_anchors = nullptr;
static int        g_anchorCount = 0;

static int  g_chapter = 0;
static int  g_page    = 0;

static int g_tocSel = 0;
static int g_tocTop = 0;

static uint8_t* g_cover   = nullptr;
static int      g_coverW  = 0, g_coverH = 0;
static int      g_coverOffX = 0, g_coverOffY = 0;
static int      g_coverFor = -1;
static uint8_t* g_decBuf  = nullptr;
static int      g_decW = 0, g_decH = 0;
static bool     g_noRam   = false;

static bool hasExt(const char* name, const char* ext) {
    const size_t nl = strlen(name), el = strlen(ext);
    return nl > el && !strcasecmp(name + nl - el, ext);
}

static bool isBookFile(const char* name) {
    return hasExt(name, ".epub") || hasExt(name, ".txt");
}

static void shelfPath(int idx, char* out, size_t cap) {
    snprintf(out, cap, "%s/%s", BOOKS_DIR, g_shelf[idx].file);
}

static void progressKey(int idx, char* out, size_t cap) {
    uint32_t h = 2166136261u;
    for (const char* p = g_shelf[idx].file; *p; p++) {
        h ^= (uint8_t)*p;
        h *= 16777619u;
    }
    snprintf(out, cap, "bk_%08x", (unsigned)h);
}

static void saveProgress() {
    if (g_sel < 0 || g_sel >= g_count || !g_metaOk) return;
    char key[16], val[24];
    progressKey(g_sel, key, sizeof(key));
    snprintf(val, sizeof(val), "%d/%d", g_chapter, g_page);
    storePutStr(key, val);
    storePutStr(BOOK_NVS_LAST, g_shelf[g_sel].file);
}

static void loadProgress() {
    if (g_sel < 0 || g_sel >= g_count) return;
    char key[16];
    progressKey(g_sel, key, sizeof(key));
    const String v = storeGetStr(key, "");
    if (!v.length()) return;
    const int slash = v.indexOf('/');
    if (slash <= 0) return;
    const int ch = v.substring(0, slash).toInt();
    const int pg = v.substring(slash + 1).toInt();
    if (ch >= 0 && ch < g_spineCount) { g_chapter = ch; g_page = pg; }
}

static void fitBox(int sw, int sh, int* ow, int* oh) {
    if (sw <= 0 || sh <= 0) { *ow = 0; *oh = 0; return; }
    int w = COVER_MAX_W, h = sh * COVER_MAX_W / sw;
    if (h > COVER_MAX_H) { h = COVER_MAX_H; w = sw * COVER_MAX_H / sh; }
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    *ow = w; *oh = h;
}

static void blitCover() {
    static const uint8_t bayer[4][4] = {
        {  0,  8,  2, 10 },
        { 12,  4, 14,  6 },
        {  3, 11,  1,  9 },
        { 15,  7, 13,  5 },
    };
    if (!g_cover || !g_coverW) return;

    const int x0 = SHELF_BOX_X + g_coverOffX;
    const int y0 = SHELF_BOX_Y + g_coverOffY;
    gfxFillRect(x0 - 1, y0 - 1, x0 + g_coverW, y0 + g_coverH, BLACK);
    gfxFillRect(x0, y0, x0 + g_coverW - 1, y0 + g_coverH - 1, WHITE);

    for (int y = 0; y < g_coverH; y++) {
        const uint8_t* row = g_cover + (size_t)y * COVER_MAX_W;
        const int py = y0 + y;
        if (py < 0 || py >= SCREEN_H) continue;
        for (int x = 0; x < g_coverW; x++) {
            const int px = x0 + x;
            if (px < 0 || px >= SCREEN_W) continue;
            const int t = bayer[py & 3][px & 3] * 16 + 8;
            gfxPixel(px, py, (row[x] > t) ? WHITE : BLACK);
        }
    }
}

template <typename T> struct PsramObject {
    void* raw;
    T*    obj;
    PsramObject()
        : raw(heap_caps_malloc(sizeof(T), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)), obj(nullptr) {
        if (raw) obj = new (raw) T();
    }
    ~PsramObject() {
        if (obj) obj->~T();
        if (raw) heap_caps_free(raw);
    }
    bool ok() const { return obj != nullptr; }
};

static int jpegDraw(JPEGDRAW* pDraw) {
    if (!g_decBuf) return 0;
    const uint8_t* s = (const uint8_t*)pDraw->pPixels;
    for (int y = 0; y < pDraw->iHeight; y++) {
        const int dy = pDraw->y + y;
        if (dy < 0 || dy >= g_decH) continue;
        const uint8_t* srow = s + (size_t)y * pDraw->iWidth;
        uint8_t* drow = g_decBuf + (size_t)dy * g_decW;
        for (int x = 0; x < pDraw->iWidthUsed; x++) {
            const int dx = pDraw->x + x;
            if (dx < 0 || dx >= g_decW) continue;
            drow[dx] = srow[x];
        }
    }
    return 1;
}

static void resampleCover(int sw, int sh, int dw, int dh) {
    if (sw < 1 || sh < 1 || dw < 1 || dh < 1) return;
    for (int y = 0; y < dh; y++) {
        const int sy = (int)((int64_t)y * sh / dh);
        const uint8_t* srow = g_decBuf + (size_t)(sy < sh ? sy : sh - 1) * sw;
        uint8_t* drow = g_cover + (size_t)y * COVER_MAX_W;
        for (int x = 0; x < dw; x++) {
            const int sx = (int)((int64_t)x * sw / dw);
            drow[x] = srow[sx < sw ? sx : sw - 1];
        }
    }
}

static bool decodeJpeg(const uint8_t* data, uint32_t size) {
    PsramObject<JPEGDEC> holder;
    if (!holder.ok()) {
        return false;
    }
    JPEGDEC& jpg = *holder.obj;
    if (!jpg.openRAM((uint8_t*)data, size, jpegDraw)) return false;

    const int sw = jpg.getWidth(), sh = jpg.getHeight();
    if (sw <= 0 || sh <= 0) { jpg.close(); return false; }

    int scale = 1;
    while (scale < 8 && (sw / (scale * 2) >= COVER_MAX_W &&
                         sh / (scale * 2) >= COVER_MAX_H)) scale *= 2;

    g_decW = sw / scale;
    g_decH = sh / scale;
    if (g_decW < 1) g_decW = 1;
    if (g_decH < 1) g_decH = 1;

    const size_t need = (size_t)g_decW * g_decH;
    if (!g_decBuf) g_decBuf = (uint8_t*)heap_caps_malloc(need, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g_decBuf) { jpg.close(); return false; }

    jpg.setPixelType(EIGHT_BIT_GRAYSCALE);
    const int opts = (scale == 2) ? JPEG_SCALE_HALF
                   : (scale == 4) ? JPEG_SCALE_QUARTER
                   : (scale == 8) ? JPEG_SCALE_EIGHTH : 0;

    const int rc = jpg.decode(0, 0, opts | JPEG_LUMA_ONLY);
    jpg.close();
    if (rc != 1) return false;

    int dw, dh;
    fitBox(g_decW, g_decH, &dw, &dh);
    g_coverW = dw; g_coverH = dh;
    g_coverOffX = (COVER_MAX_W - dw) / 2;
    g_coverOffY = (COVER_MAX_H - dh) / 2;
    memset(g_cover, 0xFF, (size_t)COVER_MAX_W * COVER_MAX_H);
    resampleCover(g_decW, g_decH, dw, dh);
    return true;
}

static int g_pngW = 0, g_pngH = 0;
static int g_pngDw = 0, g_pngDh = 0;

static int pngIndexAt(const uint8_t* row, int x, int bpp) {
    switch (bpp) {
        case 1:  return (row[x >> 3] >> (7 - (x & 7))) & 1;
        case 2:  return (row[x >> 2] >> (6 - ((x & 3) << 1))) & 3;
        case 4:  return (row[x >> 1] >> ((x & 1) ? 0 : 4)) & 15;
        default: return row[x];
    }
}

static int pngDrawLine(PNGDRAW* pDraw) {
    if (!g_cover || !g_pngH || !g_pngDw || !g_pngDh) return 1;

    const int sy = pDraw->y;
    int dy0 = (sy * g_pngDh) / g_pngH;
    int dy1 = ((sy + 1) * g_pngDh) / g_pngH;
    if (dy1 <= dy0) dy1 = dy0 + 1;

    const uint8_t* s0 = pDraw->pPixels;
    const int bpp = pDraw->iBpp;

    for (int dy = dy0; dy < dy1 && dy < g_pngDh; dy++) {
        const int py = g_coverOffY + dy;
        if (py < 0 || py >= COVER_MAX_H) continue;
        uint8_t* drow = g_cover + (size_t)py * COVER_MAX_W;
        for (int dx = 0; dx < g_pngDw; dx++) {
            int sx = (int)((int64_t)dx * g_pngW / g_pngDw);
            if (sx >= pDraw->iWidth) sx = pDraw->iWidth - 1;

            int lum = 255, a = 255;
            switch (pDraw->iPixelType) {
                case PNG_PIXEL_TRUECOLOR_ALPHA: {
                    const uint8_t* s = s0 + (size_t)sx * 4;
                    lum = (s[0] * 299 + s[1] * 587 + s[2] * 114) / 1000;
                    a = s[3];
                    break;
                }
                case PNG_PIXEL_GRAY_ALPHA: {
                    const uint8_t* s = s0 + (size_t)sx * 2;
                    lum = s[0]; a = s[1];
                    break;
                }
                case PNG_PIXEL_TRUECOLOR: {
                    const uint8_t* s = s0 + (size_t)sx * 3;
                    lum = (s[0] * 299 + s[1] * 587 + s[2] * 114) / 1000;
                    break;
                }
                case PNG_PIXEL_GRAYSCALE:
                    if (bpp < 8) lum = pngIndexAt(s0, sx, bpp) * 255 / ((1 << bpp) - 1);
                    else         lum = s0[(size_t)sx * ((bpp + 7) / 8)];
                    break;
                case PNG_PIXEL_INDEXED: {
                    const int idx = pngIndexAt(s0, sx, bpp);
                    const uint8_t* pal = &pDraw->pPalette[idx * 3];
                    lum = (pal[0] * 299 + pal[1] * 587 + pal[2] * 114) / 1000;
                    if (pDraw->iHasAlpha) a = pDraw->pPalette[768 + idx];
                    break;
                }
                default:
                    return 0;
            }
            const int px = g_coverOffX + dx;
            if (px < 0 || px >= COVER_MAX_W) continue;
            drow[px] = (a >= 128) ? (uint8_t)lum : 255;
        }
    }
    return 1;
}

static bool decodePng(const uint8_t* data, uint32_t size) {
    PsramObject<PNG> holder;
    if (!holder.ok()) {
        return false;
    }
    PNG& png = *holder.obj;
    if (png.openRAM((uint8_t*)data, size, pngDrawLine) != PNG_SUCCESS) return false;

    if (!pngLineBufferFits(png.getPixelType(), png.getBpp(), png.getWidth())) {
        png.close();
        return false;
    }

    g_pngW  = png.getWidth();
    g_pngH  = png.getHeight();
    if (g_pngW <= 0 || g_pngH <= 0) { png.close(); return false; }

    fitBox(g_pngW, g_pngH, &g_pngDw, &g_pngDh);
    g_coverW = g_pngDw; g_coverH = g_pngDh;
    g_coverOffX = (COVER_MAX_W - g_pngDw) / 2;
    g_coverOffY = (COVER_MAX_H - g_pngDh) / 2;
    memset(g_cover, 0xFF, (size_t)COVER_MAX_W * COVER_MAX_H);

    const int rc = png.decode(nullptr, 0);
    png.close();
    return rc == PNG_SUCCESS;
}

static bool coverLoad() {
    const char* href = epubCoverHref();
    if (!href || !*href) return false;

    const uint32_t sz = epubFileSize(href);
    if (!sz || sz > 4u * 1024u * 1024u) {
        return false;
    }

    uint8_t* buf = (uint8_t*)heap_caps_malloc(sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) return false;
    const uint32_t got = epubReadFile(href, buf, sz);
    if (!got) { heap_caps_free(buf); return false; }

    const uint32_t t0 = millis();
    bool ok;
    if (hasExt(href, ".png"))                       ok = decodePng(buf, got);
    else if (hasExt(href, ".jpg") || hasExt(href, ".jpeg")) ok = decodeJpeg(buf, got);
    else { ok = false; ; }

    heap_caps_free(buf);
    return ok;
}

static void coverFree() {
    g_coverFor = -1;
    g_coverW = g_coverH = 0;
}

static void closeBook() {
    if (!g_isTxt) epubClose();
    g_spineCount = 0;
    g_textLen = 0;
    g_lineCount = 0;
}

static void openSelected() {
    g_metaOk = false;
    g_problem = "";
    g_title[0] = 0;
    g_author[0] = 0;
    g_isTxt = false;
    coverFree();
    closeBook();

    if (g_sel < 0 || g_sel >= g_count) return;

    char path[96];
    shelfPath(g_sel, path, sizeof(path));

    if (!g_shelf[g_sel].epub) {

        g_isTxt = true;
        snprintf(g_title, sizeof(g_title), "%s", g_shelf[g_sel].file);
        char* dot = strrchr(g_title, '.');
        if (dot) *dot = 0;
        g_author[0] = 0;
        g_spineCount = 1;
        g_metaOk = true;
        return;
    }

    const uint32_t t0 = millis();
    if (!epubOpen(path)) {

        g_problem = "cannot read this book";
        return;
    }

    snprintf(g_title, sizeof(g_title), "%s", epubTitle());
    snprintf(g_author, sizeof(g_author), "%s", epubAuthor());
    if (!g_title[0]) snprintf(g_title, sizeof(g_title), "%s", g_shelf[g_sel].file);
    g_spineCount = epubSpineCount();
    g_metaOk = g_spineCount > 0;
    if (!g_metaOk) g_problem = "no readable chapters";


    if (g_metaOk) {
        if (!coverLoad()) coverFree();
        g_coverFor = g_sel;
    }
}

static int textTop() { return CONTENT_Y + BOOK_HEAD_H + BOOK_PAD_TOP; }
static int textBottom() { return SCREEN_H - BAR_BOTTOM_H - BOOK_PAD_BOTTOM; }
static int textWidth() { return SCREEN_W - BOOK_LEFT - BOOK_RIGHT; }

static int pageEnd(int from) {
    const int lineH = gfxTextLineHeight(FS_BOOK, false);
    const int bottom = textBottom();
    int y = textTop();
    int i = from;
    while (i < g_lineCount) {
        const int h = g_lines[i].gap + lineH;
        if (i > from && y + h > bottom) break;
        y += h;
        i++;
    }
    return i;
}

static int pageStart(int page) {
    int i = 0;
    for (int p = 0; p < page && i < g_lineCount; p++) i = pageEnd(i);
    return i;
}

static int pageOfLine(int line) {
    int i = 0, p = 0;
    while (i < g_lineCount) {
        const int e = pageEnd(i);
        if (line < e) return p;
        i = e;
        p++;
    }
    return p > 0 ? p - 1 : 0;
}

static int pageCount() {
    int i = 0, n = 0;
    while (i < g_lineCount) { i = pageEnd(i); n++; }
    return n > 0 ? n : 1;
}

static int measureLine(const char* s, uint32_t len, void* ctx) {
    (void)ctx;
    return gfxTextAdvW(s, len, FS_BOOK, false);
}

static void layoutText() {
    gfxReadFont(true);
    const int gap = gfxTextLineHeight(FS_BOOK, false) * BOOK_LINE_GAP_PCT / 100;
    const uint32_t t0 = millis();
    int n = bookLayout(g_textBuf, g_textLen, measureLine, nullptr,
                       textWidth(), gap, BOOK_PARA_INDENT, g_lines, BOOK_LINES_MAX);
    gfxReadFont(false);

    if (n > BOOK_LINES_MAX) n = BOOK_LINES_MAX;
    g_lineCount = n;
}

static bool loadChapter(int ch) {
    if (ch < 0 || ch >= g_spineCount) return false;

    g_chapter = ch;
    g_page = 0;
    g_lineCount = 0;
    g_anchorCount = 0;
    g_textLen = 0;

    {
        const char* href = epubSpineHref(ch);
        if (!href || !*href) return false;

        const uint32_t srcSz = epubFileSize(href);
        if (srcSz == 0 || srcSz >= BOOK_CHAPTER_MAX) {
            g_problem = "chapter too big";
            return false;
        }

        const uint32_t t0 = millis();
        if (epubReadFile(href, g_srcBuf, BOOK_CHAPTER_MAX) != srcSz) return false;
        g_srcBuf[srcSz] = 0;
        const uint32_t t1 = millis();

        g_textLen = bookStripHtml((const char*)g_srcBuf, srcSz, g_textBuf,
                                  BOOK_CHAPTER_MAX, g_anchors, BT_ANCHOR_MAX, &g_anchorCount);
    }

    layoutText();
    return true;
}

static void gotoChapter(int ch, const char* anchor, int page) {
    if (!loadChapter(ch)) return;
    if (anchor && *anchor) {
        for (int i = 0; i < g_anchorCount; i++) {
            if (!strcmp(g_anchors[i].name, anchor)) {
                const uint32_t off = g_anchors[i].offset;
                int line = 0;
                while (line + 1 < g_lineCount && g_lines[line + 1].start <= off) line++;
                g_page = pageOfLine(line);
                break;
            }
        }
    }
    if (page > 0) g_page = page;
    const int pc = pageCount();
    if (g_page >= pc) g_page = pc > 0 ? pc - 1 : 0;
    if (g_page < 0) g_page = 0;
}

static void loadTxt() {
    char path[96];
    shelfPath(g_sel, path, sizeof(path));

    File f = SD_MMC.open(path, FILE_READ);
    if (!f) { g_problem = "cannot open file"; return; }

    size_t n = f.read((uint8_t*)g_textBuf, BOOK_CHAPTER_MAX - 1);
    f.close();
    g_textBuf[n] = 0;
    g_textLen = (uint32_t)n;
}

static int shelfRows() {
    const int h = SCREEN_H - BAR_BOTTOM_H - SHELF_LIST_Y;
    const int n = h / SHELF_ROW_H;
    return n > 0 ? n : 1;
}

static void clampTop() {
    const int rows = shelfRows();
    if (g_sel < 0) g_sel = 0;
    if (g_sel >= g_count) g_sel = g_count - 1;
    if (g_sel < 0) g_sel = 0;

    if (g_sel < g_top) g_top = g_sel;
    if (g_sel >= g_top + rows) g_top = g_sel - rows + 1;
    if (g_top < 0) g_top = 0;
    const int last = g_count - rows;
    if (g_top > last) g_top = (last > 0) ? last : 0;
}

static void scanBooks() {
    g_count = 0;
    if (!g_shelf) return;

    if (!hwSDReady()) { return; }

    SD_MMC.mkdir(BOOKS_DIR);

    File dir = SD_MMC.open(BOOKS_DIR);
    if (!dir || !dir.isDirectory()) { if (dir) dir.close(); return; }

    File f;
    while (g_count < BOOKS_MAX_FILES && (f = dir.openNextFile())) {
        const char* nm = f.name();
        if (nm) {
            const char* slash = strrchr(nm, '/');
            if (slash) nm = slash + 1;
        }
        if (nm && nm[0] && nm[0] != '.' && !f.isDirectory() && isBookFile(nm)) {
            ShelfItem& e = g_shelf[g_count];
            snprintf(e.file, sizeof(e.file), "%s", nm);
            e.bytes = (uint32_t)f.size();
            e.epub  = hasExt(nm, ".epub");
            g_count++;
        }
        f.close();
    }
    dir.close();

    for (int i = 1; i < g_count; i++) {
        ShelfItem k = g_shelf[i];
        int j = i - 1;
        while (j >= 0 && strcasecmp(g_shelf[j].file, k.file) > 0) {
            g_shelf[j + 1] = g_shelf[j];
            j--;
        }
        g_shelf[j + 1] = k;
    }

    const String last = storeGetStr(BOOK_NVS_LAST, "");
    if (last.length()) {
        for (int i = 0; i < g_count; i++)
            if (last == g_shelf[i].file) { g_sel = i; break; }
    }
    clampTop();
}

static void shelfReadTitles() {
    const uint32_t t0 = millis();

    for (int i = 0; i < g_count; i++) {
        ShelfItem& e = g_shelf[i];

        snprintf(e.title, sizeof(e.title), "%s", e.file);
        char* dot = strrchr(e.title, '.');
        if (dot && dot > e.title) *dot = 0;

        if (!e.epub) continue;

        char path[96];
        shelfPath(i, path, sizeof(path));
        if (epubOpen(path)) {
            const char* t = epubTitle();
            if (t && t[0]) snprintf(e.title, sizeof(e.title), "%s", t);
            epubClose();
        }
    }

}

static void renderShelf() {
    clampTop();

    gfxText(22, CONTENT_Y + 12, "BOOKS", FS_MENU_TITLE, BLACK);
    char right[32];
    if (!hwSDReady())              snprintf(right, sizeof(right), "no SD card");
    else if (g_count == 0)         snprintf(right, sizeof(right), "empty");
    else snprintf(right, sizeof(right), "%d book%s", g_count, (g_count == 1) ? "" : "s");
    gfxTextRight(SCREEN_W - 22, CONTENT_Y + 12, right, FS_MENU_TITLE, BLACK);

    gfxRect(SHELF_BOX_X - 2, SHELF_BOX_Y - 2,
            SHELF_BOX_X + COVER_MAX_W + 1, SHELF_BOX_Y + COVER_MAX_H + 1, BLACK);

    if (g_noRam) {
        gfxTextCenter(SCREEN_W / 2, CONTENT_Y + 200, "no PSRAM for the reader", FS_BODY, BLACK);
        return;
    }

    if (g_count == 0) {
        const char* msg = !hwSDReady() ? "no SD card" : "no books in " BOOKS_DIR;
        gfxTextCenter(SCREEN_W / 2, CONTENT_Y + 200, msg, FS_BODY, BLACK);
        if (hwSDReady())
            gfxTextCenter(SCREEN_W / 2, CONTENT_Y + 250,
                          "put .epub or .txt files there", FS_SECTION, BLACK);
        return;
    }

    if (g_coverFor == g_sel && g_coverW > 0) {
        blitCover();
    } else {
        const int cx = SHELF_BOX_X + COVER_MAX_W / 2;
        char l1[64], l2[64];
        gfxTextWrap2(g_metaOk ? g_title : g_shelf[g_sel].file, COVER_MAX_W - 24,
                     FS_SECTION, false, l1, sizeof(l1), l2, sizeof(l2));
        gfxTextCenter(cx, SHELF_BOX_Y + COVER_MAX_H / 2 - 40, l1, FS_SECTION, BLACK);
        if (l2[0]) gfxTextCenter(cx, SHELF_BOX_Y + COVER_MAX_H / 2, l2, FS_SECTION, BLACK);
    }

    const int ix = SHELF_INFO_X;
    const int iw = SCREEN_W - ix - 22;

    char t1[96], t2[96];
    const char* shown = g_metaOk ? g_title : g_shelf[g_sel].file;
    gfxTextWrap2(shown, iw, FS_MENU, true, t1, sizeof(t1), t2, sizeof(t2));
    gfxText(ix, SHELF_BOX_Y + 4, t1, FS_MENU, BLACK, true);
    if (t2[0]) gfxText(ix, SHELF_BOX_Y + 46, t2, FS_MENU, BLACK, true);

    if (g_metaOk && g_author[0])
        gfxText(ix, SHELF_BOX_Y + 96, g_author, FS_SECTION, BLACK);

    char info[64];
    if (g_problem[0]) {
        snprintf(info, sizeof(info), "%s", g_problem);
    } else {
        snprintf(info, sizeof(info), "%.1f MB · %d chapter%s",
                 (double)g_shelf[g_sel].bytes / (1024.0 * 1024.0),
                 g_spineCount, (g_spineCount == 1) ? "" : "s");
    }
    gfxText(ix, SHELF_BOX_Y + (g_metaOk && g_author[0] ? 128 : 96), info, FS_SECTION, BLACK);

    const int rows = shelfRows();
    const int lx   = SHELF_LIST_X;
    const int lw   = SCREEN_W - lx - 22;
    for (int i = 0; i < rows; i++) {
        const int idx = g_top + i;
        if (idx >= g_count) break;

        const int  y0  = SHELF_LIST_Y + i * SHELF_ROW_H;
        const bool sel = (idx == g_sel);
        if (sel) gfxFillRect(lx - 10, y0, SCREEN_W - 14, y0 + SHELF_ROW_H - 6, BLACK);
        const uint16_t fg = sel ? WHITE : BLACK;

        char line[BOOK_TITLE_MAX + 4];
        snprintf(line, sizeof(line), "%s%s", sel ? "> " : "  ", g_shelf[idx].title);
        gfxTextFit(line, sizeof(line), lw, FS_BODY, sel);
        gfxText(lx, y0 + 4, line, FS_BODY, fg, sel);
    }

    if (g_count > rows) {
        const int ty0 = SHELF_LIST_Y;
        const int ty1 = SHELF_LIST_Y + rows * SHELF_ROW_H - 8;
        gfxVLine(SCREEN_W - 6, ty0, ty1, BLACK);
        int th = (ty1 - ty0) * rows / g_count;
        if (th < 12) th = 12;
        const int to = ty0 + (ty1 - ty0 - th) * g_top / (g_count - rows);
        gfxFillRect(SCREEN_W - 8, to, SCREEN_W - 4, to + th, BLACK);
    }
}

static void renderReader() {
    gfxReadFont(true);

    char head[EPUB_TITLE_MAX];
    snprintf(head, sizeof(head), "%s", g_title);
    gfxTextFit(head, sizeof(head), SCREEN_W - BOOK_LEFT - BOOK_RIGHT - 130,
               24, false);
    gfxText(BOOK_LEFT, CONTENT_Y + 4, head, 24, BLACK);

    const int pc = pageCount();
    const int pct = (g_spineCount > 0)
        ? (int)(((int64_t)g_chapter * 100 + (pc > 0 ? (g_page + 1) * 100 / pc : 0)) / g_spineCount)
        : 0;
    char right[64];
    snprintf(right, sizeof(right), "%d/%d  ch. %d/%d  %d%%",
             g_page + 1, pc, g_chapter + 1, g_spineCount, pct);
    gfxTextRight(SCREEN_W - BOOK_RIGHT, CONTENT_Y + 6, right, FS_BAR, BLACK);
    gfxHLine(BOOK_LEFT, SCREEN_W - BOOK_RIGHT, CONTENT_Y + BOOK_HEAD_H - 6, BLACK);

    const int lineH = gfxTextLineHeight(FS_BOOK, false);
    const int asc   = gfxTextAscent(FS_BOOK, false);

    const int first = pageStart(g_page);
    const int last  = pageEnd(first);
    int y = textTop();

    for (int i = first; i < last; i++) {
        const BookLine& ln = g_lines[i];
        y += ln.gap;
        if (ln.len)
            gfxTextBase(BOOK_LEFT + ln.indent, y + asc, g_textBuf + ln.start,
                        ln.len, FS_BOOK, BLACK, false);
        y += lineH;
    }

    gfxReadFont(false);
}

static int tocRows() {
    const int h = SCREEN_H - BAR_BOTTOM_H - (CONTENT_Y + 56);
    const int n = h / FS_MENU;
    return n > 0 ? n : 1;
}

static void tocClamp() {
    const int n = epubTocCount();
    const int rows = tocRows();
    if (g_tocSel < 0) g_tocSel = 0;
    if (g_tocSel >= n) g_tocSel = n - 1;
    if (g_tocSel < 0) g_tocSel = 0;
    if (g_tocSel < g_tocTop) g_tocTop = g_tocSel;
    if (g_tocSel >= g_tocTop + rows) g_tocTop = g_tocSel - rows + 1;
    if (g_tocTop < 0) g_tocTop = 0;
    const int last = n - rows;
    if (g_tocTop > last) g_tocTop = (last > 0) ? last : 0;
}

static void renderToc() {
    tocClamp();

    const int n = epubTocCount();
    gfxText(22, CONTENT_Y + 12, "CONTENTS", FS_MENU_TITLE, BLACK);
    char right[32];
    snprintf(right, sizeof(right), "%d", n);
    gfxTextRight(SCREEN_W - 22, CONTENT_Y + 12, right, FS_MENU_TITLE, BLACK);

    if (n == 0) {
        gfxTextCenter(SCREEN_W / 2, CONTENT_Y + 150, "no contents in this book", FS_BODY, BLACK);
        return;
    }

    const int rows = tocRows();
    const int y0   = CONTENT_Y + 56;

    for (int i = 0; i < rows; i++) {
        const int idx = g_tocTop + i;
        if (idx >= n) break;

        const EpubTocItem* it = epubToc(idx);
        const int  ry = y0 + i * FS_MENU;
        const bool sel = (idx == g_tocSel);
        if (sel) gfxFillRect(10, ry - 2, SCREEN_W - 14, ry + FS_MENU - 4, BLACK);
        const uint16_t fg = sel ? WHITE : BLACK;

        int depth = it->depth;
        if (depth > 2) depth = 2;

        char line[EPUB_TITLE_MAX];
        snprintf(line, sizeof(line), "%s", it->title);
        const int indent = 22 + depth * 24;
        gfxTextFit(line, sizeof(line), SCREEN_W - indent - 24, FS_MENU, sel);
        gfxText(indent, ry, line, FS_MENU, fg, sel);

    }

    if (n > rows) {
        const int ty0 = y0;
        const int ty1 = y0 + rows * FS_MENU - 8;
        gfxVLine(SCREEN_W - 6, ty0, ty1, BLACK);
        int th = (ty1 - ty0) * rows / n;
        if (th < 12) th = 12;
        const int to = ty0 + (ty1 - ty0 - th) * g_tocTop / (n - rows);
        gfxFillRect(SCREEN_W - 8, to, SCREEN_W - 4, to + th, BLACK);
    }
}

static void allocPools() {
    if (!g_shelf)
        g_shelf = (ShelfItem*)heap_caps_malloc(sizeof(ShelfItem) * BOOKS_MAX_FILES,
                                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g_srcBuf)
        g_srcBuf = (uint8_t*)heap_caps_malloc(BOOK_CHAPTER_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g_textBuf)
        g_textBuf = (char*)heap_caps_malloc(BOOK_CHAPTER_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g_lines)
        g_lines = (BookLine*)heap_caps_malloc(sizeof(BookLine) * BOOK_LINES_MAX,
                                              MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g_cover)
        g_cover = (uint8_t*)heap_caps_malloc((size_t)COVER_MAX_W * COVER_MAX_H,
                                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g_anchors)
        g_anchors = (BookAnchor*)heap_caps_malloc(sizeof(BookAnchor) * BT_ANCHOR_MAX,
                                                  MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);

    g_noRam = (!g_shelf || !g_srcBuf || !g_textBuf || !g_lines || !g_cover || !g_anchors);
}

void bookEnter() {
    g_exit = false;
    g_screen = BSCR_LIB;
    g_sel = 0;
    g_top = 0;
    g_chapter = 0;
    g_page = 0;
    g_problem = "";
    g_metaOk = false;

    allocPools();
    if (g_noRam) return;

    scanBooks();
    shelfReadTitles();

    const uint32_t t0 = millis();
    openSelected();
}

void bookLeave() {
    closeBook();
    coverFree();
    if (g_anchors) { heap_caps_free(g_anchors); g_anchors = nullptr; }
    if (g_decBuf)  { heap_caps_free(g_decBuf);  g_decBuf = nullptr; }
    if (g_cover)   { heap_caps_free(g_cover);   g_cover = nullptr; }
    if (g_lines)   { heap_caps_free(g_lines);   g_lines = nullptr; }
    if (g_textBuf) { heap_caps_free(g_textBuf); g_textBuf = nullptr; }
    if (g_srcBuf)  { heap_caps_free(g_srcBuf);  g_srcBuf = nullptr; }
    if (g_shelf)   { heap_caps_free(g_shelf);   g_shelf = nullptr; }
    g_count = 0;
}

BookScreen bookScreen() { return g_screen; }

static void openBookForReading() {
    if (g_sel < 0 || g_sel >= g_count) return;
    if (!g_metaOk) return;

    g_chapter = 0;
    g_page = 0;

    if (g_isTxt) {

        loadTxt();
        if (!g_textLen) return;
        layoutText();
    } else {
        loadProgress();
        if (!loadChapter(g_chapter)) {
            if (!loadChapter(0)) { g_problem = "cannot read this book"; return; }
        }
    }

    const int pc = pageCount();
    if (g_page >= pc) g_page = pc > 0 ? pc - 1 : 0;
    if (g_page < 0) g_page = 0;

    g_screen = BSCR_READ;
}

static void turnPage(int dir) {
    const int pc = pageCount();
    if (dir > 0) {
        if (g_page + 1 < pc) { g_page++; return; }
        if (g_chapter + 1 >= g_spineCount) return;
        saveProgress();

        if (!loadChapter(g_chapter + 1)) return;
    } else {
        if (g_page > 0) { g_page--; return; }
        if (g_chapter <= 0) return;
        saveProgress();
        if (!loadChapter(g_chapter - 1)) return;
        g_page = pageCount() - 1;
    }
}

void bookHandleKey(const KeyEvent& ev) {
    switch (g_screen) {
        case BSCR_LIB:
            switch (ev.action) {
                case KACT_UP:
                    if (g_count > 0) {
                        g_sel--;
                        if (g_sel < 0) g_sel = g_count - 1;
                        clampTop();
                        openSelected();
                        uiMarkDirty();
                    }
                    break;
                case KACT_DOWN:
                    if (g_count > 0) {
                        g_sel++;
                        if (g_sel >= g_count) g_sel = 0;
                        clampTop();
                        openSelected();
                        uiMarkDirty();
                    }
                    break;
                case KACT_SELECT:
                    openBookForReading();
                    uiMarkDirty();
                    break;
                case KACT_BACK:
                    saveProgress();
                    g_exit = true;
                    break;
                default: break;
            }
            break;

        case BSCR_READ:
            switch (ev.action) {
                case KACT_UP:   turnPage(-1); uiMarkDirty(); break;
                case KACT_DOWN: turnPage(1);  uiMarkDirty(); break;
                case KACT_SELECT:
                    if (!g_isTxt) { g_screen = BSCR_TOC; g_tocSel = 0; g_tocTop = 0; }
                    uiMarkDirty();
                    break;
                case KACT_BACK:
                    saveProgress();
                    g_screen = BSCR_LIB;
                    uiMarkDirty();
                    break;
                default: break;
            }
            break;

        case BSCR_TOC:
            switch (ev.action) {
                case KACT_UP:
                    if (epubTocCount() > 0) {
                        g_tocSel = (g_tocSel - 1 + epubTocCount()) % epubTocCount();
                        uiMarkDirty();
                    }
                    break;
                case KACT_DOWN:
                    if (epubTocCount() > 0) {
                        g_tocSel = (g_tocSel + 1) % epubTocCount();
                        uiMarkDirty();
                    }
                    break;
                case KACT_SELECT: {
                    const EpubTocItem* it = epubToc(g_tocSel);
                    if (it) {
                        const int ch = epubSpineIndexForHref(it->href);
                        if (ch >= 0) {
                            gotoChapter(ch, it->anchor, 0);
                            saveProgress();
                            g_screen = BSCR_READ;
                        }
                    }
                    uiMarkDirty();
                    break;
                }
                case KACT_BACK:
                    g_screen = BSCR_READ;
                    uiMarkDirty();
                    break;
                default: break;
            }
            break;
    }
}

const char* bookHints() {
    switch (g_screen) {
        case BSCR_READ: return "UP/DOWN page   RIGHT contents   LEFT shelf";
        case BSCR_TOC:  return "UP/DOWN move   RIGHT go   LEFT back";
        default:        return "UP/DOWN move   RIGHT read   LEFT back";
    }
}

bool bookConsumeExit() {
    const bool e = g_exit;
    g_exit = false;
    return e;
}

void bookRender() {
    switch (g_screen) {
        case BSCR_READ: renderReader(); break;
        case BSCR_TOC:  renderToc();    break;
        default:        renderShelf();  break;
    }
}

