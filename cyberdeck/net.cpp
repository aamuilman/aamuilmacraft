#include "net.h"
#include "netstat.h"
#include "gfx.h"

#include "hw.h"
#include "voice.h"
#include "notes.h"
#include "checklist.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <NetworkManager.h>
#include <time.h>
#include <string.h>
#include <utility>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "store.h"

static NetState  g_state     = NET_OFF;
static uint32_t  g_connectAt = 0;
static bool      g_timeValid = false;

static volatile bool g_rtcDirty  = false;
static uint32_t      g_rtcWroteAt = 0;
static void applyTz();

static char g_ip[16] = "-";
static int  g_rssi   = 0;

static char g_ssid[WIFI_SSID_MAX] = "";

static SemaphoreHandle_t g_mx = nullptr;

static bool g_wantConnect   = false;
static bool g_wantOff       = false;
static bool g_wantReconnect = false;
static bool g_wantScan      = false;

static bool g_wifiOn = true;

static char     g_scanSsid[WIFI_SCAN_MAX][WIFI_SSID_MAX];
static int8_t   g_scanRssi[WIFI_SCAN_MAX];
static uint8_t  g_scanOpen[WIFI_SCAN_MAX];
static uint8_t  g_scanCount = 0;
static uint32_t g_scanGen   = 0;

static bool g_scanBusy = false;

static bool g_scanFail = false;

static void lock()   { if (g_mx) xSemaphoreTake(g_mx, portMAX_DELAY); }
static void unlock() { if (g_mx) xSemaphoreGive(g_mx); }

NetState netState() { return g_state; }
bool     netOnline() { return g_state == NET_ONLINE; }

String netIP() {
    char buf[sizeof(g_ip)];
    lock();
    snprintf(buf, sizeof(buf), "%s", g_ip);
    unlock();
    return String(buf);
}

int netRSSI() {
    lock();
    const int r = g_rssi;
    unlock();
    return r;
}

String netSSID() {
    char buf[sizeof(g_ssid)];
    lock();
    snprintf(buf, sizeof(buf), "%s", g_ssid);
    unlock();
    return String(buf);
}

void netRequestConnect() {
    lock();
    if (g_wifiOn) {
        g_wantConnect = true;
        g_wantOff     = false;
    }

    g_wantReconnect = false;
    g_wantScan      = false;
    unlock();
}

void netReconnect() {
    lock();
    if (g_wifiOn) {
        g_wantReconnect = true;
        g_wantConnect   = false;
        g_wantOff       = false;
    }
    g_wantScan = false;
    unlock();
}

void netWifiOff() {
    lock();
    g_wantOff       = true;
    g_wantConnect   = false;
    g_wantReconnect = false;
    g_wantScan      = false;
    unlock();
}

bool netWifiEnabled() {
    lock();
    const bool on = g_wifiOn;
    unlock();
    return on;
}

void netWifiEnable(bool on) {
    lock();
    g_wifiOn = on;
    unlock();
    storePutInt("wifi_on", on ? 1 : 0);
    if (on) netRequestConnect();
    else    netWifiOff();
}

void netScanRequest() {
    lock();
    g_wantScan      = true;
    g_wantConnect   = false;
    g_wantOff       = false;
    g_wantReconnect = false;
    unlock();
}

int netScanCount() {
    lock();
    const int n = g_scanCount;
    unlock();
    return n;
}

uint32_t netScanGen() {
    lock();
    const uint32_t g = g_scanGen;
    unlock();
    return g;
}

bool netScanBusy() {
    lock();
    const bool b = g_scanBusy;
    unlock();
    return b;
}

bool netScanFailed() {
    lock();
    const bool f = g_scanFail;
    unlock();
    return f;
}

bool netScanGet(int i, char* ssid, size_t n, int* rssi, bool* open) {
    if (i < 0 || !ssid || n == 0) return false;
    lock();
    const bool ok = (i < g_scanCount);
    if (ok) {
        snprintf(ssid, n, "%s", g_scanSsid[i]);
        if (rssi) *rssi = g_scanRssi[i];
        if (open) *open = (g_scanOpen[i] != 0);
    }
    unlock();
    return ok;
}

