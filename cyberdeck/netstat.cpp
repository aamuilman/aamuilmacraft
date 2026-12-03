#include "netstat.h"
#include <stdarg.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static NetStat g_stat[NREQ_COUNT];
static SemaphoreHandle_t g_mx = nullptr;

static const char* kLabels[NREQ_COUNT] = {
    "WI-FI", "TIME", "WEATHER", "TASKS", "STT"
};

void netStatInit() {
    if (!g_mx) g_mx = xSemaphoreCreateMutex();
}

static void lock()   { if (g_mx) xSemaphoreTake(g_mx, portMAX_DELAY); }
static void unlock() { if (g_mx) xSemaphoreGive(g_mx); }

void netStatBegin(NetReq id) {
    if (id >= NREQ_COUNT) return;
    lock();

    g_stat[id].tried = true;
    unlock();
}

static void fill(NetReq id, bool ok, int code, uint32_t ms, uint8_t attempts) {
    NetStat& s = g_stat[id];
    s.tried    = true;
    s.ok       = ok;
    s.code     = code;
    s.ms       = ms;
    s.attempts = attempts;
    s.at       = millis();
    s.detail[0] = 0;
    s.parsed    = false;
}

void netStatOk(NetReq id, int code, uint32_t ms, uint8_t attempts) {
    if (id >= NREQ_COUNT) return;
    lock();
    fill(id, true, code, ms, attempts);
    unlock();
}

void netStatFail(NetReq id, int code, uint32_t ms, uint8_t attempts,
                 const char* why) {
    if (id >= NREQ_COUNT) return;
    lock();
    fill(id, false, code, ms, attempts);
    snprintf(g_stat[id].detail, NETSTAT_DETAIL_MAX, "%s", why ? why : "failed");
    unlock();
}

void netStatParsed(NetReq id, bool parsed) {
    if (id >= NREQ_COUNT) return;
    lock();
    g_stat[id].parsed = parsed;
    unlock();
}

void netStatDetail(NetReq id, const char* fmt, ...) {
    if (id >= NREQ_COUNT || !fmt) return;
    lock();
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_stat[id].detail, NETSTAT_DETAIL_MAX, fmt, ap);
    va_end(ap);
    unlock();
}

NetStat netStatGet(NetReq id) {
    NetStat copy;
    if (id >= NREQ_COUNT) return copy;
    lock();
    copy = g_stat[id];
    unlock();
    return copy;
}

const char* netStatLabel(NetReq id) {
    return (id < NREQ_COUNT) ? kLabels[id] : "?";
}

void netStatAgo(NetReq id, char* buf, size_t n) {
    if (!buf || n == 0) return;
    if (id >= NREQ_COUNT) { snprintf(buf, n, "never"); return; }

    lock();
    const bool tried = g_stat[id].tried;
    const uint32_t at = g_stat[id].at;
    unlock();

    if (!tried) {
        snprintf(buf, n, "never");
        return;
    }

    const uint32_t d = millis() - at;
    if (d < 60000UL)             snprintf(buf, n, "%u s ago", (unsigned)(d / 1000));
    else if (d < 3600000UL)      snprintf(buf, n, "%u min ago", (unsigned)(d / 60000));
    else                         snprintf(buf, n, "%u h ago", (unsigned)(d / 3600000));
}
