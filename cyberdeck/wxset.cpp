#include "wxset.h"
#include "gfx.h"
#include "store.h"
#include "data.h"
#include "ui.h"
#include "ui_kit.h"

#include <string.h>
#include <stdlib.h>

enum WxZone : uint8_t { WX_LAT = 0, WX_LON, WX_SAVE, WX_COUNT };

static int  g_zone = WX_LAT;
static char g_lat[WEATHER_COORD_MAX + 1];
static char g_lon[WEATHER_COORD_MAX + 1];

static bool g_edit  = false;
static char g_editBuf[WEATHER_COORD_MAX + 2];
static int  g_editLen = 0;

static bool g_exit = false;
static char g_msg[48] = {0};

static const int kFieldX = 16, kFieldW = 464, kFieldH = 48;
static const int kLatY   = 156;
static const int kLonY   = 240;
static const int kSaveX  = 16, kSaveY = 320, kSaveW = 464, kSaveH = 40;

static char* fieldBuf(int zone) { return (zone == WX_LAT) ? g_lat : g_lon; }

void wxsetEnter() {
    g_zone    = WX_LAT;
    g_edit    = false;
    g_exit    = false;
    g_msg[0]  = 0;

    snprintf(g_lat, sizeof(g_lat), "%s", storeGetStr(NVS_WX_LAT, DEFAULT_WEATHER_LAT).c_str());
    snprintf(g_lon, sizeof(g_lon), "%s", storeGetStr(NVS_WX_LON, DEFAULT_WEATHER_LON).c_str());

    uiMarkDirty();
}

bool wxsetConsumeExit() {
    if (!g_exit) return false;
    g_exit = false;
    return true;
}

const char* wxsetHints() {
    static char buf[128];
    const char* keys = g_edit ? "number   BACKSPACE erase   ENTER ok   ESC cancel"
                              : "UP/DOWN move   ENTER edit   LEFT back";
    if (g_msg[0]) snprintf(buf, sizeof(buf), "%s   %s", g_msg, keys);
    else          snprintf(buf, sizeof(buf), "%s", keys);
    return buf;
}

static bool coordOk(const char* s, double lim, double* out) {
    if (!s || !s[0]) return false;
    char* end = nullptr;
    const double v = strtod(s, &end);
    if (!end || *end != 0) return false;
    if (!(v >= -lim && v <= lim)) return false;
    *out = v;
    return true;
}

static void coordFormat(double v, char* out, size_t n) {
    snprintf(out, n, "%.6f", v);
    char* dot = strchr(out, '.');
    if (dot) {
        char* p = out + strlen(out) - 1;
        while (p > dot && *p == '0') *p-- = 0;
        if (p == dot) *p = 0;
    }

    if (strcmp(out, "-0") == 0) snprintf(out, n, "0");
}

static void beginEdit() {
    g_edit = true;
    snprintf(g_editBuf, sizeof(g_editBuf), "%s", fieldBuf(g_zone));
    g_editLen = (int)strlen(g_editBuf);
    g_msg[0]  = 0;
    uiMarkDirty();
}

static char coordChar(char c) {
    if (c >= '0' && c <= '9') return c;
    if (c == '.' || c == ',') return '.';

    if (c == '-' || c == '_') return '-';
    return 0;
}

