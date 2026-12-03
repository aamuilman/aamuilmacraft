#include "epub.h"

#include <Arduino.h>
#include <SD_MMC.h>
#include <esp_heap_caps.h>
#include <miniz.h>

uint32_t epubFileBytes(const char* path) {
    File f = SD_MMC.open(path, FILE_READ);
    if (!f) return 0;
    const uint32_t n = (uint32_t)f.size();
    f.close();
    return n;
}

uint32_t epubFileReadAt(const char* path, uint32_t off, void* dst, uint32_t n) {
    File f = SD_MMC.open(path, FILE_READ);
    if (!f) return 0;
    if (!f.seek(off)) { f.close(); return 0; }
    const size_t got = f.read((uint8_t*)dst, n);
    f.close();
    return (uint32_t)got;
}

uint32_t epubInflateRaw(const void* src, uint32_t srcLen, void* dst, uint32_t dstCap) {
    const size_t need = sizeof(tinfl_decompressor);
    tinfl_decompressor* d =
        (tinfl_decompressor*)heap_caps_malloc(need, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!d) d = (tinfl_decompressor*)heap_caps_malloc(need, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!d) {
        return 0;
    }

    tinfl_init(d);
    size_t inLen  = srcLen;
    size_t outLen = dstCap;
    const tinfl_status st = tinfl_decompress(d, (const mz_uint8*)src, &inLen,
                                             (mz_uint8*)dst, (mz_uint8*)dst, &outLen,
                                             TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
    heap_caps_free(d);

    return st == TINFL_STATUS_DONE ? (uint32_t)outLen : 0;
}

void* epubAlloc(size_t n) {
    void* p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p;
}

void epubFree(void* p) {
    if (p) heap_caps_free(p);
}

