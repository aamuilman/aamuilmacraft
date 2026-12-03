#include "data.h"
#include "net.h"
#include "netstat.h"
#include "store.h"
#include "ui.h"

#include <ArduinoJson.h>
#include <SD_MMC.h>
#include <string.h>
#include <time.h>

static WeatherData g_weather;
static DataState   g_state = DATA_IDLE;
static bool        g_wantRefresh = false;
static uint32_t    g_stateAt = 0;

static char        g_todoUrl[TODOIST_URL_MAX] = {0};
static bool        g_todoUrlLoaded = false;

static const int MAX_TASKS = 64;
static TaskItem   g_allTasks[MAX_TASKS];
static int        g_allCount = 0;
static TaskItem   g_shown[TODO_MAX_SHOWN];
static int        g_shownCount = 0;

static TaskItem   g_agenda[MAX_TASKS];
static int        g_agendaCount = 0;

static bool       g_tasksFetched = false;

static bool todoistUrlLoad() {
    if (g_todoUrlLoaded) return g_todoUrl[0] != 0;
    g_todoUrlLoaded = true;

    File f = SD_MMC.open(TODOIST_URL_PATH, FILE_READ);
    if (!f) return false;

    size_t n = f.readBytes(g_todoUrl, sizeof(g_todoUrl) - 1);
    f.close();
    g_todoUrl[n] = 0;

    char* s = g_todoUrl;
    while (*s == ' ' || *s == '\t') s++;

    char* e = s + strlen(s);
    while (e > s) {
        const char c = e[-1];
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') break;
        *--e = 0;
    }

    char* nl = strpbrk(s, "\r\n");
    if (nl) *nl = 0;

    if (s != g_todoUrl) memmove(g_todoUrl, s, strlen(s) + 1);
    if (strncmp(g_todoUrl, "http", 4) != 0) {
        g_todoUrl[0] = 0;
        return false;
    }
    return g_todoUrl[0] != 0;
}

DataState dataState()        { return g_state; }

bool dataWeatherReady() { return g_weather.valid; }
bool dataTasksFetched() { return g_tasksFetched; }
bool dataTodoistConfigured() { return todoistUrlLoad(); }

const WeatherData& dataWeather() {
    return g_weather;
}

int dataTaskCount() { return g_shownCount; }

const TaskItem& dataTask(int index) {
    if (index < 0) index = 0;
    if (index >= g_shownCount) index = (g_shownCount > 0) ? g_shownCount - 1 : 0;
    return g_shown[index];
}

int dataAgendaCount() { return g_agendaCount; }

const TaskItem& dataAgenda(int index) {
    if (index < 0) index = 0;
    if (index >= g_agendaCount) index = (g_agendaCount > 0) ? g_agendaCount - 1 : 0;
    return g_agenda[index];
}

const char* dataStatusText() {
    switch (g_state) {
        case DATA_IDLE:      return "not loaded yet";
        case DATA_WIFI_WAIT: return "connecting to wi-fi";
        case DATA_WEATHER:
        case DATA_WEATHER_WAIT: return "fetching weather";
        case DATA_TASKS:
        case DATA_TASKS_WAIT:   return "fetching tasks";
        case DATA_ERROR:     return "no connection";
        default:             return "";
    }
}

bool dataLoading() {
    switch (g_state) {
        case DATA_WIFI_WAIT:
        case DATA_WEATHER:
        case DATA_WEATHER_WAIT:
        case DATA_TASKS:
        case DATA_TASKS_WAIT:
            return true;
        default:
            return false;
    }
}

void dataRequestRefresh() {
    if (dataLoading()) return;
    g_wantRefresh = true;
    g_state = DATA_IDLE;
}

static void whyFromResult(const NetHttpResult& r, uint32_t timeoutMs, char* buf, size_t n) {
    if (!r.opened)          snprintf(buf, n, "connection failed");
    else if (r.code <= 0)   netCodeText(r.code, timeoutMs, buf, n);
    else                    snprintf(buf, n, "http %d", r.code);
}

static bool weatherStart() {

    static char url[400];
    const String lat = storeGetStr(NVS_WX_LAT, DEFAULT_WEATHER_LAT);
    const String lon = storeGetStr(NVS_WX_LON, DEFAULT_WEATHER_LON);
    snprintf(url, sizeof(url), "%s%s&longitude=%s%s",
             WEATHER_URL_HEAD, lat.c_str(), lon.c_str(), WEATHER_URL_QUERY);

    netStatBegin(NREQ_WEATHER);
    return netGetStart(url, WEATHER_TIMEOUT_MS);
}

