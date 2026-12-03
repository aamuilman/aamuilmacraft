#pragma once

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

static inline void xmlCopy(char* dst, size_t cap, const char* src, size_t len) {
    if (!cap) return;
    if (len >= cap) len = cap - 1;
    memcpy(dst, src, len);
    dst[len] = 0;
}

struct XmlEntity { const char* name; const char* utf8; };

static const XmlEntity kXmlEntities[] = {
    {"amp","&"}, {"lt","<"}, {"gt",">"}, {"quot","\""}, {"apos","'"},
    {"nbsp"," "}, {"ensp"," "}, {"emsp"," "}, {"thinsp"," "}, {"shy",""},
    {"mdash","\xE2\x80\x94"}, {"ndash","\xE2\x80\x93"}, {"hellip","\xE2\x80\xA6"},
    {"laquo","\xC2\xAB"}, {"raquo","\xC2\xBB"}, {"bdquo","\xE2\x80\x9E"},
    {"lsquo","\xE2\x80\x98"}, {"rsquo","\xE2\x80\x99"},
    {"ldquo","\xE2\x80\x9C"}, {"rdquo","\xE2\x80\x9D"},
    {"bull","\xE2\x80\xA2"}, {"middot","\xC2\xB7"}, {"sect","\xC2\xA7"},
    {"para","\xC2\xB6"}, {"deg","\xC2\xB0"}, {"plusmn","\xC2\xB1"},
    {"times","\xC3\x97"}, {"divide","\xC3\xB7"}, {"minus","\xE2\x88\x92"},
    {"copy","\xC2\xA9"}, {"reg","\xC2\xAE"}, {"trade","\xE2\x84\xA2"},
    {"euro","\xE2\x82\xAC"}, {"pound","\xC2\xA3"}, {"yen","\xC2\xA5"},
    {"frac12","\xC2\xBD"}, {"frac14","\xC2\xBC"}, {"frac34","\xC2\xBE"},
    {"larr","\xE2\x86\x90"}, {"rarr","\xE2\x86\x92"}, {"harr","\xE2\x86\x94"},
    {"dagger","\xE2\x80\xA0"}, {"Dagger","\xE2\x80\xA1"},
};

static const XmlEntity kXmlLatin[] = {
    {"eacute","\xC3\xA9"}, {"egrave","\xC3\xA8"}, {"ecirc","\xC3\xAA"},
    {"agrave","\xC3\xA0"}, {"aacute","\xC3\xA1"}, {"acirc","\xC3\xA2"},
    {"auml","\xC3\xA4"}, {"ouml","\xC3\xB6"}, {"uuml","\xC3\xBC"},
    {"ccedil","\xC3\xA7"}, {"ntilde","\xC3\xB1"}, {"iacute","\xC3\xAD"},
    {"oacute","\xC3\xB3"}, {"uacute","\xC3\xBA"}, {"szlig","\xC3\x9F"},
    {"aring","\xC3\xA5"}, {"oslash","\xC3\xB8"}, {"aelig","\xC3\xA6"},
};

static inline size_t xmlPutUtf8(uint32_t cp, char* dst, size_t o, size_t cap) {
    if (cp < 0x80) {
        if (o + 1 < cap) dst[o++] = (char)cp;
    } else if (cp < 0x800) {
        if (o + 2 < cap) {
            dst[o++] = (char)(0xC0 | (cp >> 6));
            dst[o++] = (char)(0x80 | (cp & 0x3F));
        }
    } else if (cp < 0x10000) {
        if (o + 3 < cap) {
            dst[o++] = (char)(0xE0 | (cp >> 12));
            dst[o++] = (char)(0x80 | ((cp >> 6) & 0x3F));
            dst[o++] = (char)(0x80 | (cp & 0x3F));
        }
    } else if (cp < 0x110000) {
        if (o + 4 < cap) {
            dst[o++] = (char)(0xF0 | (cp >> 18));
            dst[o++] = (char)(0x80 | ((cp >> 12) & 0x3F));
            dst[o++] = (char)(0x80 | ((cp >> 6) & 0x3F));
            dst[o++] = (char)(0x80 | (cp & 0x3F));
        }
    }
    return o;
}

