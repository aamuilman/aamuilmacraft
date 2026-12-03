#pragma once
#include <Arduino.h>
#include "config.h"

void   storeBegin();

String storeGetStr(const char* key, const char* fallback);
void   storePutStr(const char* key, const char* value);

int32_t storeGetInt(const char* key, int32_t fallback);
void    storePutInt(const char* key, int32_t value);

