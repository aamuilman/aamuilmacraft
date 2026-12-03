#pragma once
#include <Arduino.h>
#include "keys.h"

bool pigeonBegin();

void pigeonEnter();

void pigeonTick();

void pigeonHandleKey(const KeyEvent& ev);
