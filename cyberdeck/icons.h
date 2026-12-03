#pragma once
#include <Arduino.h>
#include "config.h"

enum IconId : uint8_t {
    ICON_BAT_USB = 0,
    ICON_BAT_10,
    ICON_BAT_25,
    ICON_BAT_50,
    ICON_BAT_75,
    ICON_BAT_100,
    ICON_WIFI_YES,
    ICON_WIFI_NO,
    ICON_POWER,
    ICON_COUNT
};

void iconsLoad();

bool iconsHave(IconId id);

int iconsWidth(IconId id, int h);

bool iconsDraw(IconId id, int x, int y, int h, uint16_t color);