static void onWifiEvent(arduino_event_t* e);

void netBegin() {
    netStatInit();
    if (!g_mx) g_mx = xSemaphoreCreateMutex();

    WiFi.persistent(false);
    WiFi.mode(WIFI_OFF);

    WiFi.onEvent((NetworkEventSysCb)onWifiEvent);
    g_state = NET_OFF;

    g_wifiOn = storeGetInt("wifi_on", 1) != 0;
#if NET_WORKER
#else
#endif
}

static char g_failShort[NET_FAIL_SHORT_MAX] = "";

static void failShortSet(const char* why) {
    lock();
    snprintf(g_failShort, sizeof(g_failShort), "%s", why);
    unlock();
}

void netFailReason(char* buf, size_t n) {
    if (!buf || n == 0) return;
    lock();
    snprintf(buf, n, "%s", g_failShort);
    unlock();
}

static void scanAbort() {
    if (!g_scanBusy) return;

    WiFi.scanDelete();
    g_scanBusy = false;
}

static void scanDropRadioIfIdle() {
    if (g_state != NET_ONLINE && g_state != NET_CONNECTING) {
        WiFi.mode(WIFI_OFF);
    }
}

static void scanStart() {

    if (g_scanBusy) return;

    if (!g_wifiOn) {
        return;
    }
    if (g_state == NET_CONNECTING) {

        WiFi.disconnect(true);
        g_state = NET_OFF;
        failShortSet("");
        lock();
        snprintf(g_ip, sizeof(g_ip), "-");
        g_rssi = 0;
        unlock();
    }

    WiFi.setScanTimeout(WIFI_SCAN_TIMEOUT_MS);

    const int16_t r = WiFi.scanNetworks(true);
    if (r == WIFI_SCAN_FAILED) {
        g_scanBusy = false;
        return;
    }

    g_scanBusy = true;
}

static void scanStep() {
    if (!g_scanBusy) return;

    const int16_t n = WiFi.scanComplete();
    if (n == WIFI_SCAN_RUNNING) return;

    g_scanBusy = false;

    if (n < 0) {

        WiFi.scanDelete();
        lock();
        g_scanCount = 0;
        g_scanFail  = true;
        g_scanGen++;
        unlock();
        scanDropRadioIfIdle();
        return;
    }

    const int total = n;
    int kept = 0;

    lock();
    for (int i = 0; i < total; i++) {
        String name = WiFi.SSID(i);

        if (name.isEmpty()) continue;

        char ssid[WIFI_SSID_MAX];
        snprintf(ssid, sizeof(ssid), "%s", name.c_str());
        const int  rssi = WiFi.RSSI(i);
        const bool open = (WiFi.encryptionType(i) == WIFI_AUTH_OPEN);

        int at = -1;
        for (int k = 0; k < kept; k++)
            if (strcmp(g_scanSsid[k], ssid) == 0) { at = k; break; }

        if (at >= 0) {
            if (rssi > g_scanRssi[at]) {
                g_scanRssi[at] = (int8_t)rssi;
                g_scanOpen[at] = open ? 1 : 0;
            }
            continue;
        }
        if (kept >= WIFI_SCAN_MAX) continue;

        snprintf(g_scanSsid[kept], WIFI_SSID_MAX, "%s", ssid);
        g_scanRssi[kept] = (int8_t)rssi;
        g_scanOpen[kept] = open ? 1 : 0;
        kept++;
    }

    for (int a = 1; a < kept; a++) {
        char    s[WIFI_SSID_MAX]; snprintf(s, sizeof(s), "%s", g_scanSsid[a]);
        int8_t  r = g_scanRssi[a];
        uint8_t o = g_scanOpen[a];
        int b = a - 1;
        while (b >= 0 && g_scanRssi[b] < r) {
            snprintf(g_scanSsid[b + 1], WIFI_SSID_MAX, "%s", g_scanSsid[b]);
            g_scanRssi[b + 1] = g_scanRssi[b];
            g_scanOpen[b + 1] = g_scanOpen[b];
            b--;
        }
        snprintf(g_scanSsid[b + 1], WIFI_SSID_MAX, "%s", s);
        g_scanRssi[b + 1] = r;
        g_scanOpen[b + 1] = o;
    }

    g_scanCount = (uint8_t)kept;
    g_scanFail  = false;
    g_scanGen++;
    unlock();

    WiFi.scanDelete();
    scanDropRadioIfIdle();
}

