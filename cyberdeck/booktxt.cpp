#include "booktxt.h"
#include "xmlutil.h"
#include <string.h>
#include <strings.h>
#include <ctype.h>

static bool isSkipTag(const char* n, size_t len) {
    static const char* kTags[] = {"script","style","head","title","svg","math",
                                  "object","iframe","audio","video","canvas",
                                  "noscript","map","template"};
    for (size_t i = 0; i < sizeof(kTags) / sizeof(kTags[0]); i++)
        if (strlen(kTags[i]) == len && !strncasecmp(n, kTags[i], len)) return true;
    return false;
}

static bool isBlockTag(const char* n, size_t len) {
    static const char* kTags[] = {"p","div","br","h1","h2","h3","h4","h5","h6",
                                  "li","ul","ol","tr","td","th","table","tbody",
                                  "thead","tfoot","blockquote","section","article",
                                  "aside","header","footer","nav","figure",
                                  "figcaption","hr","dt","dd","dl","pre","address",
                                  "center","form","fieldset","main","details",
                                  "summary","caption","colgroup"};
    for (size_t i = 0; i < sizeof(kTags) / sizeof(kTags[0]); i++)
        if (strlen(kTags[i]) == len && !strncasecmp(n, kTags[i], len)) return true;
    return false;
}

static bool isVoidTag(const char* n, size_t len) {
    static const char* kTags[] = {"img","image","br","hr","meta","link","input",
                                  "area","base","col","embed","source","track","wbr"};
    for (size_t i = 0; i < sizeof(kTags) / sizeof(kTags[0]); i++)
        if (strlen(kTags[i]) == len && !strncasecmp(n, kTags[i], len)) return true;
    return false;
}

uint32_t bookStripHtml(const char* src, uint32_t srcLen,
                       char* dst, uint32_t dstCap,
                       BookAnchor* anchors, int anchorCap, int* anchorCount) {
    if (anchorCount) *anchorCount = 0;
    if (!dst || dstCap < 2) return 0;

    uint32_t o = 0;
    int anchorN = 0;

    bool pendingBreak = false;
    bool pendingSpace = false;
    char skipTag[16] = {0};

    const char* p = src;
    const char* end = src + srcLen;

    auto flushBreak = [&]() {
        if (!pendingBreak) return;
        if (o > 0 && dst[o - 1] != '\n') dst[o++] = '\n';
        pendingBreak = false;
        pendingSpace = false;
    };

    while (p < end && o + 1 < dstCap) {

        if (skipTag[0]) {
            if (*p == '<' && p + 1 < end && p[1] == '/') {
                const char* q = p + 2;
                const size_t nl = strlen(skipTag);
                if ((size_t)(end - q) >= nl && !strncasecmp(q, skipTag, nl)) {

                    while (q < end && *q != '>') q++;
                    p = (q < end) ? q + 1 : end;
                    skipTag[0] = 0;
                    continue;
                }
            }
            p++;
            continue;
        }

        if (*p != '<') {
            const unsigned char c = (unsigned char)*p;

            if (c == 0xC2 && p + 1 < end && (unsigned char)p[1] == 0xA0) {
                if (o > 0) pendingSpace = true;
                p += 2;
                continue;
            }
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v') {
                if (o > 0) pendingSpace = true;
                p++;
                continue;
            }

            if (pendingBreak) flushBreak();
            else if (pendingSpace && o > 0 && dst[o - 1] != '\n') dst[o++] = ' ';
            pendingSpace = false;

            dst[o++] = (char)c;
            p++;
            continue;
        }

        const char* tagStart = p;
        const char* q = p + 1;

        if (q < end && *q == '!') {
            if ((size_t)(end - q) >= 3 && q[1] == '-' && q[2] == '-') {
                const char* close = q + 3;
                while (close + 2 < end && !(close[0] == '-' && close[1] == '-' && close[2] == '>')) close++;
                p = (close + 2 < end) ? close + 3 : end;
            } else if ((size_t)(end - q) >= 8 && !strncasecmp(q, "![CDATA[", 8)) {
                const char* close = q + 8;
                while (close + 2 < end && !(close[0] == ']' && close[1] == ']' && close[2] == '>')) close++;
                p = (close + 2 < end) ? close + 3 : end;
            } else {
                while (q < end && *q != '>') q++;
                p = (q < end) ? q + 1 : end;
            }
            continue;
        }
        if (q < end && *q == '?') {
            while (q < end && *q != '>') q++;
            p = (q < end) ? q + 1 : end;
            continue;
        }

        bool closing = false;
        if (q < end && *q == '/') { closing = true; q++; }

        const char* nameStart = q;
        while (q < end && (isalnum((unsigned char)*q) || *q == ':' || *q == '-' || *q == '_')) q++;
        const size_t nameLen = (size_t)(q - nameStart);

        const char* tagEnd = q;
        while (tagEnd < end && *tagEnd != '>') tagEnd++;

        if (nameLen == 0) { p = (tagEnd < end) ? tagEnd + 1 : end; continue; }

        if (isSkipTag(nameStart, nameLen) && !closing) {
            if (!isVoidTag(nameStart, nameLen)) {
                xmlCopy(skipTag, sizeof(skipTag), nameStart, nameLen < sizeof(skipTag) - 1 ? nameLen : sizeof(skipTag) - 1);
                pendingBreak = false;
                pendingSpace = false;
            }
            p = (tagEnd < end) ? tagEnd + 1 : end;
            continue;
        }

        if (!closing && anchors && anchorN < anchorCap) {
            char id[BT_ANCHOR_NAME];
            xmlAttrCopy(nameStart, tagEnd, "id", id, sizeof(id));
            if (!id[0] && (nameLen == 1 && (*nameStart == 'a' || *nameStart == 'A')))
                xmlAttrCopy(nameStart, tagEnd, "name", id, sizeof(id));
            if (id[0]) {
                xmlCopy(anchors[anchorN].name, sizeof(anchors[anchorN].name), id, strlen(id));
                anchors[anchorN].offset = o;
                anchorN++;
            }
        }

        if (isBlockTag(nameStart, nameLen)) pendingBreak = true;

        p = (tagEnd < end) ? tagEnd + 1 : end;
    }

    while (o > 0 && (dst[o - 1] == ' ' || dst[o - 1] == '\n' || dst[o - 1] == '\t')) o--;
    dst[o] = 0;

    if (anchorCount) *anchorCount = anchorN;
    return o;
}