static void weatherFinish(const NetHttpResult& r, const String& body) {
    if (!r.ok) {
        char why[NETSTAT_DETAIL_MAX];
        whyFromResult(r, WEATHER_TIMEOUT_MS, why, sizeof(why));
        netStatFail(NREQ_WEATHER, r.code, r.ms, r.attempts, why);
        return;
    }
    netStatOk(NREQ_WEATHER, r.code, r.ms, r.attempts);

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, body);
    if (err) {
        char why[NETSTAT_DETAIL_MAX];
        snprintf(why, sizeof(why), "json: %s", err.c_str());
        netStatFail(NREQ_WEATHER, r.code, r.ms, r.attempts, why);
        return;
    }

    JsonObject daily = doc["daily"];
    if (daily.isNull()) {
        netStatFail(NREQ_WEATHER, r.code, r.ms, r.attempts, "no daily in answer");
        return;
    }

    g_weather.tempYesterday = (int)lroundf(daily["temperature_2m_max"][0].as<float>());
    g_weather.tempToday     = (int)lroundf(daily["temperature_2m_max"][1].as<float>());
    g_weather.tempTodayMin  = (int)lroundf(daily["temperature_2m_min"][1].as<float>());
    g_weather.codeToday     = daily["weather_code"][1].as<int>();
    g_weather.precipSum     = daily["precipitation_sum"][1].as<float>();
    g_weather.precipProb    = daily["precipitation_probability_max"][1].as<int>();
    g_weather.windMax       = daily["wind_speed_10m_max"][1].as<float>();

    g_weather.uvIndexMax    = daily["uv_index_max"][1].as<int>();

    String sr = daily["sunrise"][1].as<String>();
    String ss = daily["sunset"][1].as<String>();
    if (sr.length() >= 16) snprintf(g_weather.sunrise, sizeof(g_weather.sunrise), "%s", sr.substring(11, 16).c_str());
    if (ss.length() >= 16) snprintf(g_weather.sunset,  sizeof(g_weather.sunset),  "%s", ss.substring(11, 16).c_str());

    for (int d = 0; d < WEATHER_FORECAST_DAYS; d++) {
        const int i = 2 + d;
        DayForecast& f = g_weather.next[d];

        f.tMax       = (int)lroundf(daily["temperature_2m_max"][i].as<float>());
        f.tMin       = (int)lroundf(daily["temperature_2m_min"][i].as<float>());
        f.code       = daily["weather_code"][i].as<int>();
        f.precipProb = daily["precipitation_probability_max"][i].as<int>();
        f.windMax    = daily["wind_speed_10m_max"][i].as<float>();

        String iso = daily["time"][i].as<String>();
        char wd[8] = {0};
        netFormatWeekdayOf(iso.c_str(), wd, sizeof(wd));
        if (iso.length() >= 10)
            snprintf(f.label, sizeof(f.label), "%s %d", wd, iso.substring(8, 10).toInt());
        else
            snprintf(f.label, sizeof(f.label), "%s", wd);
    }

    JsonObject cur = doc["current"];
    if (!cur.isNull()) {
        g_weather.tempNow = (int)lroundf(cur["temperature_2m"].as<float>());
    } else {
        g_weather.tempNow = g_weather.tempToday;
    }

    g_weather.valid = true;

    netStatParsed(NREQ_WEATHER, true);

    netStatDetail(NREQ_WEATHER, "%d C now, %d days ahead", g_weather.tempNow,
                  WEATHER_FORECAST_DAYS);
}

template <int N>
static const char* pickByDay(const char* const (&v)[N]) {
    int doy = 0;
    struct tm ti;
    if (netTimeValid() && netLocalNow(&ti)) {
        doy = ti.tm_yday;
        if (doy < 0) doy = 0;
    }
    return v[doy % N];
}

static bool isRainCode(int c) {
    return (c >= 51 && c <= 67) || (c >= 80 && c <= 82);
}
static bool isSnowCode(int c) {
    return (c >= 71 && c <= 77) || c == 85 || c == 86;
}
static bool isStormCode(int c) {
    return c >= 95;
}

static bool isFreezingCode(int c) {
    return c == 56 || c == 57 || c == 66 || c == 67;
}

