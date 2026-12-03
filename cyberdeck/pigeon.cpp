#include "pigeon.h"
#include "gfx.h"
#include "hw.h"
#include "config.h"
#include "png_psram.h"

#include <SD_MMC.h>
#include <PNGdec.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <string.h>

struct Spot { int16_t x, y; bool busy; };

static Spot g_spots[PIGEON_SPOT_COUNT] = {
    {  6,135,false}, { 62,140,false}, {752,146,false},
    {624,188,false}, {677,188,false}, {731,199,false},
    {118,220,false}, {193,220,false}, {609,240,false},
    {560,256,false}, {701,274,false}, {755,288,false},
    {222,326,false}, {561,326,false}, {166,342,false},
    {110,350,false}, {633,350,false}, { 54,366,false},
    {  0,390,false}, {704,401,false}
};

#define SPR_PAD 1
#define SPR_W   48
#define SPR_H   48

struct Sprite {
    int16_t  w = 0, h = 0;
    int16_t  padW = 0, padH = 0;
    int16_t  stride = 0;
    uint8_t* ink = nullptr;
    uint8_t* opaque = nullptr;
};

static Sprite g_flyL[4], g_flyR[4];
static Sprite g_eatL[3], g_eatR[3];
static Sprite g_sitL, g_sitR;
static Sprite g_hand[PIGEON_HAND_FRAMES];

static uint8_t* g_bg      = nullptr;
static bool     g_loaded  = false;

static PNG*     g_png = nullptr;
static uint16_t* g_line   = nullptr;
static uint8_t*  g_mask   = nullptr;
static Sprite*   g_loading = nullptr;

#define BG_BYTES ((size_t)SCREEN_W * (SCREEN_H / 8))

static inline int lum255(uint16_t px) {
    int r = (px >> 11) & 0x1F, g = (px >> 5) & 0x3F, b = px & 0x1F;
    r = r * 255 / 31; g = g * 255 / 63; b = b * 255 / 31;
    return (299 * r + 587 * g + 114 * b) / 1000;
}

static inline bool toneIsWhite(int lum, int x, int y) {
#if PIGEON_DITHER
    static const uint8_t B4[4][4] = {
        { 0,  8,  2, 10},
        {12,  4, 14,  6},
        { 3, 11,  1,  9},
        {15,  7, 13,  5}
    };
    return lum > (int)((B4[y & 3][x & 3] + 0.5f) * 16.0f);
#else
    (void)x; (void)y;
    return lum >= PIGEON_INK_THRESHOLD;
#endif
}

static int bgLine(PNGDRAW* d) {
    if (d->y < 0 || d->y >= SCREEN_H) return 1;
    g_png->getLineAsRGB565(d, g_line, 0, 0xFFFFFF);
    uint8_t* row = g_bg + (size_t)d->y * (SCREEN_W / 8);
    for (int x = 0; x < SCREEN_W; x++) {
        if (toneIsWhite(lum255(g_line[x]), x, d->y))
            row[x >> 3] |= (uint8_t)(0x80 >> (x & 7));
    }
    return 1;
}

static int spriteLine(PNGDRAW* d) {
    Sprite* s = g_loading;
    if (!s || d->y < 0 || d->y >= s->h) return 1;

    g_png->getLineAsRGB565(d, g_line, 0, 0xFFFFFF);
    g_png->getAlphaMask(d, g_mask, 128);

    const int py = d->y + SPR_PAD;
    uint8_t* ink = s->ink    + (size_t)py * s->stride;
    uint8_t* opq = s->opaque + (size_t)py * s->stride;

    for (int x = 0; x < s->w; x++) {
        const int px = x + SPR_PAD;
        const uint8_t bit = (uint8_t)(0x80 >> (px & 7));
        if (g_mask[x >> 3] & (0x80 >> (x & 7))) opq[px >> 3] |= bit;
        if (toneIsWhite(lum255(g_line[x]), x, d->y)) ink[px >> 3] |= bit;
    }
    return 1;
}

