#include "wset.h"
#include "gfx.h"
#include "net.h"
#include "store.h"
#include "ui.h"
#include "ui_kit.h"

#include <string.h>

static const uint8_t IC_CHECKMARK_BITS[72] PROGMEM = {
    0x00, 0x00, 0x00,
    0x00, 0xFF, 0x00,
    0x03, 0xFF, 0xC0,
    0x0F, 0xFF, 0xF0,
    0x1F, 0xFF, 0xF8,
    0x1F, 0xFF, 0xF8,
    0x3F, 0xFF, 0xFC,
    0x3F, 0xFF, 0xBC,
    0x7F, 0xFF, 0x1E,
    0x7F, 0xFE, 0x3E,
    0x7F, 0xFC, 0x7E,
    0x7D, 0xF8, 0xFE,
    0x78, 0xF1, 0xFE,
    0x78, 0x63, 0xFE,
    0x7C, 0x07, 0xFE,
    0x7E, 0x0F, 0xFE,
    0x3F, 0x1F, 0xFE,
    0x3F, 0xBF, 0xFC,
    0x1F, 0xFF, 0xF8,
    0x1F, 0xFF, 0xF8,
    0x0F, 0xFF, 0xF0,
    0x03, 0xFF, 0xC0,
    0x00, 0xFF, 0x80,
    0x00, 0x00, 0x00,
};

static const uint8_t IC_FREE_BITS[72] PROGMEM = {
    0x00, 0x3C, 0x00,
    0x00, 0x7E, 0x00,
    0x00, 0xFF, 0x00,
    0x0F, 0xFF, 0xF0,
    0x1F, 0xFF, 0xF8,
    0x1F, 0xFF, 0xF8,
    0x1F, 0xFF, 0xFC,
    0x1F, 0xFF, 0xFC,
    0x3F, 0xFF, 0xFC,
    0x7F, 0xFF, 0xFE,
    0xF8, 0x18, 0x8F,
    0xFB, 0x6B, 0xBF,
    0xF9, 0x19, 0x9F,
    0xFB, 0x4B, 0xBF,
    0x7B, 0x68, 0x8E,
    0x3F, 0xFF, 0xFC,
    0x1F, 0xFF, 0xFC,
    0x1F, 0xFF, 0xFC,
    0x1F, 0xFF, 0xF8,
    0x1F, 0xFF, 0xF8,
    0x0F, 0xFF, 0xF0,
    0x03, 0xFF, 0xC0,
    0x00, 0x7E, 0x00,
    0x00, 0x3C, 0x00,
};

static const uint8_t IC_SHIELD_BITS[72] PROGMEM = {
    0x00, 0x00, 0x00,
    0x00, 0x3C, 0x00,
    0x01, 0xFF, 0x80,
    0x3F, 0xFF, 0xFC,
    0x3F, 0xFF, 0xFC,
    0x3F, 0xFF, 0xFC,
    0x3F, 0xFF, 0xFC,
    0x3F, 0xFF, 0xFC,
    0x3F, 0xFF, 0xFC,
    0x3F, 0xC3, 0xFC,
    0x3F, 0xC3, 0xFC,
    0x3F, 0xC3, 0xFC,
    0x3F, 0xE3, 0xFC,
    0x3F, 0xC3, 0xFC,
    0x1F, 0xC3, 0xF8,
    0x1F, 0xC3, 0xF8,
    0x1F, 0xFF, 0xF8,
    0x0F, 0xFF, 0xF0,
    0x07, 0xFF, 0xE0,
    0x07, 0xFF, 0xE0,
    0x03, 0xFF, 0xC0,
    0x00, 0xFF, 0x00,
    0x00, 0x7E, 0x00,
    0x00, 0x00, 0x00,
};

static const UiIcon IC_CHECK  = { 24, 24, 3, IC_CHECKMARK_BITS };
static const UiIcon IC_OPEN   = { 24, 24, 3, IC_FREE_BITS };
static const UiIcon IC_LOCKED = { 24, 24, 3, IC_SHIELD_BITS };

enum WZone : uint8_t { WZ_TOGGLE = 0, WZ_SCAN, WZ_LIST, WZ_PASS, WZ_SAVE, WZ_COUNT };

static int  g_zone = WZ_TOGGLE;
static int  g_sel  = 0;
static int  g_top  = 0;
static bool g_touched = false;

static char g_ssid[WIFI_SSID_MAX];
static char g_saved[WIFI_SSID_MAX];
static char g_pass[WIFI_PANEL_MAX + 1];

static char g_passFor[WIFI_SSID_MAX];

static bool g_edit  = false;
static char g_editBuf[WIFI_PANEL_MAX + 2];
static int  g_editLen = 0;

