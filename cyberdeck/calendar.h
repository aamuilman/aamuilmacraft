#pragma once
#include <Arduino.h>
#include "keys.h"

void calendarEnter();
void calendarRender();
void calendarHandleKey(const KeyEvent& ev);
const char* calendarHints();
bool calendarConsumeExit();