static void addHalo(Sprite& s) {
    const size_t n = (size_t)s.stride * s.padH;
    uint8_t* src = (uint8_t*)malloc(n);
    if (!src) return;
    memcpy(src, s.opaque, n);

    for (int y = 0; y < s.padH; y++) {
        for (int x = 0; x < s.padW; x++) {
            if (src[(size_t)y * s.stride + (x >> 3)] & (0x80 >> (x & 7))) continue;
            bool near = false;
            for (int dy = -1; dy <= 1 && !near; dy++) {
                for (int dx = -1; dx <= 1; dx++) {
                    int nx = x + dx, ny = y + dy;
                    if (nx < 0 || ny < 0 || nx >= s.padW || ny >= s.padH) continue;
                    if (src[(size_t)ny * s.stride + (nx >> 3)] & (0x80 >> (nx & 7))) {
                        near = true;
                        break;
                    }
                }
            }
            if (!near) continue;
            const uint8_t bit = (uint8_t)(0x80 >> (x & 7));
            s.opaque[(size_t)y * s.stride + (x >> 3)] |= bit;
            s.ink   [(size_t)y * s.stride + (x >> 3)] |= bit;
        }
    }
    free(src);
}

static uint8_t* readFile(const char* path, size_t* outSize) {
    File f = SD_MMC.open(path, FILE_READ);
    if (!f) return nullptr;
    size_t n = f.size();
    if (n == 0) { f.close(); return nullptr; }

    uint8_t* buf = (uint8_t*)heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) { f.close(); return nullptr; }
    size_t got = f.read(buf, n);
    f.close();
    if (got != n) { free(buf); return nullptr; }

    *outSize = n;
    return buf;
}

static bool loadSprite(Sprite& s, const char* name) {
    if (!g_png && !(g_png = pngPsramNew())) {
        return false;
    }

    char path[96];
    snprintf(path, sizeof(path), PIGEON_ASSET_DIR "/%s", name);

    size_t n = 0;
    uint8_t* buf = readFile(path, &n);
    if (!buf) {
        return false;
    }

    if (g_png->openRAM(buf, n, spriteLine) != PNG_SUCCESS) {
        free(buf);
        return false;
    }

    if (!pngLineBufferFits(g_png->getPixelType(), g_png->getBpp(), g_png->getWidth())) {
        g_png->close();
        free(buf);
        return false;
    }

    s.w      = (int16_t)g_png->getWidth();
    s.h      = (int16_t)g_png->getHeight();
    s.padW   = (int16_t)(s.w + SPR_PAD * 2);
    s.padH   = (int16_t)(s.h + SPR_PAD * 2);
    s.stride = (int16_t)((s.padW + 7) / 8);

    const size_t bytes = (size_t)s.stride * s.padH;
    if (!s.ink)    s.ink    = (uint8_t*)heap_caps_calloc(1, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s.opaque) s.opaque = (uint8_t*)heap_caps_calloc(1, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s.ink || !s.opaque) {
        free(buf);
        return false;
    }

    g_loading = &s;
    int rc = g_png->decode(nullptr, 0);
    g_loading = nullptr;
    g_png->close();
    free(buf);

    if (rc != PNG_SUCCESS) {
        return false;
    }

#if PIGEON_SPRITE_HALO
    addHalo(s);
#endif
    return true;
}

static bool loadBackground() {
    if (!g_png && !(g_png = pngPsramNew())) {
        return false;
    }

    size_t n = 0;
    uint8_t* buf = readFile(PIGEON_ASSET_DIR "/background.png", &n);
    if (!buf) {
        return false;
    }

    if (g_png->openRAM(buf, n, bgLine) != PNG_SUCCESS) {
        free(buf);
        return false;
    }

    if (!pngLineBufferFits(g_png->getPixelType(), g_png->getBpp(), g_png->getWidth())) {
        g_png->close();
        free(buf);
        return false;
    }

    memset(g_bg, 0, BG_BYTES);
    int rc = g_png->decode(nullptr, 0);
    g_png->close();
    free(buf);
    return rc == PNG_SUCCESS;
}