static void wifiOffNow() {

    scanAbort();
    if (g_state == NET_ONLINE || g_state == NET_CONNECTING) {
        WiFi.disconnect(true);
        WiFi.mode(WIFI_OFF);
    }
    g_state = NET_OFF;
    failShortSet("");
    lock();
    snprintf(g_ip, sizeof(g_ip), "-");
    g_rssi = 0;
    unlock();
}

static volatile uint8_t g_discReason = 0;
static volatile bool    g_associated = false;

static const char* wifiReasonText(uint8_t r) {
    switch (r) {
        case 201: return "network not found";
        case 202: return "access denied";
        case 15:  return "handshake failed";
        case 204: return "handshake timed out";
        case 205: return "link lost";
        case 200: return "beacon lost";
        case 2:   return "auth expired";
        default:  return "radio refused";
    }
}

static const char* wifiReasonShort(uint8_t r) {
    switch (r) {
        case 201: return "no network";
        case 202: return "access denied";
        case 15:  return "handshake";
        case 204: return "handshake";
        case 205: return "link lost";
        case 200: return "beacon lost";
        case 2:   return "auth expired";
        default:  return "refused";
    }
}

static bool wifiReasonNamed(uint8_t r) {
    switch (r) {
        case 201: case 202: case 15: case 204: case 205: case 200: case 2:
            return true;
        default:
            return false;
    }
}

static void onWifiEvent(arduino_event_t* e) {
    switch (e->event_id) {
    case ARDUINO_EVENT_WIFI_STA_CONNECTED: {
        const wifi_event_sta_connected_t& c = e->event_info.wifi_sta_connected;
        g_associated = true;
        (void)c;
        break;
    }
    case ARDUINO_EVENT_WIFI_STA_GOT_IP: {
        break;
    }
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED: {
        const wifi_event_sta_disconnected_t& d = e->event_info.wifi_sta_disconnected;

        if (wifiReasonNamed(d.reason) || !wifiReasonNamed(g_discReason))
            g_discReason = d.reason;
        break;
    }
    default:
        break;
    }
}

static void connectNow() {
    String ssid = storeGetStr("ssid", DEFAULT_WIFI_SSID);
    String pass = storeGetStr("pass", DEFAULT_WIFI_PASS);


    failShortSet("");

    lock();
    snprintf(g_ssid, sizeof(g_ssid), "%s", ssid.c_str());
    unlock();
    WiFi.mode(WIFI_STA);

    WiFi.setSleep(false);
    g_associated = false;
    g_discReason = 0;
    WiFi.begin(ssid.c_str(), pass.c_str());
    g_state     = NET_CONNECTING;
    g_connectAt = millis();
    netStatBegin(NREQ_WIFI);
}

static void reconnectNow() {

    scanAbort();
    if (g_state == NET_ONLINE || g_state == NET_CONNECTING) {
        WiFi.disconnect(true);
        WiFi.mode(WIFI_OFF);
    }
    g_state = NET_OFF;
    connectNow();
}

static bool netTimeSync(uint32_t timeoutMs = 8000) {
    if (g_state != NET_ONLINE) return g_timeValid;

    const uint32_t t0 = millis();

    IPAddress warmIp;
    Network.hostByName(NTP_SERVER_1, warmIp);

    int32_t tz = storeGetInt("tz", TIMEZONE_OFFSET);
    applyTz();
    configTime(tz * 3600, TIMEZONE_DST * 3600, NTP_SERVER_1, NTP_SERVER_2);

    struct tm ti;
    uint32_t tw = millis();
    while (millis() - tw < timeoutMs) {
        if (getLocalTime(&ti, 50)) {
            g_timeValid = true;
            g_rtcDirty  = true;
            netStatOk(NREQ_TIME, 0, millis() - t0, 1);
            netStatDetail(NREQ_TIME, "%02d:%02d", ti.tm_hour, ti.tm_min);
            return true;
        }

        delay(200);
    }
    netStatFail(NREQ_TIME, 0, millis() - t0, 1, "ntp no answer");
    return false;
}

