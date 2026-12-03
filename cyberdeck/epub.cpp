#include "epub.h"
#include "xmlutil.h"
#include <string.h>
#include <strings.h>
#include <stdio.h>

static char        g_path[192];
static bool        g_open = false;

static EpubEntry*  g_entries    = nullptr;
static int         g_entryCount = 0;

static char*       g_spine      = nullptr;
static int         g_spineCount = 0;

static EpubTocItem* g_toc       = nullptr;
static int          g_tocCount  = 0;

static char g_title[EPUB_TITLE_MAX];
static char g_author[EPUB_TITLE_MAX];
static char g_cover[EPUB_HREF_MAX];
static char g_opfDir[EPUB_HREF_MAX];

static uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void normalizeHref(const char* base, const char* raw, char* out, size_t cap, char* anchor, size_t acap) {
    if (anchor && acap) anchor[0] = 0;

    char decoded[EPUB_HREF_MAX * 2];
    size_t o = 0;
    for (const char* p = raw; *p && o + 1 < sizeof(decoded); p++) {
        if (*p == '%' && p[1] && p[2]) {
            const int hi = (p[1] >= '0' && p[1] <= '9') ? p[1] - '0' :
                           (p[1] >= 'A' && p[1] <= 'F') ? p[1] - 'A' + 10 :
                           (p[1] >= 'a' && p[1] <= 'f') ? p[1] - 'a' + 10 : -1;
            const int lo = (p[2] >= '0' && p[2] <= '9') ? p[2] - '0' :
                           (p[2] >= 'A' && p[2] <= 'F') ? p[2] - 'A' + 10 :
                           (p[2] >= 'a' && p[2] <= 'f') ? p[2] - 'a' + 10 : -1;
            if (hi >= 0 && lo >= 0) { decoded[o++] = (char)((hi << 4) | lo); p += 2; continue; }
        }
        decoded[o++] = *p;
    }
    decoded[o] = 0;

    char* hash = strchr(decoded, '#');
    if (hash) {
        if (anchor && acap) xmlCopy(anchor, acap, hash + 1, strlen(hash + 1));
        *hash = 0;
    }

    char full[EPUB_HREF_MAX * 2];
    if (decoded[0] == '/') {
        xmlCopy(full, sizeof(full), decoded + 1, strlen(decoded + 1));
    } else if (base && base[0]) {
        snprintf(full, sizeof(full), "%s/%s", base, decoded);
    } else {
        xmlCopy(full, sizeof(full), decoded, strlen(decoded));
    }

    char norm[EPUB_HREF_MAX * 2];
    size_t no = 0;
    for (const char* p = full; *p && no + 1 < sizeof(norm); ) {
        if (p[0] == '.' && p[1] == '/') { p += 2; continue; }
        if (p[0] == '.' && p[1] == '.' && p[2] == '/') {
            while (no > 0 && norm[no - 1] != '/') no--;
            if (no > 0) no--;
            p += 3;
            continue;
        }
        norm[no++] = *p++;
    }
    norm[no] = 0;
    xmlCopy(out, cap, norm, no);
}

