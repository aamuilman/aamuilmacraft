#include "status.h"
#include "netstat.h"
#include "data.h"
#include "gfx.h"
#include "ui.h"

static bool g_exit = false;

static int panelX()  { return DASH_X + 16; }
static int panelXR() { return DASH_XR - 16; }

void statusEnter() {
    g_exit = false;
}

bool statusConsumeExit() {
    const bool e = g_exit;
    g_exit = false;
    return e;
}

const char* statusHints() {
    return "RIGHT refresh now   LEFT back";
}

static void triesText(uint8_t n, char* buf, size_t len) {
    if (n <= 1) snprintf(buf, len, "1 try");
    else        snprintf(buf, len, "%u tries", (unsigned)n);
}

static void secsText(uint32_t ms, char* buf, size_t len) {
    if (ms < 1000UL) snprintf(buf, len, "%u ms", (unsigned)ms);
    else             snprintf(buf, len, "%u.%u s", (unsigned)(ms / 1000),
                              (unsigned)((ms % 1000) / 100));
}

static void drawRequest(NetReq id, int y) {

    const NetStat s = netStatGet(id);
    const int x  = panelX();
    const int xr = panelXR();

    gfxText(x, y, netStatLabel(id), FS_TASK, BLACK, true);

    const char* verdict = !s.tried ? "NOT YET" : (s.ok ? "OK" : "FAIL");

    gfxTextRight(xr, y, verdict, FS_TASK, BLACK, true);
    if (s.tried && !s.ok) gfxHLine(x, xr, y + gfxTextH(FS_TASK, true) + 2, BLACK);

    int dy = y + gfxTextH(FS_TASK, true) + 6;

    char line[96];
    if (!s.tried)      snprintf(line, sizeof(line), "no request yet this boot");
    else if (!s.ok)    snprintf(line, sizeof(line), "%s",
                                s.detail[0] ? s.detail : "failed, no reason recorded");
    else               snprintf(line, sizeof(line), "%s",
                                s.detail[0] ? s.detail : "ok");
    gfxTextFit(line, sizeof(line), xr - x, FS_BAR, false);
    gfxText(x, dy, line, FS_BAR, BLACK);
    dy += gfxTextH(FS_BAR, false) + 4;

    char tries[16], secs[16], ago[16];
    triesText(s.attempts, tries, sizeof(tries));
    secsText(s.ms, secs, sizeof(secs));
    netStatAgo(id, ago, sizeof(ago));

    if (s.code != 0) snprintf(line, sizeof(line), "http %d   %s   %s   %s",
                              s.code, tries, secs, ago);
    else             snprintf(line, sizeof(line), "%s   %s   %s",
                              tries, secs, ago);
    gfxTextFit(line, sizeof(line), xr - x, FS_BAR, false);
    gfxText(x, dy, line, FS_BAR, BLACK);
}

void statusRender() {
    const int x  = panelX();
    const int xr = panelXR();

    gfxText(x, CONTENT_Y + 14, "NETWORK STATUS", FS_MENU_TITLE, BLACK, true);

    {
        const char* st = dataStatusText();
        if (dataState() != DATA_READY && st && st[0]) {
            char buf[48];
            snprintf(buf, sizeof(buf), "%s ...", st);
            gfxTextRight(xr, CONTENT_Y + 20, buf, FS_BAR, BLACK);
        } else {
            gfxTextRight(xr, CONTENT_Y + 20, "auto every 15 min", FS_BAR, BLACK);
        }
    }

    gfxHLine(x, xr, CONTENT_Y + 56, BLACK);

    int y = CONTENT_Y + 64;
    for (uint8_t i = 0; i < NREQ_COUNT; i++) {
        drawRequest((NetReq)i, y);
        y += 66;
    }
}

void statusHandleKey(const KeyEvent& ev) {
    switch (ev.action) {
        case KACT_BACK:
            g_exit = true;
            break;

        case KACT_SELECT:

            dataRequestRefresh();
            uiMarkDirty();
            break;

        default:
            break;
    }
}
