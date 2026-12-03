#include "calendar.h"
#include "data.h"
#include "gfx.h"
#include "ui.h"
#include "config.h"

static int  g_sel  = 0;
static int  g_top  = 0;
static bool g_exit = false;

static const int kRowH      = 56;
static const int kPadX      = 22;
static const int kTitleMax  = 96;

static int listFirstY() { return CONTENT_Y + 48; }
static int listRows()   { return (SCREEN_H - BAR_BOTTOM_H - listFirstY()) / kRowH; }

static void clampTop() {
    const int count = dataAgendaCount();
    const int rows  = listRows();

    if (g_sel < 0) g_sel = 0;
    if (g_sel >= count) g_sel = count - 1;
    if (g_sel < 0) g_sel = 0;

    if (g_sel < g_top) g_top = g_sel;
    if (g_sel >= g_top + rows) g_top = g_sel - rows + 1;
    if (g_top < 0) g_top = 0;

    const int last = count - rows;
    if (g_top > last) g_top = (last > 0) ? last : 0;
}

void calendarEnter() {
    g_sel  = 0;
    g_top  = 0;
    g_exit = false;
    clampTop();
}

void calendarRender() {
    const int count = dataAgendaCount();

    clampTop();

    gfxText(kPadX, CONTENT_Y + 12, "CALENDAR", FS_MENU_TITLE, BLACK);

    char right[32];

    if (count > 0 && dataLoading())
        snprintf(right, sizeof(right), "%s", dataStatusText());
    else
        snprintf(right, sizeof(right), "%d task%s", count, (count == 1) ? "" : "s");
    gfxTextRight(SCREEN_W - kPadX, CONTENT_Y + 12, right, FS_MENU_TITLE, BLACK);

    if (count == 0) {

        const char* msg = !dataTodoistConfigured() ? "no /todoist.txt on the card"
                        : dataTasksFetched()     ? "nothing ahead"
                                                 : "fetching tasks";
        gfxTextCenter(SCREEN_W / 2, CONTENT_Y + 150, msg, FS_BODY, BLACK);
        return;
    }

    const int firstY = listFirstY();
    const int rows   = listRows();

    const int dayW = gfxTextW("30 Sep", FS_SECTION, false) + 20;

    for (int i = 0; i < rows; i++) {
        const int idx = g_top + i;
        if (idx >= count) break;

        const TaskItem& t = dataAgenda(idx);
        const int  y0  = firstY + i * kRowH;
        const int  y1  = y0 + kRowH - 6;
        const bool sel = (idx == g_sel);

        if (sel) gfxFillRect(10, y0, SCREEN_W - 14, y1, BLACK);
        const uint16_t fg = sel ? WHITE : BLACK;

        char title[kTitleMax];
        snprintf(title, sizeof(title), "%s", t.title.c_str());
        gfxTextFit(title, sizeof(title), SCREEN_W - 46 - dayW, FS_MENU, sel);
        gfxText(kPadX, y0 + 6, title, FS_MENU, fg, sel);

        char when[32];
        if (t.timeLabel.length())
            snprintf(when, sizeof(when), "%s %s", t.day, t.timeLabel.c_str());
        else
            snprintf(when, sizeof(when), "%s", t.day);
        gfxTextRight(SCREEN_W - kPadX, y0 + 12, when, FS_SECTION, fg);
    }

    for (int i = 1; i < rows; i++) {
        const int idx = g_top + i;
        if (idx >= count) break;
        if (dataAgenda(idx).dateNum == dataAgenda(idx - 1).dateNum) continue;
        const int yRule = firstY + i * kRowH - 3;
        gfxFillRect(10, yRule, SCREEN_W - 14, yRule + 1, BLACK);
    }

    if (count > rows) {
        const int ty0 = firstY;
        const int ty1 = firstY + rows * kRowH - 8;
        gfxVLine(SCREEN_W - 6, ty0, ty1, BLACK);
        int th = (ty1 - ty0) * rows / count;
        if (th < 12) th = 12;
        const int to = ty0 + (ty1 - ty0 - th) * g_top / (count - rows);
        gfxFillRect(SCREEN_W - 8, to, SCREEN_W - 4, to + th, BLACK);
    }
}

void calendarHandleKey(const KeyEvent& ev) {
    const int count = dataAgendaCount();

    switch (ev.action) {

        case KACT_UP:
            if (count > 0) {
                g_sel--;
                if (g_sel < 0) g_sel = count - 1;
                clampTop();
                uiMarkDirty();
            }
            break;

        case KACT_DOWN:
            if (count > 0) {
                g_sel++;
                if (g_sel >= count) g_sel = 0;
                clampTop();
                uiMarkDirty();
            }
            break;

        case KACT_SELECT:

            dataRequestRefresh();
            uiMarkDirty();
            break;

        case KACT_BACK:
            g_exit = true;
            break;

        default:
            break;
    }
}

const char* calendarHints() { return "UP/DOWN move   RIGHT refresh   LEFT back"; }

bool calendarConsumeExit() {
    const bool e = g_exit;
    g_exit = false;
    return e;
}
