#pragma once
#include <Arduino.h>
#include "gfx.h"

enum UiFill : uint8_t {
    UI_FILL_NONE = 0,
    UI_FILL_BLACK,
    UI_FILL_GRAY_LIGHT,
    UI_FILL_GRAY_MED,
    UI_FILL_GRAY_DARK
};

enum UiStroke : uint8_t {
    UI_STROKE_0 = 0,
    UI_STROKE_1 = 1,
    UI_STROKE_2 = 2
};

void uiRect(int x, int y, int w, int h, UiFill fill,
            uint16_t color, UiStroke stroke);

void uiRoundRect(int x, int y, int w, int h, int r, UiFill fill,
                 uint16_t color, UiStroke stroke);

int  uiToggleW(int h);

void uiToggle(int x, int y, int h, bool on, uint16_t color);

int  uiSliderKnobH(int h);

struct UiIcon {
    uint8_t w, h, stride;
    const uint8_t* mask;
};

void uiIcon(const UiIcon& ic, int x, int y, uint16_t color);