static bool g_exit = false;
static char g_msg[48] = {0};

static uint32_t g_selGen  = 0;
static uint32_t g_pollGen = 0;
static bool     g_pollBusy = false;

static const int kListX0 = 16, kListY0 = 96, kListW = 464, kListH = 240;
static const int kRowH   = 38;
static const int kRowBar = 34;
static const int kRows   = 6;
static const int kRowY0  = kListY0 + 4;

static const int kPassX = 96, kPassY = 344, kPassW = 384, kPassH = 48;
static const int kSaveY = 400, kSaveH = 40;

void wsetEnter() {
    g_zone    = WZ_TOGGLE;
    g_edit    = false;
    g_exit    = false;
    g_touched = false;
    g_msg[0]  = 0;
    g_sel     = 0;
    g_top     = 0;

    snprintf(g_saved, sizeof(g_saved), "%s", storeGetStr("ssid", DEFAULT_WIFI_SSID).c_str());
    snprintf(g_ssid,  sizeof(g_ssid),  "%s", g_saved);
    snprintf(g_pass,  sizeof(g_pass),  "%s", storeGetStr("pass", DEFAULT_WIFI_PASS).c_str());
    snprintf(g_passFor, sizeof(g_passFor), "%s", g_saved);

    g_selGen   = 0xFFFFFFFFu;
    g_pollGen  = netScanGen();
    g_pollBusy = netScanBusy();

    uiMarkDirty();
}

bool wsetConsumeExit() {
    if (!g_exit) return false;
    g_exit = false;
    return true;
}

bool wsetConsumeDirty() {
    const uint32_t gen  = netScanGen();
    const bool     busy = netScanBusy();
    if (gen == g_pollGen && busy == g_pollBusy) return false;
    g_pollGen  = gen;
    g_pollBusy = busy;
    return true;
}

const char* wsetHints() {
    static char buf[128];
    const char* keys = g_edit ? "type   BACKSPACE erase   ENTER ok   ESC cancel"
                              : "UP/DOWN move   ENTER choose   LEFT back";
    if (g_msg[0]) snprintf(buf, sizeof(buf), "%s   %s", g_msg, keys);
    else          snprintf(buf, sizeof(buf), "%s", keys);
    return buf;
}

static void beginEdit() {
    g_edit = true;
    snprintf(g_editBuf, sizeof(g_editBuf), "%s", g_pass);
    g_editLen = (int)strlen(g_editBuf);
    g_msg[0]  = 0;
    uiMarkDirty();
}

static void editCommit() {
    snprintf(g_pass, sizeof(g_pass), "%s", g_editBuf);
    snprintf(g_passFor, sizeof(g_passFor), "%s", g_ssid);
    g_edit = false;
    uiMarkDirty();
}

static void editAppend(char c) {
    if (g_editLen >= WIFI_PANEL_MAX) {
        snprintf(g_msg, sizeof(g_msg), "limit %d characters", WIFI_PANEL_MAX);
        uiMarkDirty();
        return;
    }
    g_editBuf[g_editLen++] = c;
    g_editBuf[g_editLen]   = 0;
    uiMarkDirty();
}

static void editBackspace() {
    if (g_editLen == 0) return;
    g_editBuf[--g_editLen] = 0;
    uiMarkDirty();
}

static void apply() {
    if (!netWifiEnabled()) {

        snprintf(g_msg, sizeof(g_msg), "Wi-Fi is off");
        uiMarkDirty();
        return;
    }
    if (g_ssid[0] == 0) {
        snprintf(g_msg, sizeof(g_msg), "pick a network first");
        g_zone = WZ_LIST;
        uiMarkDirty();
        return;
    }

    storePutStr("ssid", g_ssid);
    storePutStr("pass", g_pass);
    snprintf(g_saved, sizeof(g_saved), "%s", g_ssid);
    snprintf(g_passFor, sizeof(g_passFor), "%s", g_ssid);
    netReconnect();

    snprintf(g_msg, sizeof(g_msg), "saved, connecting...");
    uiMarkDirty();
}

static const char* stateWord() {
    if (!netWifiEnabled()) return "off";
    if (netScanBusy())     return "scanning";
    switch (netState()) {
        case NET_ONLINE:     return "online";
        case NET_CONNECTING: return "linking";
        case NET_FAILED:     return "failed";
        default:             return "idle";
    }
}

static void drawState() {
    char why[NET_FAIL_SHORT_MAX];
    netFailReason(why, sizeof(why));

    if (netWifiEnabled() && netState() == NET_FAILED && why[0]) {
        gfxText(176, 50, "failed", FS_BAR, BLACK);
        gfxText(176, 70, why,      FS_BAR, BLACK);
        return;
    }
    gfxText(176, 60, stateWord(), FS_BAR, BLACK);
}