static void connectStep() {
    if (g_state != NET_CONNECTING) return;

    if (WiFi.status() == WL_CONNECTED) {
        g_state = NET_ONLINE;
        failShortSet("");
        const String ip = WiFi.localIP().toString();
        lock();
        snprintf(g_ip, sizeof(g_ip), "%s", ip.c_str());
        g_rssi = WiFi.RSSI();
        unlock();
        netStatOk(NREQ_WIFI, 0, millis() - g_connectAt, 1);
        netStatDetail(NREQ_WIFI, "%s", ip.c_str());

        netTimeSync();
    } else if (millis() - g_connectAt > WIFI_CONNECT_TIMEOUT_MS) {
        g_state = NET_FAILED;

        char why[NETSTAT_DETAIL_MAX];
        if (g_associated) {
            snprintf(why, sizeof(why), "linked, no address in %u s",
                     (unsigned)(WIFI_CONNECT_TIMEOUT_MS / 1000));

            failShortSet("no address");
        } else if (g_discReason) {
            snprintf(why, sizeof(why), "%s", wifiReasonText(g_discReason));
            failShortSet(wifiReasonShort(g_discReason));
        } else {
            snprintf(why, sizeof(why), "no connect in %u s",
                     (unsigned)(WIFI_CONNECT_TIMEOUT_MS / 1000));
            failShortSet("no answer");
        }
        netStatFail(NREQ_WIFI, 0, millis() - g_connectAt, 1, why);
        WiFi.disconnect(true);
        WiFi.mode(WIFI_OFF);
        lock();
        snprintf(g_ip, sizeof(g_ip), "-");
        g_rssi = 0;
        unlock();
    }
}

static NetHttpResult doGet(const char* url, String& out, uint32_t timeoutMs, bool followRedirects) {
    NetHttpResult res;
    if (g_state != NET_ONLINE || !url) return res;

    for (int attempt = 0; attempt < 2; attempt++) {
        if (attempt) delay(400);
        uint32_t t0 = millis();

        WiFiClientSecure client;
        client.setInsecure();
        client.setTimeout(timeoutMs / 1000 + 1);

        HTTPClient http;
        http.setTimeout(timeoutMs);
        http.setConnectTimeout(timeoutMs);
        if (followRedirects) http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);

        res.attempts = attempt + 1;
        if (http.begin(client, url)) {
            res.opened = true;
            http.addHeader("User-Agent", "Mozilla/5.0");
            int code = http.GET();
            res.code = code;
            res.ms   = millis() - t0;
            if (code == HTTP_CODE_OK) {
                out = http.getString();
                res.ok = true;
            } else {

            }
            http.end();
        } else {

            res.ms = millis() - t0;
        }
        client.stop();
        if (res.ok) return res;
    }
    return res;
}

static NetHttpResult doPost(const char* url, const uint8_t* body, size_t len,
                            const char* contentType, const char* bearer,
                            String& out, uint32_t timeoutMs) {
    NetHttpResult res;
    if (g_state != NET_ONLINE || !url || !body || !len) return res;

    const uint32_t t0 = millis();
    res.attempts = 1;

    WiFiClientSecure client;
    client.setInsecure();
    client.setTimeout(timeoutMs / 1000 + 1);

    HTTPClient http;
    http.setTimeout(timeoutMs);
    http.setConnectTimeout(timeoutMs);

    if (http.begin(client, url)) {
        res.opened = true;
        http.addHeader("User-Agent", "Mozilla/5.0");
        if (contentType) http.addHeader("Content-Type", contentType);
        if (bearer)      http.addHeader("Authorization", String("Bearer ") + bearer);

        const int code = http.POST((uint8_t*)body, len);
        res.code = code;
        res.ms   = millis() - t0;
        if (code == HTTP_CODE_OK) {
            out = http.getString();
            res.ok = true;
        } else {

            out = http.getString();
            out.replace("\n", " ");
            out.replace("\r", " ");
            out.trim();
        }
        http.end();
    } else {
        res.ms = millis() - t0;
    }
    client.stop();
    return res;
}