static const char* adviceFor(const WeatherData& w) {
    const int   t    = w.tempNow;
    const float wind = w.windMax;
    const int   uv   = w.uvIndexMax;

    const bool snow = isSnowCode(w.codeToday);
    const bool wet  = isRainCode(w.codeToday);

    const bool rain = wet || (w.precipProb >= 60 && !snow);

    const bool icy = isFreezingCode(w.codeToday) || (wet && t >= -5 && t <= 2);

    static const char* kStorm[] = {
        "Lightning wildin'. Stay inside if you can.",
        "Sky is angry. Hood up & watch for lightning.",
        "Thunder run. Waterproofs on & zip up.",
    };
    static const char* kBrolly[] = {
        "Windy + wet. Hood up, skip the brolly.",
        "Stormy vibes. Raincoat beat umbrella today.",
        "Wind will rip your brolly. Waterproofs on.",
    };
    static const char* kSnowCold[] = {
        "Snow + brick cold. Heavy boots & beanie.",
        "Full winter lock-in. Puffer + thermal layers.",
    };
    static const char* kBlizzard[] = {
        "Blizzard out. Puffer + storm hood on.",
        "Snow coming sideways. Face covered.",
    };
    static const char* kSlush[] = {
        "Cold & soggy. Waterproof boots + brolly.",
        "Gross slush out. Beaters & warm socks.",
        "Wet freezing mess. Bundle up + grab umbrella.",
    };
    static const char* kBiting[] = {
        "Wind is biting. Heavy puffer & hood up.",
        "Mad chilly wind. Scarf + windproof jacket.",
        "Freezing breeze. Zip up, don't get sick.",
    };
    static const char* kHeatUv[] = {
        "Sun's blazing. SPF, shades & iced coffee.",
        "High UV bake. Tank top & sunscreen, stat.",
        "Melting outside. Shorts + SPF 50 only.",
    };
    static const char* kMildUv[] = {
        "Feels mild, but UV's nuts. Slap on SPF.",
        "Fake cool weather. UV is high, wear shades.",
        "Crisp but sunny. Hat + sunscreen a must.",
    };
    static const char* kIcy[] = {
        "Streets icy. Boots with grip, don't slip.",
    };
    static const char* kSnow[] = {
        "Snowing hard. Scarf up, homie.",
    };
    static const char* kRain[] = {
        "Pissing down. Grab a brolly.",
        "Wet out there. Pack the umbrella.",
    };
    static const char* kUv[] = {
        "UV is crazy. Slap on SPF & shades.",
        "Sun's roasting. Cap and shades, stat.",
        "Sunscreen check. Don't get fried, fam.",
    };
    static const char* kArctic[] = {
        "Arctic mode. Bundle up.",
    };
    static const char* kBrick[] = {
        "Brick outside. Puffer on, no cap.",
    };
    static const char* kSubZero[] = {
        "Sub-zero vibe. Beanie & gloves time.",
    };
    static const char* kHot[] = {
        "It's hot af. Hydrate or die-drate.",
    };
    static const char* kBaking[] = {
        "Baking out. Shorts & tee only.",
    };
    static const char* kNice[] = {
        "10/10 outside. Flex your best fit.",
        "Weather's valid. Tee & shades on.",
    };
    static const char* kBreezy[] = {
        "Breezy af. Toss on a windbreaker.",
    };
    static const char* kHoodie[] = {
        "Hoodie weather. Stay warm.",
        "Crisp air. A light layer will do.",
    };
    static const char* kChilly[] = {
        "Chilly outside. Jacket required.",
        "Cold snap. Coat & scarf on.",
    };

    if (isStormCode(w.codeToday))   return pickByDay(kStorm);
    if (rain && wind >= 14.0f)      return pickByDay(kBrolly);
    if (snow && t < -10)            return pickByDay(kSnowCold);

    if (snow && wind >= 14.0f)      return pickByDay(kBlizzard);

    if (icy)                        return pickByDay(kIcy);
    if (rain && t <= 5)             return pickByDay(kSlush);
    if (t < 5 && wind >= 9.0f)      return pickByDay(kBiting);
    if (t > 28 && uv >= 8)          return pickByDay(kHeatUv);
    if (t >= 18 && t <= 28 && uv >= 8) return pickByDay(kMildUv);

    if (snow)                       return pickByDay(kSnow);
    if (rain)                       return pickByDay(kRain);
    if (uv >= 8)                    return pickByDay(kUv);

    if (t < -15)                    return pickByDay(kArctic);
    if (t < -10)                    return pickByDay(kBrick);
    if (t < 0)                      return pickByDay(kSubZero);
    if (t >= 29)                    return pickByDay(kHot);
    if (t >= 26)                    return pickByDay(kBaking);
    if (t >= 18)                    return pickByDay(kNice);
    if (t >= 10)                    return (wind >= 6.0f) ? pickByDay(kBreezy)
                                                          : pickByDay(kHoodie);

    return pickByDay(kChilly);
}