static bool readCentralDirectory(const char* path) {
    const uint32_t fileSize = epubFileBytes(path);
    if (fileSize < 22) return false;

    uint32_t tailLen = fileSize < 66000 ? fileSize : 66000;
    uint8_t* tail = (uint8_t*)epubAlloc(tailLen);
    if (!tail) return false;
    if (epubFileReadAt(path, fileSize - tailLen, tail, tailLen) != tailLen) { epubFree(tail); return false; }

    int64_t eocd = -1;
    for (int64_t i = (int64_t)tailLen - 22; i >= 0; i--) {
        if (rd32(tail + i) == 0x06054b50) { eocd = i; break; }
    }
    if (eocd < 0) { epubFree(tail); return false; }

    const uint16_t count  = rd16(tail + eocd + 10);
    const uint32_t cdSize = rd32(tail + eocd + 12);
    const uint32_t cdOff  = rd32(tail + eocd + 16);
    epubFree(tail);

    if (count == 0xFFFF || cdOff == 0xFFFFFFFF || cdSize == 0xFFFFFFFF) return false;
    if (cdOff + cdSize > fileSize || cdSize == 0) return false;

    uint8_t* cd = (uint8_t*)epubAlloc(cdSize);
    if (!cd) return false;
    if (epubFileReadAt(path, cdOff, cd, cdSize) != cdSize) { epubFree(cd); return false; }

    int n = 0;
    uint32_t p = 0;
    while (p + 46 <= cdSize && n < EPUB_MAX_ENTRIES) {
        if (rd32(cd + p) != 0x02014b50) break;
        const uint16_t flags   = rd16(cd + p + 8);
        const uint16_t method  = rd16(cd + p + 10);
        const uint32_t comp    = rd32(cd + p + 20);
        const uint32_t uncomp  = rd32(cd + p + 24);
        const uint16_t nameLen = rd16(cd + p + 28);
        const uint16_t extraLen= rd16(cd + p + 30);
        const uint16_t cmtLen  = rd16(cd + p + 32);
        const uint32_t local   = rd32(cd + p + 42);

        if (p + 46 + nameLen > cdSize) break;

        EpubEntry& e = g_entries[n];
        xmlCopy(e.name, sizeof(e.name), (const char*)(cd + p + 46), nameLen);
        e.compSize    = comp;
        e.uncompSize  = uncomp;
        e.localOffset = local;
        e.method      = method;
        e.flags       = flags;
        n++;

        p += 46 + nameLen + extraLen + cmtLen;
    }
    epubFree(cd);
    g_entryCount = n;
    return n > 0;
}

static int findEntry(const char* name) {
    for (int i = 0; i < g_entryCount; i++)
        if (!strcmp(g_entries[i].name, name)) return i;
    return -1;
}

static uint32_t readEntry(int idx, void* dst, uint32_t cap) {
    if (idx < 0 || idx >= g_entryCount) return 0;
    const EpubEntry& e = g_entries[idx];

    if (e.flags & 0x0001) return 0;
    if (e.uncompSize > cap) return 0;

    uint8_t lh[30];
    if (epubFileReadAt(g_path, e.localOffset, lh, 30) != 30) return 0;
    if (rd32(lh) != 0x04034b50) return 0;

    const uint32_t dataOff = e.localOffset + 30 + rd16(lh + 26) + rd16(lh + 28);

    if (e.method == 0) {
        if (epubFileReadAt(g_path, dataOff, dst, e.uncompSize) != e.uncompSize) return 0;
        return e.uncompSize;
    }
    if (e.method != 8) return 0;

    uint8_t* tmp = (uint8_t*)epubAlloc(e.compSize);
    if (!tmp) return 0;
    const uint32_t got = epubFileReadAt(g_path, dataOff, tmp, e.compSize);
    uint32_t out = 0;
    if (got == e.compSize) out = epubInflateRaw(tmp, e.compSize, dst, cap);
    epubFree(tmp);
    return out;
}

static uint8_t* loadEntry(const char* name, uint32_t* outLen) {
    const int idx = findEntry(name);
    if (idx < 0) return nullptr;
    const uint32_t sz = g_entries[idx].uncompSize;
    if (sz == 0 || sz > 2u * 1024 * 1024) return nullptr;

    uint8_t* buf = (uint8_t*)epubAlloc(sz + 1);
    if (!buf) return nullptr;
    const uint32_t got = readEntry(idx, buf, sz);
    if (got == 0) { epubFree(buf); return nullptr; }
    buf[got] = 0;
    *outLen = got;
    return buf;
}

static bool findOpfPath(const char* containerPath, char* out, size_t cap) {
    uint32_t len = 0;
    uint8_t* buf = loadEntry(containerPath, &len);
    if (!buf) return false;

    const char* b = (const char*)buf;
    const char* e = b + len;
    bool ok = false;
    for (const char* p = b; p < e; p++) {
        if (*p != '<') continue;
        if (p + 9 <= e && !strncmp(p, "<rootfile", 9)) {
            char full[EPUB_HREF_MAX * 2] = {0};
            xmlAttrCopy(p, e, "full-path", full, sizeof(full));
            if (full[0]) { xmlCopy(out, cap, full, strlen(full)); ok = true; break; }
        }
    }
    epubFree(buf);
    return ok;
}

