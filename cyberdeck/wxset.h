#pragma once
#include <Arduino.h>
#include "config.h"
#include "keys.h"

void wxsetEnter();
void wxsetRender();
void wxsetHandleKey(const KeyEvent& ev);
bool wxsetConsumeExit();
const char* wxsetHints();