void netCodeText(int code, uint32_t timeoutMs, char* buf, size_t n) {
    const unsigned secs = (unsigned)(timeoutMs / 1000);
    switch (code) {
        case HTTPC_ERROR_CONNECTION_REFUSED:  snprintf(buf, n, "connection refused"); break;
        case HTTPC_ERROR_SEND_HEADER_FAILED:  snprintf(buf, n, "headers did not go out"); break;
        case HTTPC_ERROR_SEND_PAYLOAD_FAILED: snprintf(buf, n, "body did not upload in %u s", secs); break;
        case HTTPC_ERROR_NOT_CONNECTED:       snprintf(buf, n, "not connected"); break;
        case HTTPC_ERROR_CONNECTION_LOST:     snprintf(buf, n, "connection lost"); break;
        case HTTPC_ERROR_READ_TIMEOUT:        snprintf(buf, n, "no answer in %u s", secs); break;
        default:                              snprintf(buf, n, "no answer (code %d)", code); break;
    }
}

static void applyTz() {

    const int32_t tz = storeGetInt("tz", TIMEZONE_OFFSET);
    char buf[24];
    snprintf(buf, sizeof(buf), "UTC%+d", (int)(-tz));
    setenv("TZ", buf, 1);
    tzset();
}

void netTimeSeed() {
    applyTz();

    const time_t sysNow = time(nullptr);
    if (sysNow >= (time_t)RTC_MIN_EPOCH) {
        g_timeValid = true;
        return;
    }

    struct tm rtc;
    const int st = hwRtcRead(&rtc);
    if (st == RTC_OK) {
        rtc.tm_isdst = -1;
        const time_t t = mktime(&rtc);
        if (t > (time_t)RTC_MIN_EPOCH) {
            struct timeval tv = { t, 0 };
            settimeofday(&tv, nullptr);
            g_timeValid = true;
            return;
        }
    }
}

void netTimeTick() {

    if (!g_timeValid) return;

    const uint32_t now = millis();
    if (!g_rtcDirty && now - g_rtcWroteAt < RTC_WRITE_PERIOD_MS) return;

    struct tm ti;
    if (!getLocalTime(&ti, 5)) return;
    if (!hwRtcWrite(ti)) return;

    g_rtcDirty  = false;
    g_rtcWroteAt = now;
}

bool netTimeValid() { return g_timeValid; }

bool netLocalNow(struct tm* out) {
    return getLocalTime(out, 20);
}

void netFormatTime(char* buf, size_t n) {
    struct tm ti;
    if (netTimeValid() && netLocalNow(&ti)) snprintf(buf, n, "%02d:%02d", ti.tm_hour, ti.tm_min);
    else                                    snprintf(buf, n, "--:--");
}

void netFormatWeekday(char* buf, size_t n) {
    static const char* names[] = {"Sunday", "Monday", "Tuesday", "Wednesday",
                                  "Thursday", "Friday", "Saturday"};
    struct tm ti;
    if (netTimeValid() && netLocalNow(&ti) && ti.tm_wday >= 0 && ti.tm_wday < 7)
        snprintf(buf, n, "%s", names[ti.tm_wday]);
    else
        snprintf(buf, n, "---");
}