static void editAppend(char raw) {
    const char c = coordChar(raw);
    if (!c) return;

    if (c == '-' && g_editLen != 0) return;

    if (c == '.' && strchr(g_editBuf, '.')) return;

    if (g_editLen >= WEATHER_COORD_MAX) {
        snprintf(g_msg, sizeof(g_msg), "limit %d characters", WEATHER_COORD_MAX);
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

static bool editCommit() {
    const bool   isLat = (g_zone == WX_LAT);
    const double lim   = isLat ? 90.0 : 180.0;

    double v = 0;
    if (!coordOk(g_editBuf, lim, &v)) {
        snprintf(g_msg, sizeof(g_msg), isLat ? "latitude: -90..90" : "longitude: -180..180");
        uiMarkDirty();
        return false;
    }

    coordFormat(v, fieldBuf(g_zone), WEATHER_COORD_MAX + 1);
    g_edit   = false;
    g_msg[0] = 0;
    uiMarkDirty();
    return true;
}

static void apply() {
    double lat = 0, lon = 0;
    if (!coordOk(g_lat, 90.0, &lat)) {
        snprintf(g_msg, sizeof(g_msg), "latitude: -90..90");
        g_zone = WX_LAT;
        uiMarkDirty();
        return;
    }
    if (!coordOk(g_lon, 180.0, &lon)) {
        snprintf(g_msg, sizeof(g_msg), "longitude: -180..180");
        g_zone = WX_LON;
        uiMarkDirty();
        return;
    }
    coordFormat(lat, g_lat, sizeof(g_lat));
    coordFormat(lon, g_lon, sizeof(g_lon));

    storePutStr(NVS_WX_LAT, g_lat);
    storePutStr(NVS_WX_LON, g_lon);

    dataRequestRefresh();

    snprintf(g_msg, sizeof(g_msg), "saved, fetching...");
    uiMarkDirty();
}

static void drawField(int zone, int y, const char* label) {
    gfxText(20, y - 24, label, FS_BAR, BLACK);

    const bool focus = (g_zone == zone);
    uiRoundRect(kFieldX, y, kFieldW, kFieldH, 8,
                focus ? UI_FILL_BLACK : UI_FILL_NONE, BLACK, UI_STROKE_2);

    char v[WEATHER_COORD_MAX + 8];
    if (g_edit && g_zone == zone) snprintf(v, sizeof(v), "%s_", g_editBuf);
    else                          snprintf(v, sizeof(v), "%s", fieldBuf(zone));
    gfxText(36, y + 12, v, FS_TASK, focus ? WHITE : BLACK);
}

void wxsetRender() {
    gfxText(16, 52, "Weather", FS_TODAY, BLACK);
    gfxText(20, 100, "Sent to Open-Meteo with each forecast.", FS_BAR, BLACK);

    drawField(WX_LAT, kLatY, "Latitude");
    drawField(WX_LON, kLonY, "Longitude");

    {
        const bool focus = (g_zone == WX_SAVE);
        uiRoundRect(kSaveX, kSaveY, kSaveW, kSaveH, 8,
                    focus ? UI_FILL_BLACK : UI_FILL_GRAY_MED, BLACK, UI_STROKE_2);
        gfxTextCenter(248, kSaveY + 6, "Save and refresh", FS_BODY,
                      focus ? WHITE : BLACK);
    }
}

void wxsetHandleKey(const KeyEvent& ev) {
    if (ev.action == KACT_NONE) return;

    if (g_edit) {
        if (ev.action == KACT_CHAR) { editAppend(ev.ch); return; }

        if (ev.action == KACT_BACK) {
            if (ev.raw == KEY_BACKSPACE) editBackspace();
            else { g_edit = false; g_msg[0] = 0; uiMarkDirty(); }
            return;
        }

        if (ev.action == KACT_SELECT) {

            if (ev.raw == KEY_ENTER && editCommit())
                g_zone = (g_zone == WX_LAT) ? WX_LON : WX_SAVE;
            return;
        }
        return;
    }

    switch (ev.action) {
        case KACT_UP:     g_zone = (g_zone + WX_COUNT - 1) % WX_COUNT; uiMarkDirty(); break;
        case KACT_DOWN:   g_zone = (g_zone + 1) % WX_COUNT;            uiMarkDirty(); break;
        case KACT_SAVE:   apply(); break;
        case KACT_BACK:   g_exit = true; break;
        case KACT_SELECT:
            if (g_zone == WX_SAVE) apply();
            else                   beginEdit();
            break;
        default: break;
    }
}

