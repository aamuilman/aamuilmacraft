#pragma once

#include <Arduino.h>
#include <PNGdec.h>
#include <esp_heap_caps.h>
#include <new>

inline PNG* pngPsramNew() {
    void* mem = heap_caps_malloc(sizeof(PNG), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!mem) mem = malloc(sizeof(PNG));
    return mem ? new (mem) PNG() : nullptr;
}

inline int pngPitchBytes(int pixelType, int bpp, int width) {
    if (width <= 0 || bpp <= 0) return 0;
    int px;
    switch (pixelType) {
        case PNG_PIXEL_TRUECOLOR_ALPHA: px = 4; break;
        case PNG_PIXEL_TRUECOLOR:       px = 3; break;
        case PNG_PIXEL_GRAY_ALPHA:      px = 2; break;
        default:                        px = 1; break;
    }
    return (px * bpp * width + 7) / 8;
}

inline bool pngLineBufferFits(int pixelType, int bpp, int width) {
    const int pitch = pngPitchBytes(pixelType, bpp, width);
    return pitch > 0 && 2 * (pitch + 1) + 32 <= PNG_MAX_BUFFERED_PIXELS;
}