static void dirOf(const char* path, char* out, size_t cap) {
    const char* slash = strrchr(path, '/');
    if (!slash) { out[0] = 0; return; }
    xmlCopy(out, cap, path, (size_t)(slash - path));
}

static bool manifestHref(const char* b, const char* e, const char* id, char* out, size_t cap) {
    for (const char* p = b; p < e; p++) {
        if (*p != '<') continue;
        if (p + 5 > e || strncmp(p, "<item", 5) != 0) continue;

        const char c = p[5];
        if (c != ' ' && c != '\t' && c != '\n' && c != '\r') continue;

        const char* tagEnd = p;
        while (tagEnd < e && *tagEnd != '>') tagEnd++;

        char itemId[EPUB_HREF_MAX] = {0};
        xmlAttrCopy(p, tagEnd, "id", itemId, sizeof(itemId));
        if (strcmp(itemId, id) != 0) continue;

        char href[EPUB_HREF_MAX * 2] = {0};
        xmlAttrCopy(p, tagEnd, "href", href, sizeof(href));
        char anchor[EPUB_ANCHOR_MAX];
        normalizeHref(g_opfDir, href, out, cap, anchor, sizeof(anchor));
        return true;
    }
    return false;
}

static void parseNcx(const char* b, const char* e) {
    int depth = 0;
    char title[EPUB_TITLE_MAX] = {0};
    char href[EPUB_HREF_MAX * 2] = {0};

    for (const char* p = b; p < e; p++) {
        if (*p != '<') continue;

        if (p + 9 <= e && !strncmp(p, "<navPoint", 9)) {
            depth++;
            continue;
        }
        if (p + 11 <= e && !strncmp(p, "</navPoint", 11)) {
            depth--;
            if (depth < 0) depth = 0;
            continue;
        }
        if (p + 6 <= e && !strncmp(p, "<text>", 6)) {
            const char* t = p + 6;
            const char* end = t;
            while (end < e && !(end + 7 <= e && !strncmp(end, "</text>", 7))) end++;
            char raw[EPUB_TITLE_MAX * 2];
            xmlCopy(raw, sizeof(raw), t, (size_t)(end - t));
            xmlDecodeEntities(raw, strlen(raw), title, sizeof(title));
            continue;
        }
        if (p + 8 <= e && !strncmp(p, "<content", 8)) {
            const char* tagEnd = p;
            while (tagEnd < e && *tagEnd != '>') tagEnd++;
            char src[EPUB_HREF_MAX * 2] = {0};
            xmlAttrCopy(p, tagEnd, "src", src, sizeof(src));
            if (!src[0]) continue;

            if (g_tocCount < EPUB_MAX_TOC) {
                EpubTocItem& it = g_toc[g_tocCount];
                char anchor[EPUB_ANCHOR_MAX];
                normalizeHref(g_opfDir, src, href, sizeof(href), anchor, sizeof(anchor));
                xmlCopy(it.href,   sizeof(it.href),   href,   strlen(href));
                xmlCopy(it.anchor, sizeof(it.anchor), anchor, strlen(anchor));
                xmlCopy(it.title,  sizeof(it.title),  title,  strlen(title));
                it.depth = (uint8_t)(depth > 0 ? (depth - 1 > 2 ? 2 : depth - 1) : 0);
                g_tocCount++;
            }
            title[0] = 0;
            continue;
        }
    }
}

static void buildSyntheticToc() {
    for (int i = 0; i < g_spineCount && g_tocCount < EPUB_MAX_TOC; i++) {
        EpubTocItem& it = g_toc[g_tocCount];
        snprintf(it.title, sizeof(it.title), "Section %d", i + 1);
        xmlCopy(it.href, sizeof(it.href), g_spine + (size_t)i * EPUB_HREF_MAX, EPUB_HREF_MAX - 1);
        it.anchor[0] = 0;
        it.depth = 0;
        g_tocCount++;
    }
}