static inline size_t xmlDecodeEntities(const char* src, size_t len, char* dst, size_t cap) {
    size_t o = 0;
    for (size_t i = 0; i < len; i++) {
        if (src[i] != '&') {
            if (o + 1 < cap) dst[o++] = src[i];
            continue;
        }

        const size_t maxScan = len - i - 1 < 12 ? len - i - 1 : 12;
        size_t j = 0;
        while (j < maxScan && src[i + 1 + j] != ';') j++;
        if (j >= maxScan || src[i + 1 + j] != ';') {
            if (o + 1 < cap) dst[o++] = '&';
            continue;
        }

        char name[14];
        xmlCopy(name, sizeof(name), src + i + 1, j);

        const char* rep = nullptr;
        for (size_t k = 0; k < sizeof(kXmlEntities) / sizeof(kXmlEntities[0]); k++) {
            if (!strcmp(name, kXmlEntities[k].name)) { rep = kXmlEntities[k].utf8; break; }
        }
        if (!rep) {
            for (size_t k = 0; k < sizeof(kXmlLatin) / sizeof(kXmlLatin[0]); k++) {
                if (!strcmp(name, kXmlLatin[k].name)) { rep = kXmlLatin[k].utf8; break; }
            }
        }

        if (rep) {
            for (const char* r = rep; *r && o + 1 < cap; r++) dst[o++] = *r;
        } else if (name[0] == '#') {
            const uint32_t cp = (name[1] == 'x' || name[1] == 'X')
                              ? (uint32_t)strtoul(name + 2, nullptr, 16)
                              : (uint32_t)strtoul(name + 1, nullptr, 10);
            o = xmlPutUtf8(cp, dst, o, cap);
        } else {

            if (o + 1 < cap) dst[o++] = '&';
            continue;
        }
        i += j + 1;
    }
    if (cap) dst[o < cap ? o : cap - 1] = 0;
    return o;
}

static inline void xmlCollapseSpaces(const char* src, size_t len, char* dst, size_t cap) {
    size_t o = 0;
    bool pending = false, any = false;
    for (size_t i = 0; i < len && o + 1 < cap; i++) {
        const unsigned char c = (unsigned char)src[i];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == 0xA0) {
            if (any) pending = true;
            continue;
        }
        if (pending) { dst[o++] = ' '; pending = false; }
        dst[o++] = (char)c;
        any = true;
    }
    dst[o] = 0;
}

static inline const char* xmlFindAttr(const char* b, const char* e, const char* name) {
    const size_t nl = strlen(name);
    for (const char* p = b; p + nl + 2 <= e; p++) {
        if (p != b) {
            const char c = p[-1];
            if (c != ' ' && c != '\t' && c != '\n' && c != '\r') continue;
        }
        if (strncmp(p, name, nl) != 0) continue;
        const char* q = p + nl;
        while (q < e && (*q == ' ' || *q == '\t')) q++;
        if (q >= e || *q != '=') continue;
        q++;
        while (q < e && (*q == ' ' || *q == '\t')) q++;
        if (q < e && (*q == '"' || *q == '\'')) return q + 1;
    }
    return nullptr;
}

static inline void xmlAttrCopy(const char* b, const char* e, const char* name, char* out, size_t cap) {
    out[0] = 0;
    const char* v = xmlFindAttr(b, e, name);
    if (!v) return;
    const char q = v[-1];
    const char* end = v;
    while (end < e && *end != q) end++;
    char raw[512];
    xmlCopy(raw, sizeof(raw), v, (size_t)(end - v));
    xmlDecodeEntities(raw, strlen(raw), out, cap);
}
