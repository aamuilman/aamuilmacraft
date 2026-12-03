#pragma once

#include <stdint.h>
#include <stddef.h>

#define EPUB_MAX_ENTRIES  512
#define EPUB_NAME_MAX     160
#define EPUB_HREF_MAX     160
#define EPUB_TITLE_MAX    128
#define EPUB_ANCHOR_MAX   64
#define EPUB_MAX_SPINE    400
#define EPUB_MAX_TOC      256

struct EpubEntry {
    char     name[EPUB_NAME_MAX];
    uint32_t compSize;
    uint32_t uncompSize;
    uint32_t localOffset;
    uint16_t method;
    uint16_t flags;
};

struct EpubTocItem {
    char    title[EPUB_TITLE_MAX];
    char    href[EPUB_HREF_MAX];
    char    anchor[EPUB_ANCHOR_MAX];
    uint8_t depth;
};

bool epubOpen(const char* path);
void epubClose();

const char* epubTitle();
const char* epubAuthor();
const char* epubCoverHref();

int         epubSpineCount();
const char* epubSpineHref(int i);

int                epubTocCount();
const EpubTocItem* epubToc(int i);

int epubSpineIndexForHref(const char* href);

uint32_t epubFileSize(const char* href);

uint32_t epubReadFile(const char* href, void* dst, uint32_t cap);

uint32_t epubFileBytes(const char* path);
uint32_t epubFileReadAt(const char* path, uint32_t off, void* dst, uint32_t n);
uint32_t epubInflateRaw(const void* src, uint32_t srcLen, void* dst, uint32_t dstCap);

void* epubAlloc(size_t n);
void  epubFree(void* p);
