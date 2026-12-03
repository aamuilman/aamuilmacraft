#include "eyes.h"
#include "gfx.h"
#include "config.h"
#include "store.h"

#include <esp_system.h>

static const int kEyeR     = 15;
static const int kIrisR    = 10;
static const int kPupilR   =  5;

static const int kEyeCY    = 19;

static const int kEyeCX[2] = {379, 421};

static_assert(kEyeCY - kEyeR >= 0,      "sclera exceeds the top of the bar");
static_assert(kEyeCY + kEyeR < BAR_TOP_H, "sclera touches the bar rule");

struct Gaze { int x, y; };

static const Gaze kGaze[EYE_GAZE_COUNT] = {
    {  0,   0 },
    {  9,  -9 },
    { -9,   9 },
    { 12,   0 },
    { -9,  -9 },
    {  0, -12 },
    {-12,   0 },
    {  0,  12 },
    {  9,   9 },
};

static const char* kGazeName[EYE_GAZE_COUNT] = {
    "straight", "at network", "at data", "at menu",
    "idle up-left", "idle up", "idle left",
    "idle down", "idle down-right"
};

static const uint32_t kIdleMinMs = 60000;
static const uint32_t kIdleMaxMs = 120000;

static const EyeGaze kIdlePool[] = {
    EYE_FORWARD, EYE_IDLE_UL, EYE_IDLE_UP, EYE_IDLE_LEFT, EYE_IDLE_DOWN, EYE_IDLE_DR
};
static const int kIdlePoolCount = (int)(sizeof(kIdlePool) / sizeof(kIdlePool[0]));

static EyeGaze  g_gaze   = EYE_FORWARD;
static int      g_offX   = 0;
static int      g_offY   = 0;
static bool     g_looked = false;
static uint32_t g_idleAt   = 0;
static uint32_t g_idleWait = 0;

static const char* kNvsEnabled = "eyes_on";
static bool g_enabled = true;

static void armIdle() {
    g_idleAt   = millis();
    g_idleWait = kIdleMinMs + (esp_random() % (kIdleMaxMs - kIdleMinMs + 1));
}

static void look(EyeGaze g) {
    g_gaze   = g;
    g_offX   = kGaze[g].x;
    g_offY   = kGaze[g].y;
    g_looked = true;
    armIdle();
}

static void idleWander() {
    int i = (int)(esp_random() % (uint32_t)kIdlePoolCount);

    if (kIdlePool[i] == g_gaze) i = (i + 1) % kIdlePoolCount;
    look(kIdlePool[i]);
}

static int halfWidth(int r, int dy) {
    if (dy < -r || dy > r) return -1;
    const int v = r * r - dy * dy;
    int h = 0;
    while ((h + 1) * (h + 1) <= v) h++;
    return h;
}

static void drawEye(int cx, int cy, int offX, int offY) {

    for (int dy = -kEyeR; dy <= kEyeR; dy++) {
        const int h = halfWidth(kEyeR, dy);
        if (h < 0) continue;
        gfxFillRect(cx - h, cy + dy, cx + h, cy + dy, WHITE);
    }

    for (int dy = -kIrisR; dy <= kIrisR; dy++) {
        const int y = cy + offY + dy;
        const int sw = halfWidth(kEyeR, y - cy);
        if (sw < 0) continue;
        const int h  = halfWidth(kIrisR, dy);
        int x0 = cx + offX - h, x1 = cx + offX + h;
        if (x0 < cx - sw) x0 = cx - sw;
        if (x1 > cx + sw) x1 = cx + sw;
        if (x0 <= x1) gfxFillGray(x0, y, x1, y, GRAY_MED);
    }

    for (int dy = -kPupilR; dy <= kPupilR; dy++) {
        const int y = cy + offY + dy;
        const int sw = halfWidth(kEyeR, y - cy);
        if (sw < 0) continue;
        const int h  = halfWidth(kPupilR, dy);
        int x0 = cx + offX - h, x1 = cx + offX + h;
        if (x0 < cx - sw) x0 = cx - sw;
        if (x1 > cx + sw) x1 = cx + sw;
        if (x0 <= x1) gfxFillRect(x0, y, x1, y, BLACK);
    }
}

void eyesBegin() {
    g_enabled = storeGetInt(kNvsEnabled, 1) != 0;
    g_gaze   = EYE_FORWARD;
    g_offX   = kGaze[EYE_FORWARD].x;
    g_offY   = kGaze[EYE_FORWARD].y;
    g_looked = false;
    armIdle();

}

void eyesLook(EyeGaze gaze) {

    if (!g_enabled) return;

    if (gaze >= EYE_GAZE_COUNT || gaze == g_gaze) return;
    look(gaze);
}

void eyesTick() {

    if (g_looked) { g_looked = false; return; }

    if (!g_enabled) return;

    if ((uint32_t)(millis() - g_idleAt) >= g_idleWait) idleWander();
}

bool eyesBusy() { return g_looked; }

void eyesDraw() {

    if (!g_enabled) return;

    for (int i = 0; i < 2; i++) drawEye(kEyeCX[i], kEyeCY, g_offX, g_offY);
}

bool eyesEnabled() { return g_enabled; }

void eyesSetEnabled(bool on) {
    if (on == g_enabled) return;
    g_enabled = on;

    g_gaze = EYE_FORWARD;
    g_offX = kGaze[EYE_FORWARD].x;
    g_offY = kGaze[EYE_FORWARD].y;

    armIdle();

    storePutInt(kNvsEnabled, on ? 1 : 0);
}

