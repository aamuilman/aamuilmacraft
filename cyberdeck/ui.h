#pragma once
#include <Arduino.h>
#include "config.h"
#include "keys.h"

void uiBegin();

void uiHandleKey(const KeyEvent& ev);

void uiTick();

void uiMarkDirty();

bool uiRealtimeBusy();
