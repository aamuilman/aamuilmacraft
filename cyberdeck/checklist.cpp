#include "checklist.h"
#include "checklist_fmt.h"
#include "gfx.h"
#include "hw.h"
#include "ui.h"

#include <SD_MMC.h>
#include <esp_heap_caps.h>
#include <string.h>
#include <stdlib.h>

static struct ClModel* g_m     = nullptr;
static ChecklistScreen g_scr   = CSCR_LISTS;

static int  g_sel      = 0;
static int  g_top      = 0;
static int  g_curList  = -1;

static bool g_exit     = false;
static bool g_confirm  = false;
static bool g_saving   = false;
static bool g_sdOk     = false;
static bool g_readOnly = false;

static char g_status[32] = "";

static bool g_editing  = false;
static bool g_editName = false;
static char g_edit[CHECKLIST_TEXT_MAX];
static int  g_editLen  = 0;

static const int kPadX   = 16;
static const int kRowH   = 56;
static const int kBox    = 26;

static int listFirstY() { return CONTENT_Y + 48; }
static int listRows()   { return (SCREEN_H - BAR_BOTTOM_H - listFirstY()) / kRowH; }

static const char kSeed[] =
    "== Home\n"
    "\n"
    "[ ] Make the bed\n"
    "[ ] Wash the dishes\n"
    "[ ] Wipe kitchen counters\n"
    "[ ] Wipe the dining table\n"
    "[ ] Take out the trash\n"
    "[ ] Sweep the floors\n"
    "[ ] Air out the rooms\n"
    "[ ] Water the plants\n"
    "[ ] Tidy up the living room\n"
    "[ ] Clean the bathroom sink\n"
    "\n"
    "== Before leaving home\n"
    "\n"
    "[ ] Close the windows\n"
    "[ ] Turn off the lights\n"
    "[ ] Check the iron is off\n"
    "[ ] Check the stove\n"
    "[ ] Turn off the water\n"
    "[ ] Turn off the gas\n"
    "[ ] Set the alarm\n"
    "[ ] Lock the door\n"
    "[ ] Take the keys\n"
    "[ ] Take the phone and wallet\n"
    "\n"
    "== Travel\n"
    "\n"
    "[ ] Passport and ID\n"
    "[ ] Phone charger\n"
    "[ ] Power adapter\n"
    "[ ] Tickets and booking\n"
    "[ ] Toothbrush\n"
    "[ ] Headphones\n";

static void seedModel() {
    clReset(g_m);
    char   line[256];
    size_t n = 0;
    for (const char* p = kSeed; ; p++) {
        const char c = *p;
        if (c == '\n' || c == 0) {
            line[n] = 0;
            clParseLine(g_m, line);
            n = 0;
            if (c == 0) break;
        } else if (n < sizeof(line) - 1) {
            line[n++] = c;
        }
    }
}