bool epubOpen(const char* path) {
    epubClose();
    if (!path || !*path) return false;

    xmlCopy(g_path, sizeof(g_path), path, strlen(path));

    g_entries = (EpubEntry*)epubAlloc(sizeof(EpubEntry) * EPUB_MAX_ENTRIES);
    g_spine   = (char*)epubAlloc((size_t)EPUB_HREF_MAX * EPUB_MAX_SPINE);
    g_toc     = (EpubTocItem*)epubAlloc(sizeof(EpubTocItem) * EPUB_MAX_TOC);
    if (!g_entries || !g_spine || !g_toc) { epubClose(); return false; }

    if (!readCentralDirectory(path)) { epubClose(); return false; }

    char opfPath[EPUB_HREF_MAX * 2] = {0};
    if (!findOpfPath("META-INF/container.xml", opfPath, sizeof(opfPath))) {

        const int guess = findEntry("content.opf");
        if (guess < 0) { epubClose(); return false; }
        xmlCopy(opfPath, sizeof(opfPath), "content.opf", 11);
    }
    dirOf(opfPath, g_opfDir, sizeof(g_opfDir));

    uint32_t opfLen = 0;
    uint8_t* opf = loadEntry(opfPath, &opfLen);
    if (!opf) { epubClose(); return false; }
    const char* b = (const char*)opf;
    const char* e = b + opfLen;

    for (const char* p = b; p < e; p++) {
        if (*p != '<') continue;
        if (p + 9 <= e && !strncmp(p, "<dc:title", 9) && !g_title[0]) {
            const char* t = p;
            while (t < e && *t != '>') t++;
            t++;
            const char* end = t;
            while (end < e && !(end + 10 <= e && !strncmp(end, "</dc:title", 10))) end++;
            char raw[EPUB_TITLE_MAX * 2];
            xmlCopy(raw, sizeof(raw), t, (size_t)(end - t));
            char dec[EPUB_TITLE_MAX * 2];
            xmlDecodeEntities(raw, strlen(raw), dec, sizeof(dec));
            xmlCollapseSpaces(dec, strlen(dec), g_title, sizeof(g_title));
            continue;
        }
        if (p + 11 <= e && !strncmp(p, "<dc:creator", 11) && !g_author[0]) {
            const char* t = p;
            while (t < e && *t != '>') t++;
            t++;
            const char* end = t;
            while (end < e && !(end + 12 <= e && !strncmp(end, "</dc:creator", 12))) end++;
            char raw[EPUB_TITLE_MAX * 2];
            xmlCopy(raw, sizeof(raw), t, (size_t)(end - t));
            char dec[EPUB_TITLE_MAX * 2];
            xmlDecodeEntities(raw, strlen(raw), dec, sizeof(dec));
            xmlCollapseSpaces(dec, strlen(dec), g_author, sizeof(g_author));
            continue;
        }
    }

    char coverId[EPUB_HREF_MAX] = {0};
    for (const char* p = b; p < e; p++) {
        if (*p != '<' || p + 5 > e || strncmp(p, "<meta", 5) != 0) continue;
        const char* tagEnd = p;
        while (tagEnd < e && *tagEnd != '>') tagEnd++;
        char nm[32] = {0}, ct[EPUB_HREF_MAX] = {0};
        xmlAttrCopy(p, tagEnd, "name", nm, sizeof(nm));
        if (strcmp(nm, "cover") != 0) continue;
        xmlAttrCopy(p, tagEnd, "content", ct, sizeof(ct));
        xmlCopy(coverId, sizeof(coverId), ct, strlen(ct));
        break;
    }
    if (coverId[0]) manifestHref(b, e, coverId, g_cover, sizeof(g_cover));

    if (!g_cover[0]) {
        for (const char* p = b; p < e && !g_cover[0]; p++) {
            if (*p != '<' || p + 5 > e || strncmp(p, "<item", 5) != 0) continue;
            const char* tagEnd = p;
            while (tagEnd < e && *tagEnd != '>') tagEnd++;
            char props[64] = {0}, mt[64] = {0}, id[EPUB_HREF_MAX] = {0};
            xmlAttrCopy(p, tagEnd, "properties", props, sizeof(props));
            xmlAttrCopy(p, tagEnd, "media-type", mt, sizeof(mt));
            if (!strstr(props, "cover-image")) continue;
            if (!strstr(mt, "image")) continue;
            xmlAttrCopy(p, tagEnd, "id", id, sizeof(id));
            manifestHref(b, e, id, g_cover, sizeof(g_cover));
        }
    }
    if (!g_cover[0]) {
        static const char* kNames[] = {"cover.jpg", "cover.jpeg", "cover.png"};
        for (int i = 0; i < 3; i++) {
            for (int k = 0; k < g_entryCount; k++) {
                if (!strcasecmp(g_entries[k].name, kNames[i])) {
                    xmlCopy(g_cover, sizeof(g_cover), g_entries[k].name, strlen(g_entries[k].name));
                    break;
                }
            }
            if (g_cover[0]) break;
        }
    }

    for (const char* p = b; p < e && g_spineCount < EPUB_MAX_SPINE; p++) {
        if (*p != '<' || p + 10 > e || strncmp(p, "<itemref", 8) != 0) continue;
        const char* tagEnd = p;
        while (tagEnd < e && *tagEnd != '>') tagEnd++;

        char linear[16] = {0};
        xmlAttrCopy(p, tagEnd, "linear", linear, sizeof(linear));
        if (!strcasecmp(linear, "no")) continue;

        char idref[EPUB_HREF_MAX] = {0};
        xmlAttrCopy(p, tagEnd, "idref", idref, sizeof(idref));
        if (!idref[0]) continue;

        char href[EPUB_HREF_MAX] = {0};
        if (!manifestHref(b, e, idref, href, sizeof(href))) continue;

        const uint32_t uncomp = epubFileSize(href);
        if (uncomp == 0) continue;
        if (findEntry(href) < 0) continue;

        xmlCopy(g_spine + (size_t)g_spineCount * EPUB_HREF_MAX, EPUB_HREF_MAX, href, strlen(href));
        g_spineCount++;
    }
    epubFree(opf);

    for (int i = 0; i < g_entryCount && g_tocCount == 0; i++) {
        const char* name = g_entries[i].name;
        const size_t n = strlen(name);
        if (n > 4 && !strcasecmp(name + n - 4, ".ncx")) {
            uint32_t ncxLen = 0;
            uint8_t* ncx = loadEntry(name, &ncxLen);
            if (ncx) { parseNcx((const char*)ncx, (const char*)ncx + ncxLen); epubFree(ncx); }
        }
    }
    if (g_tocCount == 0) buildSyntheticToc();

    g_open = true;
    return true;
}

