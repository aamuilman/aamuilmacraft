#include "notes.h"
#include "gfx.h"
#include "hw.h"
#include "net.h"
#include "ui.h"

#include <SD_MMC.h>
#include <esp_heap_caps.h>
#include <string.h>

static char*    g_buf    = nullptr;
static size_t   g_len    = 0;
static bool     g_dirty  = false;
static bool     g_exit   = false;
static bool     g_deleted = false;
static bool     g_sdOk   = false;
static bool     g_saving = false;
static uint32_t g_saveAt = 0;
static int      g_scroll = 0;
static const char* g_status = "";
static char     g_path[80];
static char     g_when[20];
static bool     g_confirm = false;

struct NoteEntry {
    char file[NOTE_NAME_MAX];
    char stamp[NOTE_NAME_MAX];
    char title[NOTE_TITLE_MAX];
    char when[20];
    bool timed;
};
static NoteEntry* g_list  = nullptr;
static int        g_count = 0;
static int        g_sel   = 0;
static int        g_top   = 0;
static int        g_open  = -1;
static bool       g_listExit = false;
static char       g_listMsg[32];
static char       g_titleBuf[256];

static const int kPadX    = 16;
static const int kNoteTop = CONTENT_Y + 46;

static int lineH()  { return gfxTextH(FS_NOTE, false) + 3; }
static int cols()   { return (SCREEN_W - 2 * kPadX) / gfxTextW("M", FS_NOTE, false); }
static int visRows() { return (SCREEN_H - BAR_BOTTOM_H - kNoteTop) / lineH(); }

static const int kRowH = 56;
static int listFirstY() { return CONTENT_Y + 48; }
static int listRows()   { return (SCREEN_H - BAR_BOTTOM_H - listFirstY()) / kRowH; }

#define NOTE_MAX_LINES   64
#define NOTE_SCROLL_MAX  (NOTE_MAX_LINES - 16)

struct NoteLine { uint16_t off; uint8_t len; };

