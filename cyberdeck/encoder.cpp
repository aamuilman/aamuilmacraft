#include "encoder.h"

#define ENC_DEBOUNCE_MS      30
#define ENC_LONG_CLICK_MS    900

#define ENC_DOUBLE_CLICK_MS  700

#define ENC_QUEUE_LEN 8

static const uint8_t CONTACT_NONE = 0;
static const uint8_t CONTACT_DOWN = 1;
static const uint8_t CONTACT_UP   = 2;

struct Contact {
    uint8_t  pin;
    bool     raw;
    bool     stable;
    uint32_t rawSince;
};

static Contact g_up;
static Contact g_press;
static Contact g_down;

enum BtnState : uint8_t { BS_IDLE, BS_DOWN, BS_WAIT };

static BtnState  g_btn       = BS_IDLE;
static uint32_t  g_btnDownAt = 0;
static uint32_t  g_btnUpAt   = 0;

static bool     g_active = false;
static KeyEvent g_queue[ENC_QUEUE_LEN];
static uint8_t  g_qHead = 0;
static uint8_t  g_qTail = 0;

static void qPush(KeyAction action, uint8_t raw) {
    uint8_t next = (uint8_t)((g_qTail + 1) % ENC_QUEUE_LEN);

    if (next == g_qHead) return;

    g_queue[g_qTail].action = action;
    g_queue[g_qTail].ch     = 0;
    g_queue[g_qTail].raw    = raw;
    g_qTail = next;
}

static void contactInit(Contact* c, uint8_t pin, uint32_t ms) {
    c->pin        = pin;

    c->raw      = (digitalRead(pin) == LOW);
    c->stable   = c->raw;
    c->rawSince = ms;
}

static uint8_t contactPoll(Contact* c) {
    bool     now = (digitalRead(c->pin) == LOW);
    uint32_t ms  = millis();

    if (now != c->raw) {
        c->raw      = now;
        c->rawSince = ms;
        return CONTACT_NONE;
    }
    if (now == c->stable) return CONTACT_NONE;
    if (ms - c->rawSince < ENC_DEBOUNCE_MS) return CONTACT_NONE;

    c->stable = now;
    return now ? CONTACT_DOWN : CONTACT_UP;
}

static void encoderReset() {
    uint32_t ms = millis();
    contactInit(&g_up,    ENC_UP_PIN,    ms);
    contactInit(&g_press, ENC_PRESS_PIN, ms);
    contactInit(&g_down,  ENC_DOWN_PIN,  ms);

    g_qHead = 0;
    g_qTail = 0;
    g_btn   = BS_IDLE;
}

static void scanRotation(Contact* c, KeyAction action, uint8_t raw) {
    if (contactPoll(c) == CONTACT_DOWN) qPush(action, raw);
}

static void scanButton() {
    uint32_t ms = millis();
    uint8_t  e  = contactPoll(&g_press);

    if (e == CONTACT_DOWN) {
        if (g_btn == BS_WAIT && (ms - g_btnUpAt) <= ENC_DOUBLE_CLICK_MS) {
            g_btn = BS_IDLE;
            qPush(KACT_BACK, KEY_LEFT);
            return;
        }
        g_btn       = BS_DOWN;
        g_btnDownAt = ms;
        return;
    }

    if (e == CONTACT_UP) {
        if (g_btn != BS_DOWN) return;
        if (ms - g_btnDownAt >= ENC_LONG_CLICK_MS) {
            g_btn = BS_IDLE;
            return;
        }
        g_btn     = BS_WAIT;
        g_btnUpAt = ms;
        return;
    }

    if (g_btn == BS_WAIT && (ms - g_btnUpAt) >= ENC_DOUBLE_CLICK_MS &&
        digitalRead(ENC_PRESS_PIN) == HIGH) {
        g_btn = BS_IDLE;
        qPush(KACT_SELECT, KEY_ENTER);
    }
}

static void encoderScan() {

    scanButton();
    scanRotation(&g_up,   KACT_UP,   KEY_UP);
    scanRotation(&g_down, KACT_DOWN, KEY_DOWN);
}

void encoderBegin() {
    pinMode(ENC_UP_PIN,    INPUT_PULLUP);
    pinMode(ENC_PRESS_PIN, INPUT_PULLUP);
    pinMode(ENC_DOWN_PIN,  INPUT_PULLUP);

    encoderReset();
    g_active = false;
}

bool encoderPoll(KeyEvent* out) {
    if (!out) return false;
    out->action = KACT_NONE;
    out->ch     = 0;
    out->raw    = 0;

    if (keysAlive()) {
        if (g_active) { g_active = false; encoderReset(); }
        return false;
    }
    if (!g_active) { g_active = true; encoderReset(); }

    encoderScan();

    if (g_qHead == g_qTail) return false;

    *out    = g_queue[g_qHead];
    g_qHead = (uint8_t)((g_qHead + 1) % ENC_QUEUE_LEN);
    return true;
}

