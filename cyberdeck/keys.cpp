#include "keys.h"
#include <Wire.h>

static bool     g_present    = false;
static uint8_t  g_lastRaw    = 0;
static uint32_t g_nextRepeat = 0;

static uint32_t g_aliveAt    = 0;
static bool     g_aliveOk    = false;

#define REPEAT_DELAY_MS 450
#define REPEAT_RATE_MS  130

#define KEYS_ALIVE_MS   3000

static uint8_t cardkbRead() {

    uint8_t n = Wire.requestFrom((uint8_t)CARDKB_ADDR, (uint8_t)1);

    if (n != 1) {
        return 0;
    }
    if (Wire.available()) return (uint8_t)Wire.read();
    return 0;
}

static bool mapKey(uint8_t k, KeyEvent* out) {
    out->raw = k;
    switch (k) {
        case KEY_UP:        out->action = KACT_UP;     return true;
        case KEY_DOWN:      out->action = KACT_DOWN;   return true;
        case KEY_RIGHT:     out->action = KACT_SELECT; return true;
        case KEY_LEFT:      out->action = KACT_BACK;   return true;
        case KEY_ENTER:     out->action = KACT_SELECT; return true;
        case KEY_ESC:       out->action = KACT_BACK;   return true;
        case KEY_BACKSPACE: out->action = KACT_BACK;   return true;
        case KEY_TAB:       out->action = KACT_SAVE;   return true;
        case KEY_DEL:       out->action = KACT_DELETE; return true;
        default:

            if (k >= 0x20 && k < 0x7F) {
                out->action = KACT_CHAR;
                out->ch     = (char)k;
                return true;
            }
            return false;
    }
}

#define KEYS_WAIT_MS     5
#define KEYS_PENDING_N   8

static KeyEvent g_pend[KEYS_PENDING_N];
static uint8_t  g_pendHead = 0, g_pendCount = 0;
static uint32_t g_waitLast = 0;

void keysWaitHook() {
    const uint32_t now = millis();
    if (now - g_waitLast < KEYS_WAIT_MS) return;
    g_waitLast = now;

    KeyEvent ev;

    for (int i = 0; i < 2 && keysPoll(&ev); i++) {
        if (g_pendCount >= KEYS_PENDING_N) break;
        g_pend[(g_pendHead + g_pendCount) % KEYS_PENDING_N] = ev;
        g_pendCount++;
    }
}

bool keysPendingPop(KeyEvent* out) {
    if (!out || g_pendCount == 0) return false;
    *out = g_pend[g_pendHead];
    g_pendHead = (uint8_t)((g_pendHead + 1) % KEYS_PENDING_N);
    g_pendCount--;
    return true;
}

bool keysBegin() {

    Wire.begin(I2C_SDA, I2C_SCL);
    Wire.setTimeOut(100);
    Wire.setClock(100000);

    Wire.beginTransmission(CARDKB_ADDR);
    g_present = (Wire.endTransmission() == 0);

    g_aliveAt = millis();
    g_aliveOk = g_present;

    return g_present;
}

bool keysAlive() {

    if (!g_present) return false;

    const uint32_t now = millis();
    if (now - g_aliveAt < KEYS_ALIVE_MS) return g_aliveOk;

    g_aliveAt = now;
    Wire.beginTransmission(CARDKB_ADDR);
    g_aliveOk = (Wire.endTransmission() == 0);
    return g_aliveOk;
}

bool keysPoll(KeyEvent* out) {
    if (!out) return false;
    out->action = KACT_NONE;
    out->ch     = 0;
    out->raw    = 0;

    if (!keysAlive()) return false;

    uint8_t  k   = cardkbRead();
    uint32_t now = millis();

    if (k == 0) {
        g_lastRaw    = 0;
        g_nextRepeat = 0;
        return false;
    }

    if (k != g_lastRaw) {
        g_lastRaw    = k;
        g_nextRepeat = now + REPEAT_DELAY_MS;
        return mapKey(k, out);
    }

    if (g_nextRepeat && now >= g_nextRepeat) {
        g_nextRepeat = now + REPEAT_RATE_MS;
        return mapKey(k, out);
    }
    return false;
}