static bool loadAssets() {

    if (!g_bg)   g_bg   = (uint8_t*)heap_caps_malloc(BG_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g_line) g_line = (uint16_t*)heap_caps_malloc(SCREEN_W * sizeof(uint16_t),
                                                      MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g_mask) g_mask = (uint8_t*)heap_caps_malloc(SCREEN_W / 8, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g_bg || !g_line || !g_mask) {
        return false;
    }

    if (!loadBackground()) return false;

    static const char* kFly[4] = {
        "pigeon_fly_left_0.png",  "pigeon_fly_left_1.png",
        "pigeon_fly_left_2.png",  "pigeon_fly_left_3.png"
    };
    static const char* kFlyR[4] = {
        "pigeon_fly_right_0.png", "pigeon_fly_right_1.png",
        "pigeon_fly_right_2.png", "pigeon_fly_right_3.png"
    };
    static const char* kEat[3] = {
        "pigeon_eat_0_left.png", "pigeon_eat_1_left.png", "pigeon_eat_2_left.png"
    };
    static const char* kEatR[3] = {
        "pigeon_eat_0_right.png", "pigeon_eat_1_right.png", "pigeon_eat_2_right.png"
    };
    static const char* kHand[PIGEON_HAND_FRAMES] = {
        "hand_1.png", "hand_2.png", "hand_3.png", "hand_4.png"
    };

    for (int i = 0; i < 4; i++) {
        if (!loadSprite(g_flyL[i], kFly[i]))  return false;
        if (!loadSprite(g_flyR[i], kFlyR[i])) return false;
    }
    for (int i = 0; i < 3; i++) {
        if (!loadSprite(g_eatL[i], kEat[i]))  return false;
        if (!loadSprite(g_eatR[i], kEatR[i])) return false;
    }
    if (!loadSprite(g_sitL, "pigeon_sit_left.png"))  return false;
    if (!loadSprite(g_sitR, "pigeon_sit_right.png")) return false;
    for (int i = 0; i < PIGEON_HAND_FRAMES; i++) {
        if (!loadSprite(g_hand[i], kHand[i])) return false;
    }

    return true;
}

enum PState : uint8_t { P_FREE, P_FLY_IN, P_SIT, P_TO_FOOD, P_EAT, P_FLY_OUT };
enum GState : uint8_t { GS_NORMAL, GS_HAND, GS_FEAST };

struct Pigeon {
    bool     active = false;
    PState   state  = P_FREE;
    bool     inFeast = false;
    int8_t   spot   = -1;
    bool     faceRight = true;
    float    x = 0, y = 0;
    float    tx = 0, ty = 0;
    float    speed = 0;
    uint32_t stateAt = 0;
};

static inline const Sprite& artFor(const Sprite* leftFile, const Sprite* rightFile,
                                   bool faceRight, int frame) {
    return faceRight ? leftFile[frame] : rightFile[frame];
}

static Pigeon   g_birds[PIGEON_MAX];
static GState   g_state      = GS_NORMAL;
static uint32_t g_nextSpawn  = 0;
static uint32_t g_enteredAt  = 0;
static uint32_t g_lastTick   = 0;
static uint32_t g_lastFlush  = 0;

static int      g_feastLeft  = 0;
static uint8_t  g_handShown  = 0;
static uint32_t g_totalFed   = 0;
static bool     g_btnWasDown = false;
static bool     g_failed     = false;

static Preferences g_prefs;

static int activeCount() {
    int n = 0;
    for (int i = 0; i < PIGEON_MAX; i++) if (g_birds[i].active) n++;
    return n;
}

static int sittingCount() {
    int n = 0;
    for (int i = 0; i < PIGEON_MAX; i++)
        if (g_birds[i].active && g_birds[i].state == P_SIT) n++;
    return n;
}

static Pigeon* freeSlot() {
    for (int i = 0; i < PIGEON_MAX; i++) if (!g_birds[i].active) return &g_birds[i];
    return nullptr;
}

static int freeSpot() {
    for (int i = 0; i < PIGEON_SPOT_COUNT; i++) if (!g_spots[i].busy) return i;
    return -1;
}