static bool ensureBuffer() {
    if (g_buf) return true;

    g_buf = (char*)heap_caps_malloc(NOTES_MAX_BYTES + 2,
                                    MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g_buf) {
        g_buf = (char*)heap_caps_malloc(NOTES_MAX_BYTES + 2,
                                        MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    if (!g_buf) { g_status = "no memory"; return false; }
    g_buf[0] = 0;
    return true;
}

static bool existsInDir(const char* name) {
    char full[96];
    snprintf(full, sizeof(full), "%s/%s", NOTES_DIR, name);
    return SD_MMC.exists(full);
}

static bool hasTxtExt(const char* name) {
    const char* dot = strrchr(name, '.');
    if (!dot) return false;
    return (dot[1] == 't' || dot[1] == 'T') && (dot[2] == 'x' || dot[2] == 'X') &&
           (dot[3] == 't' || dot[3] == 'T') && dot[4] == 0;
}

static void ensureDir() {
    if (!g_sdOk || SD_MMC.exists(NOTES_DIR)) return;

    if (!SD_MMC.mkdir(NOTES_DIR)) {
        return;
    }

    if (!SD_MMC.exists(NOTES_PATH)) return;

    File src = SD_MMC.open(NOTES_PATH, FILE_READ);
    if (!src) return;

    char dst[96];
    snprintf(dst, sizeof(dst), "%s/imported.txt", NOTES_DIR);
    File out = SD_MMC.open(dst, FILE_WRITE);
    if (out) {
        uint8_t chunk[256];
        size_t  n;
        while ((n = src.read(chunk, sizeof(chunk))) > 0) out.write(chunk, n);
        out.close();
    }
    src.close();
}

static void nameNewNote() {
    char stamp[24];
    netFormatStamp(stamp, sizeof(stamp));

    char name[NOTE_NAME_MAX];
    name[0] = 0;

    if (stamp[0]) {

        for (int i = 1; i < 100 && !name[0]; i++) {
            char tryName[NOTE_NAME_MAX];
            if (i == 1) snprintf(tryName, sizeof(tryName), "%s.txt", stamp);
            else        snprintf(tryName, sizeof(tryName), "%s-%d.txt", stamp, i);
            if (!existsInDir(tryName)) snprintf(name, sizeof(name), "%s", tryName);
        }
        netFormatStampLabel(stamp, g_when, sizeof(g_when));
    } else {
        for (int i = 1; i < 1000 && !name[0]; i++) {
            char tryName[NOTE_NAME_MAX];
            snprintf(tryName, sizeof(tryName), "note-%03d.txt", i);
            if (!existsInDir(tryName)) snprintf(name, sizeof(name), "%s", tryName);
        }
        g_when[0] = 0;
    }

    if (!name[0]) snprintf(name, sizeof(name), "note.txt");
    snprintf(g_path, sizeof(g_path), "%s/%s", NOTES_DIR, name);
}

static void load() {
    g_len    = 0;
    g_dirty  = false;
    g_scroll = 0;
    g_saveAt = 0;
    if (g_buf) g_buf[0] = 0;

    g_sdOk = hwSDReady();
    if (!g_sdOk)      { g_status = "no SD card"; return; }
    if (!g_path[0])   { g_status = "new note";   return; }
    if (!SD_MMC.exists(g_path)) { g_status = "gone"; return; }

    File f = SD_MMC.open(g_path, FILE_READ);
    if (!f) { g_status = "open failed"; return; }

    size_t n = f.size();
    bool   big = (n > NOTES_MAX_BYTES);
    if (big) n = NOTES_MAX_BYTES;
    g_len = f.read((uint8_t*)g_buf, n);
    f.close();
    g_buf[g_len] = 0;

    g_status = big ? "truncated" : "loaded";
}

static void save() {
    if (!g_buf || !g_dirty) return;
    if (!g_sdOk) { g_status = "no SD card"; g_dirty = false; return; }

    if (!g_path[0]) { g_dirty = false; return; }

    File f = SD_MMC.open(g_path, FILE_WRITE);
    if (!f) { g_status = "save failed"; return; }

    g_saving = true;
    size_t n = f.write((const uint8_t*)g_buf, g_len);
    f.close();
    g_saving = false;

    g_status = (n == g_len) ? "saved" : "save failed";
    g_dirty  = false;
    g_saveAt = 0;
}

static int curCol() {
    size_t i = g_len;
    while (i > 0 && g_buf[i - 1] != '\n') i--;
    return (int)(g_len - i);
}

static void touch() {
    if (!g_dirty) {
        g_dirty  = true;
        g_saveAt = millis() + NOTES_AUTOSAVE_MS;
    }

    if (!g_path[0] && g_sdOk) nameNewNote();
    g_scroll = 0;
    uiMarkDirty();
}

static void appendChar(char c) {
    if (!g_buf) return;
    if (g_len + 1 > NOTES_MAX_BYTES) { g_status = "note is full"; return; }
    g_buf[g_len++] = c;
    g_buf[g_len]   = 0;
    touch();
}

static void insertChar(char c) {
    if (!g_buf) return;

    if (curCol() >= cols()) {
        if (c == ' ') return;
        appendChar('\n');
    }
    appendChar(c);
}

static void backspace() {
    if (!g_buf || g_len == 0) return;
    g_buf[--g_len] = 0;
    touch();
}

static void enterEditor() {
    g_exit    = false;
    g_deleted = false;
    g_confirm = false;
    g_scroll  = 0;
    uiMarkDirty();
}

void notesEnterNew() {
    if (!ensureBuffer()) { uiMarkDirty(); return; }

    g_sdOk = hwSDReady();
    ensureDir();

    g_len     = 0;
    g_buf[0]  = 0;
    g_path[0] = 0;
    g_when[0] = 0;
    g_dirty   = false;
    g_saveAt  = 0;
    g_status  = g_sdOk ? "new note" : "no SD card";

    enterEditor();
}

void notesEnterExisting(int index) {
    if (!ensureBuffer()) { uiMarkDirty(); return; }
    if (index < 0 || index >= g_count) return;

    g_sdOk = hwSDReady();
    snprintf(g_path, sizeof(g_path), "%s/%s", NOTES_DIR, g_list[index].file);
    snprintf(g_when, sizeof(g_when), "%s", g_list[index].when);

    load();
    enterEditor();
}

static void exitEditor() {
    if (g_len == 0) {
        if (g_path[0] && g_sdOk) {
            SD_MMC.remove(g_path);
            g_status = "discarded";
        }
        g_dirty = false;
    } else {
        save();
    }
    g_exit = true;
}

static void deleteCurrent() {

    if (!g_path[0]) {
        if (g_buf) g_buf[0] = 0;
        g_len    = 0;
        g_dirty  = false;
        g_status = "discarded";
        g_exit   = true;
        return;
    }

    if (!g_sdOk) { g_status = "no SD card"; return; }
    if (!SD_MMC.remove(g_path)) { g_status = "delete failed"; return; }

    g_path[0] = 0;
    if (g_buf) g_buf[0] = 0;
    g_len     = 0;
    g_dirty   = false;
    g_deleted = true;
    g_status  = "deleted";
    g_exit    = true;
}

void notesTick() {
    if (!g_dirty || !g_saveAt) return;
    if ((int32_t)(millis() - g_saveAt) < 0) return;
    save();
    uiMarkDirty();
}

bool notesConsumeExit() {
    if (!g_exit) return false;
    g_exit = false;
    return true;
}

bool notesConsumeDeleted() {
    if (!g_deleted) return false;
    g_deleted = false;
    return true;
}

const char* notesHints() {
    if (g_confirm) return "RIGHT yes     LEFT no";
    return "type to write   BACKSPACE erase   TAB save   UP/DOWN scroll   LEFT exit";
}

bool notesSaving() { return g_saving; }

static int collectTail(NoteLine* out, int max) {
    NoteLine tmp[NOTE_MAX_LINES];
    int n = 0;
    size_t lineEnd = g_len;

    while (n < max) {
        size_t start = lineEnd;
        while (start > 0 && g_buf[start - 1] != '\n') start--;

        tmp[n].off = (uint16_t)start;
        tmp[n].len = (uint8_t)(lineEnd - start);
        n++;

        if (start == 0) break;
        lineEnd = start - 1;
    }

    for (int i = 0; i < n; i++) out[i] = tmp[n - 1 - i];
    return n;
}

static void drawConfirmBand(const char* msg) {
    const float fs = FS_MENU;
    const int   pad = 18;
    const int   w = gfxTextW(msg, fs, true) + 2 * pad;
    const int   h = gfxTextH(fs, true) + 2 * pad;
    const int   cx = SCREEN_W / 2;
    const int   cy = CONTENT_Y + CONTENT_H / 2;
    const int   y  = cy - h / 2;

    gfxFillRect(cx - w / 2, y, cx + w / 2, y + h, BLACK);
    gfxTextCenter(cx, y + pad, msg, fs, WHITE, true);
}

void notesRender() {
    if (!g_buf) {
        gfxTextCenter(SCREEN_W / 2, CONTENT_Y + CONTENT_H / 2 - 20,
                      "Notes unavailable", FS_GREETING, BLACK, true);
        return;
    }

    gfxText(kPadX, CONTENT_Y + 6, "NOTES", FS_SECTION, BLACK, true);

    char info[80];
    if (g_when[0]) snprintf(info, sizeof(info), "%s   %u/%d bytes   %s",
                            g_when, (unsigned)g_len, NOTES_MAX_BYTES, g_status);
    else           snprintf(info, sizeof(info), "%u/%d bytes   %s",
                            (unsigned)g_len, NOTES_MAX_BYTES, g_status);
    gfxTextRight(SCREEN_W - kPadX, CONTENT_Y + 10, info, FS_BAR, BLACK);
    gfxHLine(kPadX, SCREEN_W - kPadX, CONTENT_Y + 40, BLACK);

    if (g_len == 0) {

        gfxText(kPadX, kNoteTop, "start typing...", FS_NOTE, BLACK);
        if (g_confirm) drawConfirmBand("Discard this note?");
        return;
    }

    NoteLine lines[NOTE_MAX_LINES];
    int n   = collectTail(lines, NOTE_MAX_LINES);
    int vis = visRows();

    int first = n - vis - g_scroll;
    if (first > n - vis) first = n - vis;
    if (first < 0)       first = 0;

    const int lh  = lineH();
    const int cap = cols();
    for (int i = 0; i < vis; i++) {
        int idx = first + i;
        if (idx >= n) break;

        char tmp[96];
        int len = lines[idx].len;
        if (len > cap) len = cap;
        if (len > (int)sizeof(tmp) - 1) len = sizeof(tmp) - 1;
        memcpy(tmp, g_buf + lines[idx].off, len);
        tmp[len] = 0;

        gfxText(kPadX, kNoteTop + i * lh, tmp, FS_NOTE, BLACK);
    }

    if (g_scroll == 0) {
        int lastIdx = n - 1;
        int row     = lastIdx - first;
        if (row >= 0 && row < vis) {
            char tmp[96];
            int len = lines[lastIdx].len;
            if (len > (int)sizeof(tmp) - 1) len = sizeof(tmp) - 1;
            memcpy(tmp, g_buf + lines[lastIdx].off, len);
            tmp[len] = 0;

            int cx = kPadX + gfxTextW(tmp, FS_NOTE, false);
            gfxFillRect(cx + 1, kNoteTop + row * lh, cx + 6, kNoteTop + row * lh + lh - 6,
                        BLACK);
        }
    }

    if (g_scroll > 0) {
        gfxTextRight(SCREEN_W - kPadX, SCREEN_H - BAR_BOTTOM_H - 26,
                     "- more below -", FS_BAR, BLACK);
    }

    if (g_confirm) drawConfirmBand("Delete this note?");
}

void notesHandleKey(const KeyEvent& ev) {
    if (ev.action == KACT_NONE) return;

    if (g_confirm) {
        if (ev.action == KACT_SELECT)      { g_confirm = false; deleteCurrent(); uiMarkDirty(); }
        else if (ev.action == KACT_BACK)   { g_confirm = false; uiMarkDirty(); }
        return;
    }

    if (!g_buf) {
        if (ev.action == KACT_BACK) g_exit = true;
        return;
    }

    if (ev.action == KACT_DELETE) { g_confirm = true; uiMarkDirty(); return; }
    if (ev.action == KACT_SAVE)   { save();      uiMarkDirty(); return; }

    if (ev.action == KACT_BACK) {
        if (ev.raw == KEY_BACKSPACE) backspace();
        else exitEditor();
        return;
    }

    if (ev.action == KACT_UP) {
        if (g_scroll < NOTE_SCROLL_MAX) { g_scroll++; uiMarkDirty(); }
        return;
    }

    if (ev.action == KACT_DOWN) {
        if (g_scroll > 0) { g_scroll--; uiMarkDirty(); }
        return;
    }

    if (ev.action == KACT_SELECT) {
        if (ev.raw == KEY_ENTER) appendChar('\n');
        return;
    }

    if (ev.action == KACT_CHAR) insertChar(ev.ch);
}

static void readTitle(NoteEntry& e) {
    e.when[0] = 0;
    snprintf(e.title, sizeof(e.title), "(empty)");

    snprintf(e.stamp, sizeof(e.stamp), "%s", e.file);
    char* dot = strrchr(e.stamp, '.');
    if (dot) *dot = 0;

    netFormatStampLabel(e.stamp, e.when, sizeof(e.when));
    e.timed = (e.when[0] != 0);

    char full[96];
    snprintf(full, sizeof(full), "%s/%s", NOTES_DIR, e.file);

    File f = SD_MMC.open(full, FILE_READ);
    if (!f) return;
    size_t n = f.read((uint8_t*)g_titleBuf, sizeof(g_titleBuf) - 1);
    f.close();
    g_titleBuf[n] = 0;

    const char* p = g_titleBuf;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (!*p) break;

        const char* end = p;
        while (*end && *end != '\n' && *end != '\r') end++;

        int len = (int)(end - p);
        int cap = (int)sizeof(e.title) - 1;
        if (len > cap) len = cap;
        memcpy(e.title, p, len);
        e.title[len] = 0;
        break;
    }
}

static int noteCmpDesc(const NoteEntry& a, const NoteEntry& b) {

    if (a.timed != b.timed) return a.timed ? -1 : 1;
    if (a.timed) {
        int c = strcmp(b.stamp, a.stamp);
        if (c) return c;
    }
    return strcmp(b.file, a.file);
}

static void scanDir() {
    g_count = 0;
    g_listMsg[0] = 0;

    if (!g_sdOk) { snprintf(g_listMsg, sizeof(g_listMsg), "no SD card"); return; }

    if (!g_list) {
        g_list = (NoteEntry*)heap_caps_malloc(sizeof(NoteEntry) * NOTE_LIST_MAX,
                                              MALLOC_CAP_SPIRAM);
        if (!g_list) g_list = (NoteEntry*)malloc(sizeof(NoteEntry) * NOTE_LIST_MAX);
    }
    if (!g_list) { snprintf(g_listMsg, sizeof(g_listMsg), "no RAM for list"); return; }

    File dir = SD_MMC.open(NOTES_DIR);
    if (!dir || !dir.isDirectory()) {
        if (dir) dir.close();
        snprintf(g_listMsg, sizeof(g_listMsg), "no notes folder");
        return;
    }

    File f;
    while (g_count < NOTE_LIST_MAX && (f = dir.openNextFile())) {
        const char* nm = f.name();

        if (nm) {
            const char* slash = strrchr(nm, '/');
            if (slash) nm = slash + 1;
        }

        if (nm && nm[0] && nm[0] != '.' && !f.isDirectory() && hasTxtExt(nm)) {
            NoteEntry& e = g_list[g_count];
            snprintf(e.file, sizeof(e.file), "%s", nm);
            readTitle(e);
            g_count++;
        }
        f.close();
    }
    dir.close();

    for (int i = 1; i < g_count; i++) {
        NoteEntry k = g_list[i];
        int j = i - 1;
        while (j >= 0 && noteCmpDesc(g_list[j], k) > 0) {
            g_list[j + 1] = g_list[j];
            j--;
        }
        g_list[j + 1] = k;
    }

    if (g_count == 0) snprintf(g_listMsg, sizeof(g_listMsg), "empty");
}

static void clampTop() {
    int rows = listRows();
    if (g_sel < 0) g_sel = 0;
    if (g_sel >= g_count) g_sel = g_count - 1;
    if (g_sel < 0) g_sel = 0;
    if (g_sel < g_top) g_top = g_sel;
    if (g_sel >= g_top + rows) g_top = g_sel - rows + 1;
    if (g_top < 0) g_top = 0;
    if (g_top > g_count - rows) g_top = (g_count > rows) ? g_count - rows : 0;
}

void notesListEnter() {
    if (!ensureBuffer()) { uiMarkDirty(); return; }

    g_sdOk = hwSDReady();
    ensureDir();
    scanDir();
    clampTop();

    g_open     = -1;
    g_listExit = false;
    g_confirm  = false;
    uiMarkDirty();
}

int notesListConsumeOpen() {
    int i = g_open;
    g_open = -1;
    return i;
}

bool notesListConsumeExit() {
    if (!g_listExit) return false;
    g_listExit = false;
    return true;
}

const char* notesListHints() {
    if (g_confirm) return "RIGHT yes     LEFT no";
    return "UP/DOWN  move   RIGHT  open   SHIFT+DEL  delete   LEFT  back";
}

static void deleteSelected() {
    if (g_sel < 0 || g_sel >= g_count) return;
    if (!g_sdOk) { snprintf(g_listMsg, sizeof(g_listMsg), "no SD card"); return; }

    char full[96];
    snprintf(full, sizeof(full), "%s/%s", NOTES_DIR, g_list[g_sel].file);

    if (!SD_MMC.remove(full)) {
        snprintf(g_listMsg, sizeof(g_listMsg), "delete failed");
        return;
    }

    scanDir();
    clampTop();
    snprintf(g_listMsg, sizeof(g_listMsg), "deleted");
}

void notesListRender() {
    const int firstY = listFirstY();
    const int rows   = listRows();

    gfxText(kPadX, CONTENT_Y + 12, "NOTES", FS_MENU_TITLE, BLACK);

    char right[48];
    if (g_listMsg[0]) snprintf(right, sizeof(right), "%s", g_listMsg);
    else              snprintf(right, sizeof(right), "%d notes", g_count);
    gfxTextRight(SCREEN_W - kPadX, CONTENT_Y + 12, right, FS_MENU_TITLE, BLACK);

    if (g_count == 0) {
        gfxTextCenter(SCREEN_W / 2, CONTENT_Y + CONTENT_H / 2 - 30,
                      "no notes yet", FS_BODY, BLACK);
        gfxTextCenter(SCREEN_W / 2, CONTENT_Y + CONTENT_H / 2 + 20,
                      "APPS - Notes - New note", FS_SECTION, BLACK);
        return;
    }

    const int whenW = gfxTextW("26 Sep 14:32", FS_SECTION, false) + 16;

    for (int i = 0; i < rows; i++) {
        int idx = g_top + i;
        if (idx >= g_count) break;

        int y0 = firstY + i * kRowH;
        int y1 = y0 + kRowH - 6;
        bool sel = (idx == g_sel);

        if (sel) gfxFillRect(10, y0, SCREEN_W - 12, y1, BLACK);
        uint16_t fg = sel ? WHITE : BLACK;

        char title[NOTE_TITLE_MAX];
        snprintf(title, sizeof(title), "%s", g_list[idx].title);
        gfxTextFit(title, sizeof(title), SCREEN_W - 46 - whenW, FS_MENU, sel);
        gfxText(22, y0 + 6, title, FS_MENU, fg, sel);

        if (g_list[idx].when[0])
            gfxTextRight(SCREEN_W - 24, y0 + 12, g_list[idx].when, FS_SECTION, fg);
    }

    if (g_count > rows) {
        int ty0 = firstY;
        int ty1 = firstY + rows * kRowH - 8;
        gfxVLine(SCREEN_W - 6, ty0, ty1, BLACK);
        int th = (ty1 - ty0) * rows / g_count;
        if (th < 12) th = 12;
        int to = ty0 + (ty1 - ty0 - th) * g_top / (g_count - rows);
        gfxFillRect(SCREEN_W - 8, to, SCREEN_W - 4, to + th, BLACK);
    }

    if (g_confirm) drawConfirmBand("Delete this note?");
}

void notesListHandleKey(const KeyEvent& ev) {
    if (ev.action == KACT_NONE) return;

    if (g_confirm) {
        if (ev.action == KACT_SELECT)    { g_confirm = false; deleteSelected(); uiMarkDirty(); }
        else if (ev.action == KACT_BACK) { g_confirm = false; uiMarkDirty(); }
        return;
    }

    switch (ev.action) {
        case KACT_UP:
            if (g_count > 0) {
                g_sel--;
                if (g_sel < 0) g_sel = g_count - 1;
                clampTop();
                uiMarkDirty();
            }
            break;

        case KACT_DOWN:
            if (g_count > 0) {
                g_sel++;
                if (g_sel >= g_count) g_sel = 0;
                clampTop();
                uiMarkDirty();
            }
            break;

        case KACT_DELETE:
            if (g_count > 0) { g_confirm = true; uiMarkDirty(); }
            break;

        case KACT_SELECT:
            if (g_count > 0) g_open = g_sel;
            break;

        case KACT_BACK:
            g_listExit = true;
            break;

        default:
            break;
    }
}

