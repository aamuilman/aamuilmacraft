#pragma once
#include <Arduino.h>
#include <time.h>
#include "config.h"

enum NetState : uint8_t {
    NET_OFF = 0,
    NET_CONNECTING,
    NET_ONLINE,
    NET_FAILED
};

void    netBegin();

void    netRequestConnect();
void    netReconnect();
void    netWifiOff();

bool    netWifiEnabled();
void    netWifiEnable(bool on);

void    netFailReason(char* buf, size_t n);

void     netScanRequest();
int      netScanCount();
bool     netScanGet(int i, char* ssid, size_t n, int* rssi, bool* open);
bool     netScanBusy();
bool     netScanFailed();
uint32_t netScanGen();

#if !NET_WORKER
void    netTick();
#endif

NetState netState();
bool     netOnline();

String   netIP();
int      netRSSI();

String   netSSID();

bool netTimeValid();

bool netLocalNow(struct tm* out);

void netTimeSeed();

void netTimeTick();

void netFormatTime(char* buf, size_t n);
void netFormatWeekday(char* buf, size_t n);
void netFormatDayMonth(char* buf, size_t n);

void netFormatWeekdayOf(const char* isoDate, char* buf, size_t n);
void netFormatDateISO(char* buf, size_t n);

void netFormatStamp(char* buf, size_t n);

void netFormatStampLabel(const char* stamp, char* buf, size_t n);

struct NetHttpResult {
    bool     ok       = false;
    int      code     = 0;
    uint8_t  attempts = 0;
    uint32_t ms       = 0;
    bool     opened   = false;
};

void netCodeText(int code, uint32_t timeoutMs, char* buf, size_t n);

bool netGetStart(const char* url, uint32_t timeoutMs, bool followRedirects = false);

bool netPostStart(const char* url, const uint8_t* body, size_t len,
                  const char* contentType, const char* bearer, uint32_t timeoutMs);

bool netTake(NetHttpResult& r, String& out);

void netWorkerStart();