static void releaseSpot(Pigeon& p) {
    if (p.spot >= 0 && p.spot < PIGEON_SPOT_COUNT) g_spots[p.spot].busy = false;
    p.spot = -1;
}

static void retire(Pigeon& p) {
    releaseSpot(p);
    if (p.inFeast && g_feastLeft > 0) g_feastLeft--;
    p.inFeast = false;
    p.active  = false;
    p.state   = P_FREE;
}

static void assignFoodSlot(Pigeon& p, int idx) {
    float r = PIGEON_GATHER_R + (idx / 3) * PIGEON_GATHER_STEP;
    float a = idx * 2.399963f;
    p.tx = PIGEON_FOOD_X + cosf(a) * r - SPR_W * 0.5f;
    p.ty = PIGEON_FOOD_Y + sinf(a) * r - SPR_H * 0.5f;
    p.speed = PIGEON_FOOD_SPEED;
}

static void spawnPigeon() {
    Pigeon* p = freeSlot();
    int s = freeSpot();
    if (!p || s < 0) return;

    const bool fromLeft = random(2) == 0;
    p->active    = true;
    p->state     = P_FLY_IN;
    p->inFeast   = false;
    p->spot      = (int8_t)s;
    p->faceRight = fromLeft;
    p->x         = fromLeft ? -(float)PIGEON_EXIT_MARGIN : (float)(SCREEN_W + PIGEON_EXIT_MARGIN);
    p->y         = (float)g_spots[s].y;
    p->tx        = (float)g_spots[s].x;
    p->ty        = (float)g_spots[s].y;
    p->speed     = PIGEON_SPEED_MIN + (PIGEON_SPEED_MAX - PIGEON_SPEED_MIN) *
                                       (random(1000) / 1000.0f);
    p->stateAt   = millis();

    g_spots[s].busy = true;
}

static void beginFeast() {
    int n = 0;
    for (int i = 0; i < PIGEON_MAX; i++) {
        Pigeon& p = g_birds[i];
        if (!p.active || p.state == P_FLY_OUT) continue;

        releaseSpot(p);
        assignFoodSlot(p, n);
        p.state     = P_TO_FOOD;
        p.stateAt   = millis();
        p.inFeast   = true;

        p.faceRight = ((p.tx + SPR_W * 0.5f) <= PIGEON_FOOD_X);
        n++;
    }
    g_feastLeft = n;
    if (n == 0) { g_state = GS_NORMAL; g_nextSpawn = millis() + 400; return; }
    g_state = GS_FEAST;
}

static void beginFeeding() {
    int n = sittingCount();
    if (n == 0) return;

    g_totalFed += (uint32_t)n;
    g_prefs.putULong("fed", g_totalFed);

    g_state     = GS_HAND;
    g_handShown = 0;
}

static bool moveToward(Pigeon& p, float dt) {
    float dx = p.tx - p.x, dy = p.ty - p.y;
    float dist = sqrtf(dx * dx + dy * dy);
    float step = p.speed * dt;

    if (dist <= step || dist < 0.5f) { p.x = p.tx; p.y = p.ty; return true; }
    p.x += dx / dist * step;
    p.y += dy / dist * step;
    return false;
}

static void startFlyOut(Pigeon& p, uint32_t now) {
    const bool exitLeft = (p.x + SPR_W * 0.5f) < SCREEN_W * 0.5f;
    p.state     = P_FLY_OUT;
    p.stateAt   = now;
    p.faceRight = !exitLeft;
    p.tx        = exitLeft ? -(float)PIGEON_EXIT_MARGIN
                           : (float)(SCREEN_W + PIGEON_EXIT_MARGIN);
    p.ty        = p.y;
    p.speed     = PIGEON_SPEED_MAX;
}

