#pragma once
#include <Arduino.h>
#include <time.h>
#include "config.h"

bool hwBegin();
bool hwI2CBegin();
bool hwPowerBegin();
bool hwSDBegin();

bool hwSDReady();

int  hwBatteryPercent();
bool hwCharging();

void hwPowerOff();
void hwReboot();

void hwPanicBegin();
void hwPanicTick();

enum HwRtcStatus {
    RTC_SILENT = 0,
    RTC_UNSET  = 1,
    RTC_OK     = 2
};
int  hwRtcRead(struct tm* out);
bool hwRtcWrite(const struct tm& in);
