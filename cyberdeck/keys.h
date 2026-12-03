#pragma once
#include <Arduino.h>
#include "config.h"

enum KeyAction : uint8_t {
    KACT_NONE = 0,
    KACT_UP,
    KACT_DOWN,
    KACT_SELECT,
    KACT_BACK,
    KACT_CHAR,

    KACT_SAVE,
    KACT_DELETE
};

struct KeyEvent {
    KeyAction action;
    char      ch;

    uint8_t   raw;
};

bool keysBegin();

bool keysAlive();

bool keysPoll(KeyEvent* out);

void keysWaitHook();

bool keysPendingPop(KeyEvent* out);

void keysScanBus();