static void stepPigeon(Pigeon& p, uint32_t now, float dt) {
    switch (p.state) {
        case P_FLY_IN:
            if (moveToward(p, dt)) {
                p.state   = P_SIT;
                p.stateAt = now;
            }
            break;

        case P_SIT:

            if (now - p.stateAt >= PIGEON_SIT_MS) {
                releaseSpot(p);
                startFlyOut(p, now);
            }
            break;

        case P_TO_FOOD:
            if (moveToward(p, dt)) {
                p.state   = P_EAT;
                p.stateAt = now;
            }
            break;

        case P_EAT:
            if (now - p.stateAt >= PIGEON_EAT_MS) startFlyOut(p, now);
            break;

        case P_FLY_OUT:
            if (moveToward(p, dt)) retire(p);
            break;

        default:
            retire(p);
            break;
    }
}

static void blitSprite(const Sprite& s, float x, float y) {
    if (!s.ink || !s.opaque) return;
    gfxBlitMono((int)lroundf(x) - SPR_PAD, (int)lroundf(y) - SPR_PAD,
                s.padW, s.padH, s.ink, s.opaque, s.stride);
}

static void drawPigeon(const Pigeon& p, uint32_t now) {
    const Sprite* s = nullptr;

    switch (p.state) {
        case P_FLY_IN:
        case P_TO_FOOD:
        case P_FLY_OUT:
            s = &artFor(g_flyL, g_flyR, p.faceRight,
                        ((now - p.stateAt) / PIGEON_FLY_FRAME_MS) % 4);
            break;
        case P_SIT:
            s = &artFor(&g_sitL, &g_sitR, p.faceRight, 0);
            break;
        case P_EAT:
            s = &artFor(g_eatL, g_eatR, p.faceRight,
                        ((now - p.stateAt) / PIGEON_EAT_FRAME_MS) % 3);
            break;
        default:
            return;
    }
    blitSprite(*s, p.x, p.y);
}

static void drawFood() {
    static const int8_t kGrain[][2] = {
        {-7,-2},{-4,-5},{ 0,-3},{ 3,-6},{ 6,-1},{ 8,-4},
        {-6, 2},{ -2, 1},{ 2, 2},{ 5, 3},{-4, 5},{ 1, 6}
    };
    for (size_t i = 0; i < sizeof(kGrain) / sizeof(kGrain[0]); i++) {
        int x = PIGEON_FOOD_X + kGrain[i][0];
        int y = PIGEON_FOOD_Y + kGrain[i][1];
        gfxPixel(x, y, WHITE);
        gfxPixel(x + 1, y, WHITE);
        gfxPixel(x, y + 1, WHITE);
    }
}

static void drawHand() {
    const int f = (g_handShown < PIGEON_HAND_FRAMES) ? g_handShown
                                                     : PIGEON_HAND_FRAMES - 1;
    blitSprite(g_hand[f], PIGEON_HAND_X, PIGEON_HAND_Y);
    g_handShown++;
}

static void drawScore() {
    char buf[24];
    snprintf(buf, sizeof(buf), "%lu", (unsigned long)g_totalFed);

    float size = FS_PIGEON_SCORE;
    const int maxW = PIGEON_PLAQUE_W - 16;
    while (size > 12 && gfxTextW(buf, size, true) > maxW) size -= 1.0f;

    int w = gfxTextW(buf, size, true);
    int h = gfxTextH(size, true);
    gfxText(PIGEON_PLAQUE_X + (PIGEON_PLAQUE_W - w) / 2,
            PIGEON_PLAQUE_Y + (PIGEON_PLAQUE_H - h) / 2,
            buf, size, WHITE, true);
}

static void drawHint() {
    const int y = SCREEN_H - 30;
    gfxFillRect(0, y, SCREEN_W - 1, SCREEN_H - 1, BLACK);
    gfxTextCenter(SCREEN_W / 2, y + 6,
                  "BOOT / SPACE  feed      LEFT  back", FS_PIGEON_HINT, WHITE);
}

static void compose(uint32_t now) {
    gfxLoadMono(g_bg);

    for (int i = 0; i < PIGEON_MAX; i++)
        if (g_birds[i].active) drawPigeon(g_birds[i], now);

    if (g_state == GS_FEAST ||
        (g_state == GS_HAND && g_handShown >= 2))
        drawFood();

    if (g_state == GS_HAND) drawHand();

    drawScore();
    if (now - g_enteredAt < PIGEON_HINT_MS) drawHint();
}