static bool ensureModel() {
    if (g_m) return true;
    g_m = (struct ClModel*)heap_caps_malloc(sizeof(struct ClModel),
                                            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g_m) {
        g_m = (struct ClModel*)heap_caps_malloc(sizeof(struct ClModel),
                                                MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    if (!g_m) { snprintf(g_status, sizeof(g_status), "no memory"); return false; }
    clReset(g_m);
    return true;
}

static void loadFrom(const char* path) {
    File f = SD_MMC.open(path, FILE_READ);
    if (!f) { snprintf(g_status, sizeof(g_status), "read failed"); return; }

    char   line[256];
    size_t n        = 0;
    bool   skipping = false;
    size_t total    = 0;
    bool   tooBig   = false;
    uint8_t chunk[256];

    for (;;) {
        const int got = (int)f.read(chunk, sizeof(chunk));
        if (got <= 0) break;
        for (int i = 0; i < got; i++) {
            total++;
            const char c = (char)chunk[i];
            if (c == '\n') {
                line[n] = 0;
                if (!skipping) clParseLine(g_m, line);
                n = 0;
                skipping = false;
            } else if (n < sizeof(line) - 1) {
                if (!skipping) line[n++] = c;
            } else {
                skipping = true;
            }
        }

        if (total > CHECKLIST_FILE_MAX) {
            tooBig = true;
            break;
        }
    }

    if (n > 0 && !skipping && !tooBig) {
        line[n] = 0;
        clParseLine(g_m, line);
    }
    f.close();

    if (tooBig || g_m->overflow) {
        g_readOnly = true;
        snprintf(g_status, sizeof(g_status), "file too big - read only");
    }
}

static bool saveAll() {
    if (!g_sdOk || g_readOnly || !g_m) return false;

    const size_t need = clMeasure(g_m);
    if (need > CHECKLIST_FILE_MAX) {
        snprintf(g_status, sizeof(g_status), "checklist full");
        return false;
    }

    char* buf = (char*)malloc(need + 1);
    if (!buf) { snprintf(g_status, sizeof(g_status), "no memory"); return false; }
    clSerialize(g_m, buf, need + 1);

    g_saving = true;
    bool ok = true;

    File f = SD_MMC.open(CHECKLIST_TMP_PATH, FILE_WRITE);
    if (!f) {
        ok = false;
    } else {
        const size_t wrote = f.write((const uint8_t*)buf, need);
        f.close();
        if (wrote != need) ok = false;
    }

    if (ok) {
        if (!SD_MMC.exists(CHECKLIST_TMP_PATH)) {
            ok = false;
        } else {
            File chk = SD_MMC.open(CHECKLIST_TMP_PATH, FILE_READ);
            const size_t got = chk ? (size_t)chk.size() : 0;
            if (chk) chk.close();
            if (got != need) {
                ok = false;
            }
        }
    }

    if (ok) {
        SD_MMC.remove(CHECKLIST_PATH);
        if (!SD_MMC.rename(CHECKLIST_TMP_PATH, CHECKLIST_PATH) ||
            !SD_MMC.exists(CHECKLIST_PATH)) {
            ok = false;
        }
    }

    g_saving = false;
    free(buf);

    snprintf(g_status, sizeof(g_status), ok ? "saved" : "save failed");
    return ok;
}

static void loadAll() {
    clReset(g_m);
    g_readOnly = false;
    g_status[0] = 0;

    g_sdOk = hwSDReady();
    if (!g_sdOk) { snprintf(g_status, sizeof(g_status), "no SD card"); return; }

    const char* path = CHECKLIST_PATH;
    if (!SD_MMC.exists(path) && SD_MMC.exists(CHECKLIST_TMP_PATH)) path = CHECKLIST_TMP_PATH;

    if (!SD_MMC.exists(path)) {
        seedModel();
        saveAll();
        return;
    }
    loadFrom(path);
}

static int rowCount() {
    if (g_scr == CSCR_LISTS) return 1 + g_m->listCount;
    const int n = (g_curList >= 0 && g_curList < g_m->listCount)
                ? g_m->lists[g_curList].count : 0;
    return n + 2;
}

static int clearRow() { return rowCount() - 1; }

static void clampTop() {
    const int rows  = listRows();
    const int count = rowCount();

    if (g_sel < 0) g_sel = 0;
    if (g_sel >= count) g_sel = count - 1;
    if (g_sel < 0) g_sel = 0;
    if (g_sel < g_top) g_top = g_sel;
    if (g_sel >= g_top + rows) g_top = g_sel - rows + 1;
    if (g_top < 0) g_top = 0;
    if (g_top > count - rows) g_top = (count > rows) ? count - rows : 0;
}

static bool sdUsable() { return g_sdOk && !g_readOnly; }

static void beginEdit(bool isName, bool needKeys) {
    if (!sdUsable()) return;
    if (needKeys && !keysAlive()) {
        snprintf(g_status, sizeof(g_status), "keyboard needed");
        uiMarkDirty();
        return;
    }
    g_editing  = true;
    g_editName = isName;
    g_editLen  = 0;
    g_edit[0]  = 0;
    snprintf(g_status, sizeof(g_status), "typing");
    uiMarkDirty();
}

static void commitName() {
    char name[CHECKLIST_NAME_MAX];
    clCopyBounded(name, sizeof(name), g_edit);
    clSanitizeName(name);

    if (!name[0]) { snprintf(g_status, sizeof(g_status), "empty name"); return; }
    if (clFindList(g_m, name) >= 0) {
        snprintf(g_status, sizeof(g_status), "name already used");
        return;
    }
    if (g_m->listCount >= CHECKLIST_LIST_MAX) {
        snprintf(g_status, sizeof(g_status), "checklist full");
        return;
    }
    if (clMeasure(g_m) + clListCost(name, g_m->listCount == 0) > CHECKLIST_FILE_MAX) {
        snprintf(g_status, sizeof(g_status), "checklist full");
        return;
    }
    const int li = clAddList(g_m, name);
    if (li < 0) { snprintf(g_status, sizeof(g_status), "checklist full"); return; }

    saveAll();
    g_sel = li + 1;
    clampTop();
}

static void commitItem() {
    if (g_curList < 0) return;

    char text[CHECKLIST_TEXT_MAX];
    clCopyBounded(text, sizeof(text), g_edit);
    char* t = clTrim(text);
    if (!*t) { snprintf(g_status, sizeof(g_status), "empty item"); return; }

    struct ClList* l = &g_m->lists[g_curList];
    if (l->count >= CHECKLIST_ITEM_MAX) {
        snprintf(g_status, sizeof(g_status), "checklist full");
        return;
    }
    if (clMeasure(g_m) + clItemCost(t) > CHECKLIST_FILE_MAX) {
        snprintf(g_status, sizeof(g_status), "checklist full");
        return;
    }
    if (!clInsertItem(g_m, g_curList, t, false)) {
        snprintf(g_status, sizeof(g_status), "checklist full");
        return;
    }

    saveAll();
    g_sel = l->count;
    clampTop();
}

static void deleteSelected() {
    if (!sdUsable()) return;
    if (g_scr == CSCR_LISTS) {
        if (g_sel < 1) return;
        if (!clDeleteList(g_m, g_sel - 1)) return;
        saveAll();
    } else {
        if (g_curList < 0) return;
        if (g_sel < 1) return;
        if (g_sel == clearRow()) return;
        if (!clDeleteItem(g_m, g_curList, g_sel - 1)) return;
        saveAll();
    }
    clampTop();
}

static void toggleItem(int ii) {
    if (!sdUsable() || !g_m) return;
    if (g_curList < 0 || g_curList >= g_m->listCount) return;
    struct ClList* l = &g_m->lists[g_curList];
    if (ii < 0 || ii >= l->count) return;
    g_m->items[l->first + ii].done = !g_m->items[l->first + ii].done;
    saveAll();
}

static int listDone(const struct ClList* l) {
    int d = 0;
    for (int i = 0; i < l->count; i++) if (g_m->items[l->first + i].done) d++;
    return d;
}

static void clearChecks() {
    if (!sdUsable() || !g_m) return;
    if (g_curList < 0 || g_curList >= g_m->listCount) return;

    struct ClList* l = &g_m->lists[g_curList];
    bool any = false;
    for (int i = 0; i < l->count; i++) {
        struct ClItem* it = &g_m->items[l->first + i];
        if (it->done) { it->done = false; any = true; }
    }

    if (!any) { snprintf(g_status, sizeof(g_status), "nothing checked"); return; }
    saveAll();
}

static void linePx(int x0, int y0, int x1, int y1, uint16_t col, int thick) {
    const int dx = (x1 > x0) ? (x1 - x0) : (x0 - x1);
    const int dy = (y1 > y0) ? (y1 - y0) : (y0 - y1);
    const int sx = (x0 < x1) ? 1 : -1;
    const int sy = (y0 < y1) ? 1 : -1;
    int err = dx - dy;

    for (;;) {
        for (int t = 0; t < thick; t++) gfxPixel(x0, y0 + t, col);
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * err;
        if (e2 >= -dy) { err -= dy; x0 += sx; }
        if (e2 <=  dx) { err += dx; y0 += sy; }
    }
}

static void drawCheckbox(int x, int y, bool done, uint16_t fg) {
    if (done) {
        gfxFillRect(x, y, x + kBox - 1, y + kBox - 1, fg);
        const uint16_t tick = (fg == BLACK) ? WHITE : BLACK;
        linePx(x + 6, y + 13, x + 11, y + 19, tick, 2);
        linePx(x + 11, y + 19, x + 20, y + 7, tick, 2);
    } else {
        gfxRect(x, y, x + kBox - 1, y + kBox - 1, fg);
    }
}

static void drawScrollbar(int count, int rows) {
    if (count <= rows) return;
    const int firstY = listFirstY();
    const int ty0 = firstY;
    const int ty1 = firstY + rows * kRowH - 8;
    gfxVLine(SCREEN_W - 6, ty0, ty1, BLACK);
    int th = (ty1 - ty0) * rows / count;
    if (th < 12) th = 12;
    const int to = ty0 + (ty1 - ty0 - th) * g_top / (count - rows);
    gfxFillRect(SCREEN_W - 8, to, SCREEN_W - 4, to + th, BLACK);
}

static void drawEditBar() {
    const int y = SCREEN_H - BAR_BOTTOM_H;

    gfxFillRect(0, y, SCREEN_W - 1, SCREEN_H - 1, WHITE);
    gfxHLine(0, SCREEN_W - 1, y, BLACK);

    char shown[64];
    snprintf(shown, sizeof(shown), "%s_", g_edit);
    gfxText(kPadX, y + 9, shown, FS_BAR, BLACK);

    char cnt[24];
    const int lim = g_editName ? CHECKLIST_NAME_MAX - 1 : CHECKLIST_TEXT_MAX - 1;
    snprintf(cnt, sizeof(cnt), "%d/%d", g_editLen, lim);
    gfxTextRight(SCREEN_W - kPadX, y + 9, cnt, FS_BAR, BLACK);

    const char* tip = "ENTER save   ESC cancel";
    const int   tw  = gfxTextW(tip, FS_BAR, false);
    const int   cw  = gfxTextW(cnt, FS_BAR, false);
    const int   tx  = SCREEN_W - kPadX - cw - 28;
    if (tx - tw > kPadX + gfxTextW(shown, FS_BAR, false) + 16)
        gfxTextRight(tx, y + 9, tip, FS_BAR, BLACK);
}

static void drawLists() {
    const int firstY = listFirstY();
    const int rows   = listRows();
    const int count  = rowCount();

    gfxText(kPadX, CONTENT_Y + 12, "CHECKLISTS", FS_MENU_TITLE, BLACK);

    char right[48];
    if (g_status[0]) snprintf(right, sizeof(right), "%s", g_status);
    else             snprintf(right, sizeof(right), "%d lists", g_m->listCount);
    gfxTextRight(SCREEN_W - kPadX, CONTENT_Y + 12, right, FS_MENU_TITLE, BLACK);

    const int metaW = gfxTextW("88/88", FS_SECTION, false) + 16;

    for (int i = 0; i < rows; i++) {
        const int idx = g_top + i;
        if (idx >= count) break;

        const int  y0  = firstY + i * kRowH;
        const int  y1  = y0 + kRowH - 6;
        const bool sel = (idx == g_sel);
        if (sel) gfxFillRect(10, y0, SCREEN_W - 12, y1, BLACK);
        const uint16_t fg = sel ? WHITE : BLACK;

        if (idx == 0) {
            gfxText(22, y0 + 6, "+ New list", FS_MENU, fg, sel);
            continue;
        }

        const struct ClList* l = &g_m->lists[idx - 1];

        char name[CHECKLIST_NAME_MAX + 24];
        snprintf(name, sizeof(name), "%s", l->name);
        gfxTextFit(name, sizeof(name), SCREEN_W - 46 - metaW, FS_MENU, sel);
        gfxText(22, y0 + 6, name, FS_MENU, fg, sel);

        char meta[16];
        snprintf(meta, sizeof(meta), "%d/%d", listDone(l), l->count);
        gfxTextRight(SCREEN_W - 24, y0 + 12, meta, FS_SECTION, fg);
    }

    if (g_m->listCount == 0) {
        gfxTextCenter(SCREEN_W / 2, firstY + kRowH + 20,
                      "no checklists yet", FS_BODY, BLACK);
        gfxTextCenter(SCREEN_W / 2, firstY + kRowH + 70,
                      "choose + New list to make one", FS_SECTION, BLACK);
    }

    drawScrollbar(count, rows);
}

static void drawItems() {
    if (g_curList < 0 || g_curList >= g_m->listCount) return;

    const struct ClList* l = &g_m->lists[g_curList];
    const int firstY = listFirstY();
    const int rows   = listRows();
    const int count  = rowCount();

    char title[64];
    snprintf(title, sizeof(title), "%s", l->name);
    gfxTextFit(title, sizeof(title), SCREEN_W - 260, FS_MENU_TITLE, false);
    gfxText(kPadX, CONTENT_Y + 12, title, FS_MENU_TITLE, BLACK);

    char right[48];
    if (g_status[0]) snprintf(right, sizeof(right), "%s", g_status);
    else             snprintf(right, sizeof(right), "%d/%d done", listDone(l), l->count);
    gfxTextRight(SCREEN_W - kPadX, CONTENT_Y + 12, right, FS_MENU_TITLE, BLACK);

    for (int i = 0; i < rows; i++) {
        const int idx = g_top + i;
        if (idx >= count) break;

        const int  y0  = firstY + i * kRowH;
        const int  y1  = y0 + kRowH - 6;
        const bool sel = (idx == g_sel);
        if (sel) gfxFillRect(10, y0, SCREEN_W - 12, y1, BLACK);
        const uint16_t fg = sel ? WHITE : BLACK;

        if (idx == 0) {
            gfxText(22, y0 + 6, "+ New item", FS_MENU, fg, sel);
            continue;
        }

        if (idx == clearRow()) {
            gfxText(22, y0 + 6, "Clear checks", FS_MENU, fg, sel);
            continue;
        }

        const struct ClItem* it = &g_m->items[l->first + idx - 1];
        drawCheckbox(22, y0 + 12, it->done, fg);

        char text[CHECKLIST_TEXT_MAX + 8];
        snprintf(text, sizeof(text), "%s", it->text);
        gfxTextFit(text, sizeof(text), SCREEN_W - 46 - (22 + kBox + 14), FS_MENU, sel);
        gfxText(22 + kBox + 14, y0 + 6, text, FS_MENU, fg, sel);
    }

    drawScrollbar(count, rows);
}

void checklistRender() {
    if (!g_m) {
        gfxTextCenter(SCREEN_W / 2, CONTENT_Y + CONTENT_H / 2 - 20,
                      "Checklists unavailable", FS_GREETING, BLACK, true);
        return;
    }

    if (!g_sdOk) {
        gfxTextCenter(SCREEN_W / 2, CONTENT_Y + CONTENT_H / 2 - 30,
                      "no SD card", FS_BODY, BLACK);
        gfxTextCenter(SCREEN_W / 2, CONTENT_Y + CONTENT_H / 2 + 20,
                      "checklists live on the card", FS_SECTION, BLACK);
        return;
    }

    if (g_scr == CSCR_LISTS) drawLists();
    else                     drawItems();

    if (g_editing)  drawEditBar();

    if (g_confirm) {
        const float fs  = FS_MENU;
        const int   pad = 18;
        const char* msg = (g_scr == CSCR_LISTS) ? "Delete this checklist?"
                                                : "Delete this item?";
        const int w = gfxTextW(msg, fs, true) + 2 * pad;
        const int h = gfxTextH(fs, true) + 2 * pad;
        const int cx = SCREEN_W / 2;
        const int cy = CONTENT_Y + CONTENT_H / 2;
        const int y  = cy - h / 2;
        gfxFillRect(cx - w / 2, y, cx + w / 2, y + h, BLACK);
        gfxTextCenter(cx, y + pad, msg, fs, WHITE, true);
    }
}

static void editKey(const KeyEvent& ev) {
    switch (ev.action) {
        case KACT_CHAR:
            if (g_editLen < (g_editName ? CHECKLIST_NAME_MAX - 1 : CHECKLIST_TEXT_MAX - 1)) {
                g_edit[g_editLen++] = ev.ch;
                g_edit[g_editLen]   = 0;
            } else {
                snprintf(g_status, sizeof(g_status), "limit %d characters",
                         g_editName ? CHECKLIST_NAME_MAX - 1 : CHECKLIST_TEXT_MAX - 1);
            }
            uiMarkDirty();
            break;

        case KACT_BACK:

            if (ev.raw == KEY_BACKSPACE) {
                if (g_editLen > 0) g_edit[--g_editLen] = 0;
                uiMarkDirty();
            } else {
                g_editing = false;
                snprintf(g_status, sizeof(g_status), "cancelled");
                uiMarkDirty();
            }
            break;

        case KACT_SELECT:

            if (ev.raw == KEY_ENTER) {
                g_editing = false;
                if (g_editName) commitName();
                else            commitItem();
                uiMarkDirty();
            }
            break;

        default:
            break;
    }
}

void checklistHandleKey(const KeyEvent& ev) {
    if (ev.action == KACT_NONE) return;

    if (g_confirm) {
        if (ev.action == KACT_SELECT)    { g_confirm = false; deleteSelected(); uiMarkDirty(); }
        else if (ev.action == KACT_BACK) { g_confirm = false; uiMarkDirty(); }
        return;
    }

    if (g_editing) { editKey(ev); return; }

    if (!g_m || !g_sdOk) {
        if (ev.action == KACT_BACK) g_exit = true;
        return;
    }

    switch (ev.action) {
        case KACT_UP:
            g_sel--;
            if (g_sel < 0) g_sel = rowCount() - 1;
            clampTop();
            uiMarkDirty();
            break;

        case KACT_DOWN:
            g_sel++;
            if (g_sel >= rowCount()) g_sel = 0;
            clampTop();
            uiMarkDirty();
            break;

        case KACT_SELECT:

            if (g_scr == CSCR_ITEMS && g_sel == clearRow()) {

                clearChecks();
                uiMarkDirty();
            } else if (ev.raw == KEY_ENTER) {
                if (g_sel == 0) beginEdit(g_scr == CSCR_LISTS, true);
            } else if (g_scr == CSCR_LISTS) {
                if (g_sel == 0) {
                    beginEdit(true, true);
                } else {
                    g_curList = g_sel - 1;
                    g_scr = CSCR_ITEMS;
                    g_sel = 0;
                    g_top = 0;
                    g_status[0] = 0;
                    uiMarkDirty();
                }
            } else {
                if (g_sel == 0) beginEdit(false, true);
                else            toggleItem(g_sel - 1);
                uiMarkDirty();
            }
            break;

        case KACT_DELETE:

            if (g_sel != 0 && !(g_scr == CSCR_ITEMS && g_sel == clearRow())) {
                g_confirm = true;
                uiMarkDirty();
            }
            break;

        case KACT_BACK:
            if (g_scr == CSCR_ITEMS) {
                g_scr = CSCR_LISTS;
                g_curList = -1;
                g_sel = 0;
                g_top = 0;
                g_status[0] = 0;
                uiMarkDirty();
            } else {
                g_exit = true;
            }
            break;

        case KACT_CHAR:

            beginEdit(g_scr == CSCR_LISTS, false);
            if (g_editing) {
                g_edit[g_editLen++] = ev.ch;
                g_edit[g_editLen]   = 0;
                uiMarkDirty();
            }
            break;

        default:
            break;
    }
}

const char* checklistHints() {
    if (g_confirm) return "RIGHT yes     LEFT no";
    if (g_editing) return "ENTER save   ESC cancel   BACKSPACE erase";
    if (g_scr == CSCR_ITEMS)
        return "UP/DOWN move   RIGHT check   SHIFT+DEL delete   LEFT back";
    return "UP/DOWN move   RIGHT open   SHIFT+DEL delete   LEFT back";
}

void checklistEnter() {
    if (!ensureModel()) { uiMarkDirty(); return; }

    loadAll();

    g_scr      = CSCR_LISTS;
    g_sel      = 0;
    g_top      = 0;
    g_curList  = -1;
    g_confirm  = false;
    g_editing  = false;
    g_editLen  = 0;
    g_edit[0]  = 0;
    g_exit     = false;

    clampTop();
    uiMarkDirty();
}

bool checklistConsumeExit() {
    if (!g_exit) return false;
    g_exit = false;
    return true;
}

bool checklistSaving() { return g_saving; }

bool checklistEditing() { return g_editing; }