static void focusRing(int x, int y, int w, int h) {
    uiRoundRect(x - 4, y - 4, w + 8, h + 8, 10, UI_FILL_NONE, BLACK, UI_STROKE_2);
}

static void drawBars(int x, int bottom, int rssi, uint16_t color) {
    static const int kH[4] = {6, 10, 14, 18};
    const int lvl = (rssi > -55) ? 4 : (rssi > -67) ? 3 : (rssi > -78) ? 2 : 1;
    for (int i = 0; i < 4; i++) {
        const int bx = x + i * 7;
        if (i < lvl) gfxFillRect(bx, bottom - kH[i], bx + 4, bottom, color);
        else         gfxRect(bx, bottom - kH[i], bx + 4, bottom, color);
    }
}

static void drawRow(int idx, int y0, bool sel, const char* cur) {
    char ssid[WIFI_SSID_MAX + 4];
    int  rssi = 0;
    bool open = true;
    if (!netScanGet(idx, ssid, sizeof(ssid), &rssi, &open)) return;

    const uint16_t fg = sel ? WHITE : BLACK;
    if (sel) gfxFillRect(24, y0, 472, y0 + kRowBar, BLACK);

    if (cur[0] && strcmp(ssid, cur) == 0) uiIcon(IC_CHECK, 26, y0 + 5, fg);

    gfxTextFit(ssid, sizeof(ssid), 336, FS_TASK, sel);
    gfxText(56, y0 + 6, ssid, FS_TASK, fg, sel);

    uiIcon(open ? IC_OPEN : IC_LOCKED, 400, y0 + 5, fg);
    drawBars(434, y0 + 26, rssi, fg);
}

static void clampTop(int cnt) {
    if (g_sel < 0) g_sel = 0;
    if (g_sel >= cnt) g_sel = cnt - 1;
    if (g_sel < 0) g_sel = 0;
    if (g_sel < g_top) g_top = g_sel;
    if (g_sel >= g_top + kRows) g_top = g_sel - kRows + 1;
    if (g_top < 0) g_top = 0;
    if (g_top > cnt - kRows) g_top = (cnt > kRows) ? cnt - kRows : 0;
}

static void followScan() {
    const uint32_t gen = netScanGen();
    if (gen == g_selGen) return;
    g_selGen = gen;
    if (g_touched || g_saved[0] == 0) return;

    const int cnt = netScanCount();
    for (int i = 0; i < cnt; i++) {
        char s[WIFI_SSID_MAX];
        int  r = 0;
        bool o = false;
        if (!netScanGet(i, s, sizeof(s), &r, &o)) break;
        if (strcmp(s, g_saved) == 0) { g_sel = i; return; }
    }
}

void wsetRender() {
    const bool on   = netWifiEnabled();
    const bool busy = netScanBusy();
    const int  cnt  = netScanCount();

    followScan();
    clampTop(cnt);

    gfxText(16, 56, "Wi-Fi", FS_TODAY, BLACK);
    if (g_zone == WZ_TOGGLE) focusRing(112, 52, uiToggleW(34), 34);
    uiToggle(112, 52, 34, on, BLACK);
    drawState();

    {
        const bool live  = on;
        const bool focus = (g_zone == WZ_SCAN);
        uiRoundRect(296, 48, 184, 40, 8,
                    focus ? UI_FILL_BLACK : (live ? UI_FILL_GRAY_MED : UI_FILL_NONE),
                    BLACK, live ? UI_STROKE_2 : UI_STROKE_1);
        gfxTextCenter(388, 54, "Scan", FS_BODY, focus ? WHITE : BLACK);
    }

    if (g_zone == WZ_LIST) focusRing(kListX0, kListY0, kListW, kListH);
    uiRoundRect(kListX0, kListY0, kListW, kListH, 8, UI_FILL_NONE, BLACK, UI_STROKE_2);

    if (!on || cnt == 0) {

        const char* m = !on      ? "Wi-Fi is off"
                      : busy     ? "Scanning..."
                      : netScanFailed() ? "Scan failed"
                      : (netScanGen() == 0) ? "Press Scan to search"
                      : "No networks found";
        gfxTextCenter(248, 202, m, FS_BODY, BLACK);
    } else {
        char cur[WIFI_SSID_MAX];
        snprintf(cur, sizeof(cur), "%s", netSSID().c_str());
        for (int i = 0; i < kRows; i++) {
            const int idx = g_top + i;
            if (idx >= cnt) break;
            drawRow(idx, kRowY0 + i * kRowH, idx == g_sel, cur);
        }
        if (cnt > kRows) {

            const int ty0 = kRowY0 + 2;
            const int ty1 = kRowY0 + kRows * kRowH - 6;
            gfxVLine(470, ty0, ty1, BLACK);
            int th = (ty1 - ty0) * kRows / cnt;
            if (th < 12) th = 12;
            const int to = ty0 + (ty1 - ty0 - th) * g_top / (cnt - kRows);
            gfxFillRect(468, to, 471, to + th, BLACK);
        }
    }

    gfxText(20, 362, "Password", FS_BAR, BLACK);
    {

        const bool focus = (g_zone == WZ_PASS);
        uiRoundRect(kPassX, kPassY, kPassW, kPassH, 8,
                    focus ? UI_FILL_BLACK : UI_FILL_NONE, BLACK, UI_STROKE_2);

        char v[WIFI_PANEL_MAX + 8];
        if (g_edit) {

            snprintf(v, sizeof(v), "%s_", g_editBuf);
        } else {
            const size_t n = strlen(g_pass);
            if (n == 0) { snprintf(v, sizeof(v), "(not set)"); }
            else { memset(v, '*', n); v[n] = 0; }
        }
        gfxTextFit(v, sizeof(v), kPassX + kPassW - 10 - 110, FS_TASK, false);
        gfxText(110, 357, v, FS_TASK, focus ? WHITE : BLACK);
    }

    {
        const bool focus = (g_zone == WZ_SAVE);
        uiRoundRect(96, kSaveY, 384, kSaveH, 8,
                    focus ? UI_FILL_BLACK : UI_FILL_GRAY_MED, BLACK, UI_STROKE_2);
        gfxTextCenter(288, 406, "Save and connect", FS_BODY, focus ? WHITE : BLACK);
    }
}