const char* dataWeatherAdvice() {
    if (!dataWeatherReady()) return "no forecast yet";
    return adviceFor(dataWeather());
}

static const char* kMonths[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                  "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

static void formatTaskDay(int32_t ymd, int32_t todayNum, char* out, size_t n) {
    if (ymd == todayNum) { snprintf(out, n, "Today"); return; }
    const int m = (int)((ymd / 100) % 100);
    const int d = (int)(ymd % 100);
    if (m < 1 || m > 12) { out[0] = '\0'; return; }
    snprintf(out, n, "%d %s", d, kMonths[m - 1]);
}

static bool tasksStart() {
    netStatBegin(NREQ_TASKS);
    return netGetStart(g_todoUrl, TODOIST_TIMEOUT_MS, true);
}

static void tasksFinish(const NetHttpResult& r, const String& body) {
    if (!r.ok) {
        char why[NETSTAT_DETAIL_MAX];
        whyFromResult(r, WEATHER_TIMEOUT_MS, why, sizeof(why));
        netStatFail(NREQ_TASKS, r.code, r.ms, r.attempts, why);

        return;
    }
    netStatOk(NREQ_TASKS, r.code, r.ms, r.attempts);

    if (body.indexOf("BEGIN:VCALENDAR") < 0) {
        netStatFail(NREQ_TASKS, r.code, r.ms, r.attempts, "not an ical answer");
        return;
    }
    g_tasksFetched = true;

    char todayISO[16] = {0};
    netFormatDateISO(todayISO, sizeof(todayISO));
    String todayYMD = String(todayISO);
    todayYMD.replace("-", "");

    const int32_t todayNum = (int32_t)todayYMD.toInt();

    int32_t tz = storeGetInt("tz", TIMEZONE_OFFSET);

    g_allCount = 0;
    String summary, eventDate, eventTime;
    int eventMins = 1440;
    bool inEvent = false;

    int pos = 0;
    while (pos < (int)body.length()) {
        int nl = body.indexOf('\n', pos);
        if (nl < 0) nl = body.length();
        String line = body.substring(pos, nl);
        line.trim();
        pos = nl + 1;

        if (line.startsWith("BEGIN:VEVENT")) {
            inEvent = true; summary = ""; eventDate = ""; eventTime = ""; eventMins = 1440;
        } else if (line.startsWith("SUMMARY:") && inEvent) {
            summary = line.substring(8);
        } else if (line.startsWith("DTSTART") && inEvent) {
            int colon = line.indexOf(':');
            if (colon >= 0) {
                String val = line.substring(colon + 1);
                if (val.length() >= 8) eventDate = val.substring(0, 8);
                int tp = val.indexOf('T');
                if (tp >= 0 && val.length() >= tp + 5) {
                    int h = val.substring(tp + 1, tp + 3).toInt();
                    int m = val.substring(tp + 3, tp + 5).toInt();
                    h = (h + (int)tz + 24) % 24;
                    eventMins = h * 60 + m;
                    char tb[8];
                    snprintf(tb, sizeof(tb), "%02d:%02d", h, m);
                    eventTime = tb;
                }
            }
        } else if (line.startsWith("END:VEVENT") && inEvent) {
            inEvent = false;

            if (summary.length() > 0 && g_allCount < MAX_TASKS) {
                TaskItem& t  = g_allTasks[g_allCount++];
                t.title     = summary;
                t.timeLabel = eventTime;
                t.minutes   = eventMins;

                t.dateNum   = (eventDate.length() >= 8) ? (int32_t)eventDate.toInt()
                                                        : todayNum;
            }
        }
    }

    for (int i = 0; i < g_allCount - 1; i++) {
        for (int j = 0; j < g_allCount - 1 - i; j++) {
            const TaskItem& a = g_allTasks[j];
            const TaskItem& b = g_allTasks[j + 1];
            if (a.dateNum > b.dateNum ||
                (a.dateNum == b.dateNum && a.minutes > b.minutes)) {
                TaskItem t = g_allTasks[j];
                g_allTasks[j] = g_allTasks[j + 1];
                g_allTasks[j + 1] = t;
            }
        }
    }

    g_shownCount  = 0;
    g_agendaCount = 0;
    int todayCount = 0;

    for (int i = 0; i < g_allCount; i++) {
        const TaskItem& t = g_allTasks[i];
        if (t.dateNum == todayNum) todayCount++;
        if (t.dateNum < todayNum) continue;

        if (g_agendaCount < MAX_TASKS) {
            TaskItem& a = g_agenda[g_agendaCount++];
            a = t;
            formatTaskDay(a.dateNum, todayNum, a.day, sizeof(a.day));
        }
        if (t.dateNum == todayNum && g_shownCount < TODO_MAX_SHOWN)
            g_shown[g_shownCount++] = t;
    }

    netStatParsed(NREQ_TASKS, true);
    netStatDetail(NREQ_TASKS, "%d events, %d today, %d agenda",
                  g_allCount, todayCount, g_agendaCount);
}

static bool dataMayUseNet() {

    if (!netWifiEnabled()) return false;

    static bool     wasBusy    = false;
    static uint32_t quietSince = 0;

    if (uiRealtimeBusy()) {
        wasBusy    = true;
        quietSince = 0;
        return false;
    }
    if (!wasBusy) return true;

    const uint32_t now = millis();
    if (quietSince == 0) quietSince = now;
    if (now - quietSince < DATA_NET_QUIET_MS) return false;

    wasBusy    = false;
    quietSince = 0;
    return true;
}

void dataTick() {

    static uint32_t lastDone = 0;
    if (g_state == DATA_READY && millis() - lastDone > 15UL * 60UL * 1000UL) {

        if (dataMayUseNet()) dataRequestRefresh();
    }

    switch (g_state) {
        case DATA_IDLE:
            if (!g_wantRefresh) return;

            if (!dataMayUseNet()) return;
            if (netOnline()) {
                g_state = DATA_WEATHER;
            } else {
                netRequestConnect();
                g_state = DATA_WIFI_WAIT;
            }
            g_stateAt = millis();
            break;

        case DATA_WIFI_WAIT:
            if (netOnline()) {
                g_state = DATA_WEATHER;
                g_stateAt = millis();
            } else if (netState() == NET_FAILED) {
                g_state = DATA_ERROR;
                g_wantRefresh = false;
            } else if (millis() - g_stateAt > WIFI_CONNECT_TIMEOUT_MS + 2000) {
                g_state = DATA_ERROR;
                g_wantRefresh = false;
            }
            break;

        case DATA_WEATHER:
            if (weatherStart()) {
                g_state = DATA_WEATHER_WAIT;
                g_stateAt = millis();
            } else if (millis() - g_stateAt > DATA_REQ_EXTRA_MS) {

                netStatFail(NREQ_WEATHER, 0, millis() - g_stateAt, 1, "network busy");
                g_state = DATA_TASKS;
                g_stateAt = millis();
            }
            break;

        case DATA_WEATHER_WAIT: {
            NetHttpResult r;
            String body;
            if (netTake(r, body)) {
                weatherFinish(r, body);
                g_state = DATA_TASKS;
                g_stateAt = millis();
            } else if (millis() - g_stateAt > WEATHER_TIMEOUT_MS + DATA_REQ_EXTRA_MS) {

                netStatFail(NREQ_WEATHER, 0, millis() - g_stateAt, 1, "no answer from net task");
                g_state = DATA_TASKS;
                g_stateAt = millis();
            }
            break;
        }

        case DATA_TASKS:
            if (!todoistUrlLoad()) {
                netStatFail(NREQ_TASKS, 0, 0, 0, "no todoist link");
                g_state = DATA_READY;
                g_wantRefresh = false;
                lastDone = millis();
                netWifiOff();
            } else if (tasksStart()) {
                g_state = DATA_TASKS_WAIT;
                g_stateAt = millis();
            } else if (millis() - g_stateAt > DATA_REQ_EXTRA_MS) {
                netStatFail(NREQ_TASKS, 0, millis() - g_stateAt, 1, "network busy");
                g_state = DATA_READY;
                g_wantRefresh = false;
                lastDone = millis();
                netWifiOff();
            }
            break;

        case DATA_TASKS_WAIT: {
            NetHttpResult r;
            String body;
            if (netTake(r, body)) {
                tasksFinish(r, body);
                g_state = DATA_READY;
                g_wantRefresh = false;
                lastDone = millis();

                netWifiOff();
            } else if (millis() - g_stateAt > TODOIST_TIMEOUT_MS + DATA_REQ_EXTRA_MS) {
                netStatFail(NREQ_TASKS, 0, millis() - g_stateAt, 1, "no answer from net task");
                g_state = DATA_READY;
                g_wantRefresh = false;
                lastDone = millis();
                netWifiOff();
            }
            break;
        }

        case DATA_READY:
        case DATA_ERROR:
        default:
            break;
    }
}

