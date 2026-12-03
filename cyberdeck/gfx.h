#pragma once
#include <Arduino.h>
#include "config.h"
#include "DEV_Config.h"
#include "EPD_3in97.h"
#include "GUI_Paint.h"

enum GrayLevel : uint8_t {
    GRAY_WHITE = 0,
    GRAY_LIGHT,
    GRAY_MED,
    GRAY_DARK,
    GRAY_BLACK
};

bool gfxBegin();
bool gfxReady();

bool gfxFramesInPsram();

void gfxClear(uint16_t color = WHITE);
void gfxFlush();
void gfxFlushFull();
void gfxInvalidateBase();
void gfxSetRefreshPolicy(uint8_t maxPartialRun, uint8_t diffPercent);
void gfxResetRefreshPolicy();
void gfxSleep();

void gfxPixel(int x, int y, uint16_t color);
void gfxRect(int x0, int y0, int x1, int y1, uint16_t color);
void gfxFillRect(int x0, int y0, int x1, int y1, uint16_t color);
void gfxHLine(int x0, int x1, int y, uint16_t color);
void gfxVLine(int x, int y0, int y1, uint16_t color);
void gfxFillGray(int x0, int y0, int x1, int y1, GrayLevel level);

uint8_t* gfxFrame();
int      gfxStride();

#define GFX_VIDEO_STARTED   0
#define GFX_VIDEO_BUSY     -1

int      gfxVideoKick();
void     gfxVideoLeave();

void gfxLoadMono(const uint8_t* src);

void gfxBlitMono(int x, int y, int w, int h,
                 const uint8_t* ink, const uint8_t* opaque, int stride);

typedef bool (*GfxToneFn)(int lum, int screenX, int screenY);

int  gfxTextW(const char* text, float pixelHeight, bool bold = false);
int  gfxTextH(float pixelHeight, bool bold = false);

void gfxReadFont(bool on);

int  gfxTextAdvW(const char* text, uint32_t len, float pixelHeight, bool bold = false);

int  gfxTextLineHeight(float pixelHeight, bool bold = false);

int  gfxTextAscent(float pixelHeight, bool bold = false);

void gfxFillRectGray(int x0, int y0, int x1, int y1);

void gfxText(int x, int y, const char* text, float pixelHeight,
             uint16_t color, bool bold = false);

void gfxTextN(int x, int y, const char* text, uint32_t len, float pixelHeight,
              uint16_t color, bool bold = false);

void gfxTextBase(int x, int baseline, const char* text, uint32_t len,
                 float pixelHeight, uint16_t color, bool bold = false);
void gfxTextCenter(int cx, int y, const char* text, float pixelHeight,
                   uint16_t color, bool bold = false);
void gfxTextRight(int rx, int y, const char* text, float pixelHeight,
                  uint16_t color, bool bold = false);

void gfxTextFit(char* s, size_t n, int maxPx, float pixelHeight, bool bold = false);

int  gfxTextWrap2(const char* s, int maxPx, float pixelHeight, bool bold,
                  char* out1, size_t n1, char* out2, size_t n2);
