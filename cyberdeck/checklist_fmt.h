#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>
#include <stdio.h>

#include "config.h"

#ifndef CHECKLIST_FILE_MAX
#error "checklist_fmt.h requires CHECKLIST_* from config.h"
#endif

#define CL_MAX_ITEMS  (CHECKLIST_LIST_MAX * CHECKLIST_ITEM_MAX)

struct ClItem {
    char text[CHECKLIST_TEXT_MAX];
    bool done;
};

struct ClList {
    char     name[CHECKLIST_NAME_MAX];
    uint16_t first;
    uint16_t count;
};

struct ClModel {
    struct ClList lists[CHECKLIST_LIST_MAX];
    struct ClItem items[CL_MAX_ITEMS];
    uint16_t      listCount;
    uint16_t      itemCount;
    int16_t       cur;
    bool          overflow;
};

enum {
    CL_LINE_SKIP = 0,
    CL_LINE_LIST,
    CL_LINE_ITEM,
    CL_LINE_OVERFLOW
};

static inline char* clTrim(char* s) {
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
    size_t n = strlen(s);
    while (n > 0) {
        const char c = s[n - 1];
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') break;
        s[--n] = 0;
    }
    return s;
}

static inline void clUtf8Truncate(char* s, size_t maxBytes) {
    size_t n = strlen(s);
    if (n <= maxBytes) return;
    n = maxBytes;
    while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
    s[n] = 0;
}

static inline void clCopyBounded(char* dst, size_t dstSize, const char* src) {
    char buf[256];
    snprintf(buf, sizeof(buf), "%s", src);
    if (dstSize - 1 < sizeof(buf) - 1) clUtf8Truncate(buf, dstSize - 1);
    snprintf(dst, dstSize, "%s", buf);
}

static inline bool clNameEq(const char* a, const char* b) {
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
        if (ca != cb) return false;
        a++; b++;
    }
    return *a == 0 && *b == 0;
}

static inline void clSanitizeName(char* s) {
    char* t = clTrim(s);
    while (*t == '=') t++;
    t = clTrim(t);
    if (!*t) { strcpy(s, "Untitled"); return; }
    if (t != s) memmove(s, t, strlen(t) + 1);
    clUtf8Truncate(s, CHECKLIST_NAME_MAX - 1);
}

static inline void clReset(struct ClModel* m) {
    m->listCount = 0;
    m->itemCount = 0;
    m->cur       = -1;
    m->overflow  = false;
}

static inline int clFindList(const struct ClModel* m, const char* name) {
    for (int i = 0; i < m->listCount; i++)
        if (clNameEq(m->lists[i].name, name)) return i;
    return -1;
}

static inline int clAddList(struct ClModel* m, const char* name) {
    if (m->listCount >= CHECKLIST_LIST_MAX) { m->overflow = true; return -1; }
    struct ClList* l = &m->lists[m->listCount];
    clCopyBounded(l->name, sizeof(l->name), name);
    clSanitizeName(l->name);
    l->first = m->itemCount;
    l->count = 0;
    m->listCount++;
    return m->listCount - 1;
}

static inline bool clInsertItem(struct ClModel* m, int li, const char* text, bool done) {
    if (li < 0 || li >= m->listCount) return false;
    struct ClList* l = &m->lists[li];
    if (m->itemCount >= CL_MAX_ITEMS || l->count >= CHECKLIST_ITEM_MAX) {
        m->overflow = true;
        return false;
    }

    char buf[CHECKLIST_TEXT_MAX * 2];
    snprintf(buf, sizeof(buf), "%s", text);
    clUtf8Truncate(buf, CHECKLIST_TEXT_MAX - 1);

    const int at = l->first + l->count;
    if (at < m->itemCount)
        memmove(&m->items[at + 1], &m->items[at],
                (size_t)(m->itemCount - at) * sizeof(struct ClItem));

    struct ClItem* it = &m->items[at];
    snprintf(it->text, sizeof(it->text), "%s", buf);
    it->done = done;

    m->itemCount++;
    l->count++;
    for (int i = li + 1; i < m->listCount; i++) m->lists[i].first++;
    return true;
}

static inline bool clDeleteItem(struct ClModel* m, int li, int ii) {
    if (li < 0 || li >= m->listCount) return false;
    struct ClList* l = &m->lists[li];
    if (ii < 0 || ii >= l->count) return false;

    const int at = l->first + ii;
    if (at + 1 < m->itemCount)
        memmove(&m->items[at], &m->items[at + 1],
                (size_t)(m->itemCount - at - 1) * sizeof(struct ClItem));

    m->itemCount--;
    l->count--;
    for (int i = li + 1; i < m->listCount; i++) m->lists[i].first--;
    return true;
}