void epubClose() {
    if (g_entries) { epubFree(g_entries); g_entries = nullptr; }
    if (g_spine)   { epubFree(g_spine);   g_spine   = nullptr; }
    if (g_toc)     { epubFree(g_toc);     g_toc     = nullptr; }
    g_entryCount = 0;
    g_spineCount = 0;
    g_tocCount   = 0;
    g_title[0] = 0;
    g_author[0] = 0;
    g_cover[0] = 0;
    g_opfDir[0] = 0;
    g_open = false;
}

const char* epubTitle()     { return g_title; }
const char* epubAuthor()    { return g_author; }
const char* epubCoverHref() { return g_cover; }

int epubSpineCount() { return g_spineCount; }

const char* epubSpineHref(int i) {
    if (i < 0 || i >= g_spineCount) return "";
    return g_spine + (size_t)i * EPUB_HREF_MAX;
}

int epubSpineIndexForHref(const char* href) {
    if (!href || !*href) return -1;
    for (int i = 0; i < g_spineCount; i++)
        if (!strcmp(g_spine + (size_t)i * EPUB_HREF_MAX, href)) return i;
    return -1;
}

int epubTocCount() { return g_tocCount; }

const EpubTocItem* epubToc(int i) {
    if (i < 0 || i >= g_tocCount) return nullptr;
    return &g_toc[i];
}

uint32_t epubFileSize(const char* href) {
    const int idx = findEntry(href);
    return idx < 0 ? 0 : g_entries[idx].uncompSize;
}

uint32_t epubReadFile(const char* href, void* dst, uint32_t cap) {
    if (!g_open || !dst) return 0;
    return readEntry(findEntry(href), dst, cap);
}
