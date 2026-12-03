#pragma once
#include <Arduino.h>
#include "config.h"
#include "keys.h"

void wsetEnter();
void wsetRender();
void wsetHandleKey(const KeyEvent& ev);
bool wsetConsumeExit();

bool wsetConsumeDirty();
const char* wsetHints();