static const char* kMonShort[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                  "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
static const char* kDayShort[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};

void netFormatWeekdayOf(const char* isoDate, char* buf, size_t n) {
    if (!isoDate || strlen(isoDate) < 10) { snprintf(buf, n, "---"); return; }

    struct tm ti = {0};
    ti.tm_year  = (isoDate[0] - '0') * 1000 + (isoDate[1] - '0') * 100 +
                  (isoDate[2] - '0') * 10   + (isoDate[3] - '0') - 1900;
    ti.tm_mon   = (isoDate[5] - '0') * 10 + (isoDate[6] - '0') - 1;
    ti.tm_mday  = (isoDate[8] - '0') * 10 + (isoDate[9] - '0');
    ti.tm_hour  = 12;
    ti.tm_isdst = -1;

    if (mktime(&ti) == (time_t)-1 || ti.tm_wday < 0 || ti.tm_wday > 6) {
        snprintf(buf, n, "---");
        return;
    }
    snprintf(buf, n, "%s", kDayShort[ti.tm_wday]);
}

void netFormatDayMonth(char* buf, size_t n) {
    struct tm ti;
    if (netTimeValid() && netLocalNow(&ti) && ti.tm_mon >= 0 && ti.tm_mon < 12)
        snprintf(buf, n, "%d %s", ti.tm_mday, kMonShort[ti.tm_mon]);
    else
        snprintf(buf, n, "---");
}

void netFormatDateISO(char* buf, size_t n) {
    struct tm ti;
    if (netTimeValid() && netLocalNow(&ti))
        snprintf(buf, n, "%04d-%02d-%02d", ti.tm_year + 1900, ti.tm_mon + 1, ti.tm_mday);
    else if (n)
        buf[0] = 0;
}

void netFormatStamp(char* buf, size_t n) {
    struct tm ti;
    if (netTimeValid() && netLocalNow(&ti))
        snprintf(buf, n, "%04d-%02d-%02d_%02d%02d",
                 ti.tm_year + 1900, ti.tm_mon + 1, ti.tm_mday, ti.tm_hour, ti.tm_min);
    else
        buf[0] = 0;
}

void netFormatStampLabel(const char* stamp, char* buf, size_t n) {
    buf[0] = 0;
    if (!stamp || strlen(stamp) != 15) return;
    if (stamp[4] != '-' || stamp[7] != '-' || stamp[10] != '_') return;

    static const uint8_t kDigitAt[] = {0, 1, 2, 3, 5, 6, 8, 9, 11, 12, 13, 14};
    for (uint8_t i = 0; i < sizeof(kDigitAt); i++) {
        char c = stamp[kDigitAt[i]];
        if (c < '0' || c > '9') return;
    }

    int mon = (stamp[5] - '0') * 10 + (stamp[6] - '0');
    if (mon < 1 || mon > 12) return;

    snprintf(buf, n, "%d %s %c%c:%c%c",
             (stamp[8] - '0') * 10 + (stamp[9] - '0'), kMonShort[mon - 1],
             stamp[11], stamp[12], stamp[13], stamp[14]);
}

enum JobState : uint8_t { JOB_FREE = 0, JOB_RUNNING, JOB_DONE };

struct NetJob {
    bool        post            = false;
    const char* url             = nullptr;
    uint32_t    timeoutMs       = 0;
    bool        followRedirects = false;
    uint8_t*    body            = nullptr;
    size_t      len             = 0;
    char        contentType[80] = {0};
    char        bearer[96]      = {0};
};

static NetJob        g_job;
static JobState      g_jobState = JOB_FREE;
static NetHttpResult g_jobRes;
static String        g_jobBody;
static uint32_t      g_jobDoneAt = 0;

#define NET_RESULT_TTL_MS 30000UL

static void flushStaleLocked() {
    if (g_jobState != JOB_DONE) return;
    if (millis() - g_jobDoneAt <= NET_RESULT_TTL_MS) return;
    g_jobRes   = NetHttpResult();
    g_jobBody  = String();
    g_jobState = JOB_FREE;
}

static void runJob() {
    NetJob job;
    lock();
    if (g_jobState != JOB_RUNNING) { unlock(); return; }
    job = g_job;
    unlock();

    String body;
    NetHttpResult res;
    if (job.post) res = doPost(job.url, job.body, job.len, job.contentType,
                               job.bearer, body, job.timeoutMs);
    else          res = doGet(job.url, body, job.timeoutMs, job.followRedirects);

    if (job.body) free(job.body);

    lock();
    g_jobRes    = res;
    g_jobBody   = std::move(body);
    g_jobDoneAt = millis();
    g_jobState  = JOB_DONE;
    unlock();
}

static void netWorker(void*) {

    for (;;) {
        bool wantConnect = false, wantOff = false, wantReconnect = false, wantScan = false;
        lock();
        wantConnect   = g_wantConnect;
        wantOff       = g_wantOff;
        wantReconnect = g_wantReconnect;
        wantScan      = g_wantScan;
        g_wantConnect = g_wantOff = g_wantReconnect = g_wantScan = false;
        unlock();

        if (wantOff)            wifiOffNow();
        else if (wantReconnect) reconnectNow();
        else if (wantConnect && g_state != NET_CONNECTING && g_state != NET_ONLINE)
            connectNow();
        else if (wantScan)      scanStart();

        connectStep();
        scanStep();
        runJob();

        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

void netWorkerStart() {
#if NET_WORKER

    xTaskCreatePinnedToCore(netWorker, "net", NET_TASK_STACK,
                            nullptr, NET_TASK_PRIO, nullptr, NET_TASK_CORE);
#endif
}

bool netGetStart(const char* url, uint32_t timeoutMs, bool followRedirects) {
    if (!url) return false;
#if NET_WORKER
    lock();
    flushStaleLocked();
    if (g_jobState != JOB_FREE) { unlock(); return false; }
    g_job = NetJob();
    g_job.post            = false;
    g_job.url             = url;
    g_job.timeoutMs       = timeoutMs;
    g_job.followRedirects = followRedirects;
    g_jobState            = JOB_RUNNING;
    unlock();
    return true;
#else

    String body;
    const NetHttpResult res = doGet(url, body, timeoutMs, followRedirects);
    lock();
    g_jobRes   = res;
    g_jobBody  = std::move(body);
    g_jobState = JOB_DONE;
    unlock();
    return true;
#endif
}

bool netPostStart(const char* url, const uint8_t* body, size_t len,
                  const char* contentType, const char* bearer, uint32_t timeoutMs) {
    if (!url || !body || !len) return false;
#if NET_WORKER
    lock();
    flushStaleLocked();
    if (g_jobState != JOB_FREE) { unlock(); return false; }
    g_job = NetJob();
    g_job.post      = true;
    g_job.url       = url;
    g_job.timeoutMs = timeoutMs;
    g_job.body      = (uint8_t*)body;
    g_job.len       = len;
    if (contentType) snprintf(g_job.contentType, sizeof(g_job.contentType), "%s", contentType);

    if (bearer)      snprintf(g_job.bearer, sizeof(g_job.bearer), "%s", bearer);
    g_jobState      = JOB_RUNNING;
    unlock();
    return true;
#else
    String out;
    const NetHttpResult res = doPost(url, body, len, contentType, bearer, out, timeoutMs);
    free((void*)body);
    lock();
    g_jobRes   = res;
    g_jobBody  = std::move(out);
    g_jobState = JOB_DONE;
    unlock();
    return true;
#endif
}

bool netTake(NetHttpResult& r, String& out) {
    lock();
    if (g_jobState != JOB_DONE) { unlock(); return false; }
    r = g_jobRes;
    out = std::move(g_jobBody);
    g_jobRes   = NetHttpResult();
    g_jobState = JOB_FREE;
    unlock();
    return true;
}

#if !NET_WORKER
void netTick() {
    bool wantConnect = false, wantOff = false, wantReconnect = false, wantScan = false;
    lock();
    wantConnect   = g_wantConnect;
    wantOff       = g_wantOff;
    wantReconnect = g_wantReconnect;
    wantScan      = g_wantScan;
    g_wantConnect = g_wantOff = g_wantReconnect = g_wantScan = false;
    unlock();

    if (wantOff)            wifiOffNow();
    else if (wantReconnect) reconnectNow();
    else if (wantConnect && g_state != NET_CONNECTING && g_state != NET_ONLINE)
        connectNow();
    else if (wantScan)      scanStart();

    connectStep();

    scanStep();
}
#endif

