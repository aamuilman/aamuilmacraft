#pragma once
#include <Arduino.h>
#include "config.h"
#include "keys.h"

void encoderBegin();

bool encoderPoll(KeyEvent* out);
