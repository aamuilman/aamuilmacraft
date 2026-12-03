#pragma once
#include <Arduino.h>
#include "config.h"

enum NetReq : uint8_t {
    NREQ_WIFI = 0,
    NREQ_TIME,
    NREQ_WEATHER,
    NREQ_TASKS,
    NREQ_STT,
    NREQ_COUNT
};

#define NETSTAT_DETAIL_MAX  48

struct NetStat {
    bool     tried    = false;
    bool     ok       = false;
    int      code     = 0;
    uint8_t  attempts = 0;
    uint32_t ms       = 0;
    uint32_t at       = 0;
    bool     parsed   = false;
    char     detail[NETSTAT_DETAIL_MAX] = {0};
};

void netStatInit();

void netStatBegin(NetReq id);
void netStatOk(NetReq id, int code, uint32_t ms, uint8_t attempts);
void netStatFail(NetReq id, int code, uint32_t ms, uint8_t attempts,
                 const char* why);

void netStatParsed(NetReq id, bool parsed);
void netStatDetail(NetReq id, const char* fmt, ...);

NetStat     netStatGet(NetReq id);
const char* netStatLabel(NetReq id);

void netStatAgo(NetReq id, char* buf, size_t n);
