#pragma once

#include <stdint.h>
#include <stddef.h>

#define BT_ANCHOR_MAX   96
#define BT_ANCHOR_NAME  48

struct BookAnchor {
    char     name[BT_ANCHOR_NAME];
    uint32_t offset;
};

typedef int (*BookMeasureFn)(const char* s, uint32_t len, void* ctx);

uint32_t bookStripHtml(const char* src, uint32_t srcLen,
                       char* dst, uint32_t dstCap,
                       BookAnchor* anchors, int anchorCap, int* anchorCount);

struct BookLine {
    uint32_t start;
    uint32_t len;
    uint16_t gap;
    uint16_t indent;
};

int bookLayout(const char* text, uint32_t len,
               BookMeasureFn measure, void* ctx,
               int maxWidth, int paraGapPx, int paraIndentPx,
               BookLine* out, int outCap);
