#pragma once
#include <stdint.h>

enum EyeGaze : uint8_t {
    EYE_FORWARD = 0,
    EYE_NET,

    EYE_DATA,
    EYE_MENU,
    EYE_COUNT,

    EYE_IDLE_UL = EYE_COUNT,
    EYE_IDLE_UP,
    EYE_IDLE_LEFT,
    EYE_IDLE_DOWN,
    EYE_IDLE_DR,
    EYE_GAZE_COUNT
};

void eyesBegin();
void eyesLook(EyeGaze gaze);
void eyesTick();
bool eyesBusy();
void eyesDraw();

bool eyesEnabled();
void eyesSetEnabled(bool on);
