#pragma once
#include <Arduino.h>
#include "config.h"
#include "keys.h"

void statusEnter();
void statusRender();
void statusHandleKey(const KeyEvent& ev);
bool statusConsumeExit();
const char* statusHints();