bool pigeonBegin() {
    pinMode(PIGEON_BTN_PIN, INPUT_PULLUP);
    g_btnWasDown = (digitalRead(PIGEON_BTN_PIN) == LOW);

    if (g_prefs.begin(PIGEON_NVS_NS, false)) {
        g_totalFed = g_prefs.getULong("fed", 0);
    }
    return true;
}

static void showMessage(const char* title, const char* sub) {
    gfxClear(WHITE);
    gfxTextCenter(SCREEN_W / 2, SCREEN_H / 2 - 52, title, FS_GREETING, BLACK, true);
    gfxHLine(SCREEN_W / 2 - 150, SCREEN_W / 2 + 150, SCREEN_H / 2 - 4, BLACK);
    if (sub && *sub) gfxTextCenter(SCREEN_W / 2, SCREEN_H / 2 + 16, sub, FS_BODY, BLACK);
    gfxTextCenter(SCREEN_W / 2, SCREEN_H - 34, "LEFT  back", FS_BAR, BLACK);
    gfxFlush();
}

void pigeonEnter() {


    gfxSetRefreshPolicy(GAME_MAX_PARTIAL_RUN, GAME_DIFF_PERCENT);

    if (!g_loaded) {
        showMessage("PIGEON", "loading sprites...");
        g_loaded = loadAssets();
        if (!g_loaded) {
            g_failed = true;
            char sub[80];
            snprintf(sub, sizeof(sub), "put the PNG files into %s", PIGEON_ASSET_DIR);
            showMessage("no sprites", sub);
            return;
        }
        g_failed = false;
    }

    for (int i = 0; i < PIGEON_MAX; i++) {
        g_birds[i].active  = false;
        g_birds[i].state   = P_FREE;
        g_birds[i].inFeast = false;
        g_birds[i].spot    = -1;
    }
    for (int i = 0; i < PIGEON_SPOT_COUNT; i++) g_spots[i].busy = false;

    g_state     = GS_NORMAL;
    g_feastLeft = 0;
    g_handShown = 0;
    g_nextSpawn = millis() + 300;
    g_enteredAt = millis();
    g_lastTick  = millis();
    g_lastFlush = 0;

    pinMode(PIGEON_BTN_PIN, INPUT_PULLUP);
    g_btnWasDown = (digitalRead(PIGEON_BTN_PIN) == LOW);
}

void pigeonTick() {
    if (g_failed) return;

    const uint32_t now = millis();

    float dt = (now - g_lastTick) / 1000.0f;
    g_lastTick = now;

    if (dt > 1.0f) dt = 1.0f;

    const bool down = (digitalRead(PIGEON_BTN_PIN) == LOW);
    if (down && !g_btnWasDown && g_state == GS_NORMAL) beginFeeding();
    g_btnWasDown = down;

    for (int i = 0; i < PIGEON_MAX; i++)
        if (g_birds[i].active) stepPigeon(g_birds[i], now, dt);

    if (g_state == GS_FEAST && g_feastLeft <= 0) {
        g_state     = GS_NORMAL;
        g_nextSpawn = now + PIGEON_SPAWN_MIN_MS;
    }

    if (g_state == GS_NORMAL && now >= g_nextSpawn && activeCount() < PIGEON_MAX) {
        spawnPigeon();
        g_nextSpawn = now + random(PIGEON_SPAWN_MIN_MS, PIGEON_SPAWN_MAX_MS);
    }

    if (g_lastFlush == 0 || now - g_lastFlush >= PIGEON_FLUSH_MS) {
        g_lastFlush = now;
        compose(now);
        gfxFlush();
    }

    if (g_state == GS_HAND && g_handShown >= PIGEON_HAND_FRAMES) beginFeast();
}

void pigeonHandleKey(const KeyEvent& ev) {
    if (g_failed) return;

    if (ev.action == KACT_SELECT || (ev.action == KACT_CHAR && ev.ch == ' ')) {
        if (g_state == GS_NORMAL) beginFeeding();
    }
}

