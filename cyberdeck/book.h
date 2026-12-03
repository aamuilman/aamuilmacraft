#pragma once
#include <Arduino.h>
#include "keys.h"

enum BookScreen : uint8_t {
    BSCR_LIB = 0,
    BSCR_READ,
    BSCR_TOC
};

void bookEnter();
void bookLeave();

BookScreen bookScreen();
void bookRender();
void bookHandleKey(const KeyEvent& ev);
const char* bookHints();
bool bookConsumeExit();