static inline bool clDeleteList(struct ClModel* m, int li) {
    if (li < 0 || li >= m->listCount) return false;

    const struct ClList* l = &m->lists[li];
    const int first = l->first;
    const int count = l->count;

    if (count > 0 && first + count < m->itemCount)
        memmove(&m->items[first], &m->items[first + count],
                (size_t)(m->itemCount - first - count) * sizeof(struct ClItem));
    m->itemCount -= count;

    for (int i = li; i + 1 < m->listCount; i++) {
        m->lists[i] = m->lists[i + 1];
        m->lists[i].first -= count;
    }
    m->listCount--;

    if      (m->cur == li) m->cur = -1;
    else if (m->cur >  li) m->cur--;
    return true;
}

static inline int clParseLine(struct ClModel* m, char* line) {

    unsigned char* u = (unsigned char*)line;
    if (u[0] == 0xEF && u[1] == 0xBB && u[2] == 0xBF) line += 3;

    char* s = clTrim(line);
    if (!*s) return CL_LINE_SKIP;

    if (s[0] == '=' && s[1] == '=') {
        char name[CHECKLIST_NAME_MAX * 2];
        clCopyBounded(name, sizeof(name), s + 2);

        clSanitizeName(name);

        int li = clFindList(m, name);
        if (li < 0) li = clAddList(m, name);
        if (li < 0) return CL_LINE_OVERFLOW;
        m->cur = (int16_t)li;
        return CL_LINE_LIST;
    }

    bool  done = false;
    char* text = s;
    if (s[0] == '[') {
        if ((s[1] == 'x' || s[1] == 'X') && s[2] == ']') { done = true;  text = s + 3; }
        else if (s[1] == ' ' && s[2] == ']')             { done = false; text = s + 3; }
        else if (s[1] == ']')                            { done = false; text = s + 2; }
    }
    text = clTrim(text);
    if (!*text) return CL_LINE_SKIP;

    if (m->cur < 0) {
        int li = clFindList(m, "Unsorted");
        if (li < 0) li = clAddList(m, "Unsorted");
        if (li < 0) return CL_LINE_OVERFLOW;
        m->cur = (int16_t)li;
    }
    if (!clInsertItem(m, m->cur, text, done)) return CL_LINE_OVERFLOW;
    return CL_LINE_ITEM;
}

static inline int clParseBuffer(struct ClModel* m, const char* buf, size_t len) {
    clReset(m);
    int over = 0;
    char line[256];
    size_t i = 0;
    while (i < len) {
        size_t n = 0;
        while (i < len && buf[i] != '\n' && n < sizeof(line) - 1) line[n++] = buf[i++];
        line[n] = 0;

        while (i < len && buf[i] != '\n') i++;
        if (i < len) i++;
        if (clParseLine(m, line) == CL_LINE_OVERFLOW) over++;
    }
    return over;
}

static inline size_t clSerialize(const struct ClModel* m, char* out, size_t cap) {
    size_t n   = 0;
    char   tmp[CHECKLIST_TEXT_MAX + CHECKLIST_NAME_MAX + 16];

    #define CL_EMIT(...)                                            \
        do {                                                        \
            int k_ = snprintf(tmp, sizeof(tmp), __VA_ARGS__);       \
            if (out && n < cap) {                                   \
                size_t room_ = cap - 1 - n;                         \
                size_t cpy_  = (size_t)k_ < room_ ? (size_t)k_ : room_; \
                memcpy(out + n, tmp, cpy_);                          \
            }                                                       \
            n += (size_t)k_;                                        \
        } while (0)

    for (int i = 0; i < m->listCount; i++) {
        const struct ClList* l = &m->lists[i];
        if (i > 0) CL_EMIT("\n");
        CL_EMIT("== %s\n\n", l->name);
        for (int j = 0; j < l->count; j++) {
            const struct ClItem* it = &m->items[l->first + j];
            CL_EMIT("%s %s\n", it->done ? "[x]" : "[ ]", it->text);
        }
    }
    #undef CL_EMIT

    if (out && cap) out[n < cap ? n : cap - 1] = 0;
    return n;
}

static inline size_t clMeasure(const struct ClModel* m) {
    return clSerialize(m, NULL, 0);
}

static inline size_t clListCost(const char* name, bool first) {
    return (first ? 0 : 1)
         + 3 + strlen(name) + 2;
}

static inline size_t clItemCost(const char* text) {
    return 3 + 1 + strlen(text) + 1;
}