static bool zoneLive(int z) {
    if (z == WZ_SCAN) return netWifiEnabled();
    return true;
}

static int zoneStep(int z, int dir) {
    for (int k = 0; k < WZ_COUNT; k++) {
        z = (z + dir + WZ_COUNT) % WZ_COUNT;
        if (zoneLive(z)) return z;
    }
    return z;
}

static void moveZone(int dir) {
    if (g_zone == WZ_LIST) {

        const int cnt = netScanCount();
        if (dir < 0 && g_sel > 0)       { g_sel--; g_touched = true; uiMarkDirty(); return; }
        if (dir > 0 && g_sel + 1 < cnt) { g_sel++; g_touched = true; uiMarkDirty(); return; }
    }
    g_zone = zoneStep(g_zone, dir);
    uiMarkDirty();
}

static void scanPress() {

    if (!netWifiEnabled()) return;
    netScanRequest();
    snprintf(g_msg, sizeof(g_msg), "scanning...");
    uiMarkDirty();
}

static void pickRow() {
    char s[WIFI_SSID_MAX];
    int  rssi = 0;
    bool open = true;
    if (!netScanGet(g_sel, s, sizeof(s), &rssi, &open)) return;

    snprintf(g_ssid, sizeof(g_ssid), "%s", s);
    g_touched = true;

    if (strcmp(g_passFor, g_ssid) != 0) {
        g_pass[0] = 0;
        snprintf(g_passFor, sizeof(g_passFor), "%s", g_ssid);
    }

    g_msg[0] = 0;
    g_zone = open ? WZ_SAVE : WZ_PASS;
    uiMarkDirty();
}

static void activate() {
    switch (g_zone) {
        case WZ_TOGGLE: {
            const bool on = !netWifiEnabled();
            netWifiEnable(on);
            snprintf(g_msg, sizeof(g_msg), on ? "Wi-Fi on" : "Wi-Fi off");

            if (!zoneLive(g_zone)) g_zone = WZ_TOGGLE;
            uiMarkDirty();
            break;
        }
        case WZ_SCAN: scanPress(); break;
        case WZ_LIST: pickRow();   break;
        case WZ_PASS: beginEdit(); break;
        case WZ_SAVE: apply();     break;
        default: break;
    }
}

void wsetHandleKey(const KeyEvent& ev) {
    if (ev.action == KACT_NONE) return;

    if (g_edit) {
        if (ev.action == KACT_CHAR) { editAppend(ev.ch); return; }

        if (ev.action == KACT_BACK) {
            if (ev.raw == KEY_BACKSPACE) editBackspace();
            else { g_edit = false; g_msg[0] = 0; uiMarkDirty(); }
            return;
        }

        if (ev.action == KACT_SELECT) {
            if (ev.raw == KEY_ENTER) { editCommit(); g_zone = WZ_SAVE; }
            return;
        }
        return;
    }

    switch (ev.action) {
        case KACT_UP:     moveZone(-1); break;
        case KACT_DOWN:   moveZone(+1); break;
        case KACT_BACK:   g_exit = true; break;
        case KACT_SELECT: activate();    break;
        default: break;
    }
}