static uint32_t fitPrefix(const char* s, uint32_t len, int maxWidth,
                          BookMeasureFn measure, void* ctx) {
    uint32_t best = 0;
    for (uint32_t n = 1; n <= len; n++) {
        if (n < len && ((unsigned char)s[n] & 0xC0) == 0x80) continue;
        if (measure(s, n, ctx) <= maxWidth) best = n;
        else break;
    }
    if (best == 0) {

        best = 1;
        while (best < len && ((unsigned char)s[best] & 0xC0) == 0x80) best++;
    }
    return best;
}

int bookLayout(const char* text, uint32_t len,
               BookMeasureFn measure, void* ctx,
               int maxWidth, int paraGapPx, int paraIndentPx,
               BookLine* out, int outCap) {
    if (!text || !measure) return 0;

    int lineN = 0;
    uint32_t i = 0;
    bool firstPara = true;

    while (i < len) {

        uint32_t paraEnd = i;
        while (paraEnd < len && text[paraEnd] != '\n') paraEnd++;

        uint32_t p = i;

        if (p < paraEnd) {
            const int gap = firstPara ? 0 : paraGapPx;
            bool firstLine = true;

            while (p < paraEnd) {
                const uint32_t lineStart = p;
                uint32_t lineEnd = p;

                const int lineW = (firstLine && !firstPara) ? maxWidth - paraIndentPx
                                                            : maxWidth;

                uint32_t j = p;
                while (j < paraEnd) {
                    uint32_t k = j;
                    while (k < paraEnd && text[k] != ' ') k++;

                    const int w = measure(text + lineStart, k - lineStart, ctx);
                    if (w <= lineW) {
                        lineEnd = k;
                        j = k;
                        while (j < paraEnd && text[j] == ' ') j++;
                    } else {
                        break;
                    }
                }

                if (lineEnd == lineStart) {

                    uint32_t k = j;
                    while (k < paraEnd && text[k] != ' ') k++;
                    lineEnd = lineStart + fitPrefix(text + lineStart, k - lineStart, lineW, measure, ctx);
                }

                uint32_t trimmed = lineEnd;
                while (trimmed > lineStart && text[trimmed - 1] == ' ') trimmed--;

                if (lineN < outCap) {
                    out[lineN].start  = lineStart;
                    out[lineN].len    = trimmed - lineStart;
                    out[lineN].gap    = (uint16_t)(firstLine ? gap : 0);
                    out[lineN].indent = (uint16_t)((firstLine && !firstPara)
                                                   ? paraIndentPx : 0);
                }
                lineN++;
                firstLine = false;

                while (lineEnd < paraEnd && text[lineEnd] == ' ') lineEnd++;
                p = lineEnd;
            }
            firstPara = false;
        }

        i = paraEnd;
        while (i < len && text[i] == '\n') i++;
    }

    return lineN;
}
