#include "voice.h"
#include "gfx.h"
#include "hw.h"
#include "net.h"
#include "netstat.h"
#include "data.h"
#include "ui.h"
#include "es8311.h"
#include "dotmatrix.h"
#include "plate.h"

#include <SD_MMC.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <esp_heap_caps.h>
#include <driver/i2s_std.h>
#include <string.h>
#include <math.h>

static VoiceScreen g_scr      = VSCR_LIST;
static bool        g_exit     = false;
static bool        g_dirty    = true;
static bool        g_codecOk  = false;
static bool        g_cardExit = false;
static bool        g_cardEnter = false;
static es8311_handle_t g_codec = nullptr;

static uint32_t g_blotPhase  = 0;
#if REC_FIELD_DOTS

static float    g_dmSeed     = 0.0f;
#endif
static int      g_animFrame  = 0;

static bool     g_animReady  = false;

static uint32_t g_animWorkMs = 0, g_animWorkMax = 0, g_animFrames = 0;

static void clampTop();
static int  transcriptRows();
static void recAnimTick(uint32_t elapsedMs);
#if !REC_FIELD_DOTS
static void blotReseed(uint32_t seed);
#endif

#define VOICE_NAME_MAX 24
struct MemoEntry {
    char     name[VOICE_NAME_MAX];
    uint32_t size;
    uint16_t secs;
    bool     text;
};
static MemoEntry* g_list  = nullptr;
static int        g_count = 0;
static int        g_sel   = 0;
static int        g_top   = 0;
static char       g_listMsg[40] = {0};

static int  g_card      = -1;
static char g_cardPath[48] = {0};
static char g_cardName[VOICE_NAME_MAX] = {0};
static uint32_t g_cardSize = 0;
static uint16_t g_cardSecs = 0;
static bool     g_cardText = false;
static bool     g_confirm  = false;
static char     g_msg[56]  = {0};

static bool g_recPending = false;
static bool g_recording  = false;

static uint32_t g_savedAt   = 0;
static uint32_t g_savedMs   = 0;
static char     g_savedName[VOICE_NAME_MAX] = {0};

static i2s_chan_handle_t g_tx       = nullptr;
static File   g_playFile;
static bool   g_playPending = false;
static bool   g_playing     = false;
static uint32_t g_playLeft  = 0;

enum SttStage : uint8_t {
    STT_OFF = 0,
    STT_WAIT_WIFI,
    STT_DRAW_UPLOAD,
    STT_SUBMIT,
    STT_POST_WAIT
};
static SttStage g_stt      = STT_OFF;
static uint32_t g_sttAt    = 0;
static uint8_t  g_sttTries = 0;

static char     g_sttCard[48] = {0};

#define STT_STAGE_LIMIT_MS 120000UL

#define VOICE_MAX_LINES 160
static char*    g_text      = nullptr;
static size_t   g_textLen   = 0;
static uint16_t g_lineOff[VOICE_MAX_LINES + 1];
static int      g_lineCount = 0;
static int      g_scroll    = 0;

static void put16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}

static void wavHeader(uint8_t* h, uint32_t dataBytes) {
    memcpy(h, "RIFF", 4);
    put32(h + 4, 36 + dataBytes);
    memcpy(h + 8, "WAVEfmt ", 8);
    put32(h + 16, 16);
    put16(h + 20, 1);
    put16(h + 22, 1);
    put32(h + 24, AUDIO_SAMPLE_RATE);
    put32(h + 28, AUDIO_SAMPLE_RATE * 2);
    put16(h + 32, 2);
    put16(h + 34, 16);
    memcpy(h + 36, "data", 4);
    put32(h + 40, dataBytes);
}

static void durText(uint16_t secs, char* buf, size_t n) {
    snprintf(buf, n, "%u:%02u", (unsigned)(secs / 60), (unsigned)(secs % 60));
}

static void sizeText(uint32_t bytes, char* buf, size_t n) {
    if (bytes < 1024UL) snprintf(buf, n, "%u B", (unsigned)bytes);
    else                snprintf(buf, n, "%u KB", (unsigned)(bytes / 1024));
}

static void txtPathFor(const char* wavPath, char* out, size_t n) {
    snprintf(out, n, "%s", wavPath);
    char* dot = strrchr(out, '.');
    if (dot) snprintf(dot, n - (size_t)(dot - out), ".txt");
}

bool voiceBegin() {
    if (g_codecOk) return true;

    pinMode(AUDIO_PA_PIN, OUTPUT);
    digitalWrite(AUDIO_PA_PIN, LOW);

    if (!g_codec) g_codec = es8311_create(0, ES8311_ADDRESS_0);
    es8311_handle_t h = g_codec;
    if (!h) {
        snprintf(g_msg, sizeof(g_msg), "codec not found");
        return false;
    }

    const es8311_clock_config_t clk = {
        .mclk_inverted      = false,
        .sclk_inverted      = false,
        .mclk_from_mclk_pin = true,
        .mclk_frequency     = AUDIO_SAMPLE_RATE * 256,
        .sample_frequency   = AUDIO_SAMPLE_RATE
    };

    if (es8311_init(h, &clk, ES8311_RESOLUTION_16, ES8311_RESOLUTION_16) != ESP_OK) {
        snprintf(g_msg, sizeof(g_msg), "codec init failed");
        return false;
    }

    es8311_microphone_config(h, false);
    es8311_voice_volume_set(h, AUDIO_VOLUME, NULL);

    g_codecOk = true;
    return true;
}

static bool hasWavExt(const char* n) {
    size_t l = strlen(n);
    if (l < 4) return false;
    const char* e = n + l - 4;
    return (strcasecmp(e, ".wav") == 0);
}

static int memoIndexOf(const char* n) {
    if (strncmp(n, "MEMO_", 5) != 0) return -1;
    return atoi(n + 5);
}

static int maxMemoIndex() {
    int maxIdx = 0;
    File dir = SD_MMC.open(VOICE_DIR);
    if (!dir || !dir.isDirectory()) {
        if (dir) dir.close();
        return 0;
    }
    File f;
    while ((f = dir.openNextFile())) {
        if (!f.isDirectory()) {
            const char* nm = f.name();
            if (nm) {
                const char* slash = strrchr(nm, '/');
                if (slash) nm = slash + 1;
            }
            const int idx = nm ? memoIndexOf(nm) : -1;
            if (idx > maxIdx) maxIdx = idx;
        }
        f.close();
    }
    dir.close();
    return maxIdx;
}

static void listAdd(const char* nm, uint32_t size) {
    if (g_count >= VOICE_MAX_FILES) return;
    const int idx = memoIndexOf(nm);
    if (idx < 0) return;
    for (int i = 0; i < g_count; i++) {
        if (memoIndexOf(g_list[i].name) == idx) return;
    }

    MemoEntry& e = g_list[g_count];
    snprintf(e.name, sizeof(e.name), "%s", nm);
    e.size = size;
    e.secs = (size > 44) ? (uint16_t)((size - 44) / (AUDIO_SAMPLE_RATE * 2)) : 0;

    char tp[64];
    snprintf(tp, sizeof(tp), "%s/%s", VOICE_DIR, nm);
    txtPathFor(tp, tp, sizeof(tp));
    e.text = SD_MMC.exists(tp);
    g_count++;
}

static const int kScanSweepMax = 128;

static void scanDir() {
    g_count = 0;
    g_listMsg[0] = 0;

    if (!hwSDReady()) { snprintf(g_listMsg, sizeof(g_listMsg), "no SD card"); return; }

    if (!g_list) {
        g_list = (MemoEntry*)heap_caps_malloc(sizeof(MemoEntry) * VOICE_MAX_FILES,
                                              MALLOC_CAP_SPIRAM);
        if (!g_list) g_list = (MemoEntry*)malloc(sizeof(MemoEntry) * VOICE_MAX_FILES);
    }
    if (!g_list) { snprintf(g_listMsg, sizeof(g_listMsg), "no RAM for list"); return; }

    if (!SD_MMC.exists(VOICE_DIR)) SD_MMC.mkdir(VOICE_DIR);

    int sweepTo = maxMemoIndex() + 8;
    if (sweepTo < 24) sweepTo = 24;
    if (sweepTo > kScanSweepMax) sweepTo = kScanSweepMax;
    for (int i = 1; i <= sweepTo && g_count < VOICE_MAX_FILES; i++) {
        char p[48];
        snprintf(p, sizeof(p), VOICE_DIR "/MEMO_%04d.wav", i);
        File t = SD_MMC.open(p, FILE_READ);
        if (!t) continue;
        const uint32_t sz = (uint32_t)t.size();
        t.close();
        char nm[16];
        snprintf(nm, sizeof(nm), "MEMO_%04d.wav", i);
        listAdd(nm, sz);
    }

    File dir = SD_MMC.open(VOICE_DIR);
    if (!dir || !dir.isDirectory()) {
        if (dir) dir.close();

        if (g_count == 0) snprintf(g_listMsg, sizeof(g_listMsg), "no %s folder", VOICE_DIR);
    } else {
        File f;
        while (g_count < VOICE_MAX_FILES && (f = dir.openNextFile())) {
            const char* nm = f.name();

            if (nm) {
                const char* slash = strrchr(nm, '/');
                if (slash) nm = slash + 1;
            }
            if (nm && nm[0] && nm[0] != '.' && !f.isDirectory() && hasWavExt(nm)) {
                listAdd(nm, (uint32_t)f.size());
            }
            f.close();
        }
        dir.close();
    }

    for (int i = 1; i < g_count; i++) {
        MemoEntry k = g_list[i];
        int j = i - 1;
        while (j >= 0 && memoIndexOf(g_list[j].name) < memoIndexOf(k.name)) {
            g_list[j + 1] = g_list[j];
            j--;
        }
        g_list[j + 1] = k;
    }

    if (g_sel >= g_count) g_sel = (g_count > 0) ? g_count - 1 : 0;
    if (g_sel < 0) g_sel = 0;
}

static const int kNextFreeTries = 64;

static int nextFreeIndex() {
    int idx = maxMemoIndex() + 1;
    char path[48];
    for (int i = 0; i < kNextFreeTries; i++, idx++) {
        snprintf(path, sizeof(path), VOICE_DIR "/MEMO_%04d.wav", idx);
        if (!SD_MMC.exists(path)) return idx;
    }
    return 0;
}

void voiceListEnter() {
    if (!voiceBegin()) snprintf(g_msg, sizeof(g_msg), "codec not available");
    scanDir();
    g_scr    = VSCR_LIST;
    g_card   = -1;
    g_confirm = false;
    g_exit   = false;
    clampTop();
    g_dirty  = true;
}

void voiceCardEnter(int index) {
    if (index < 0 || index >= g_count) return;
    g_card = index;
    snprintf(g_cardName, sizeof(g_cardName), "%s", g_list[index].name);
    snprintf(g_cardPath, sizeof(g_cardPath), "%s/%s", VOICE_DIR, g_list[index].name);
    g_cardSize = g_list[index].size;
    g_cardSecs = g_list[index].secs;
    g_cardText = g_list[index].text;
    g_confirm  = false;
    g_msg[0]   = 0;
    g_scr      = VSCR_CARD;
    g_cardEnter = true;
    g_dirty    = true;
}

void voiceCardLeave() {
    voiceStopPlayback();
    g_confirm  = false;
    g_scr      = VSCR_LIST;
    g_cardExit = true;
    g_dirty    = true;
}

bool voiceConsumeCardExit() {
    const bool e = g_cardExit;
    g_cardExit = false;
    return e;
}

bool voiceConsumeCardEnter() {
    const bool e = g_cardEnter;
    g_cardEnter = false;
    return e;
}

void voiceRecordRequest() {
    if (!voiceBegin()) {

        g_scr = VSCR_LIST;
        snprintf(g_msg, sizeof(g_msg), "codec not available");
        g_dirty = true;
        return;
    }
    g_recPending = true;
    g_msg[0]     = 0;
    g_scr        = VSCR_REC;
    g_dirty      = true;
}

static uint32_t g_bootSeen = 0;

static bool bootStopPressed(uint32_t* since) {
    if (digitalRead(PIGEON_BTN_PIN) != LOW) {
        *since = 0;
        return false;
    }
    g_bootSeen++;
    const uint32_t now = millis();
    if (*since == 0) { *since = now; return false; }
    return (now - *since) >= BOOT_STOP_MS;
}

static bool recordRun(int seconds) {
    const int idx = nextFreeIndex();

    if (idx <= 0) {
        snprintf(g_msg, sizeof(g_msg), "no free file name");
        return false;
    }
    char path[48];
    snprintf(path, sizeof(path), VOICE_DIR "/MEMO_%04d.wav", idx);

    File f = SD_MMC.open(path, FILE_WRITE);
    if (!f) {
        snprintf(g_msg, sizeof(g_msg), "cannot open file");
        return false;
    }

    const uint32_t maxBytes = (uint32_t)seconds * AUDIO_SAMPLE_RATE * 2;
    uint8_t hdr[44];
    wavHeader(hdr, maxBytes);
    f.write(hdr, sizeof(hdr));

    i2s_chan_handle_t rx = nullptr;
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);

    chan_cfg.dma_desc_num = VOICE_REC_DMA_DESC;
    if (i2s_new_channel(&chan_cfg, NULL, &rx) != ESP_OK) {
        snprintf(g_msg, sizeof(g_msg), "i2s rx failed");
        f.close();
        return false;
    }

    i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_SAMPLE_RATE),

        .slot_cfg = {
            .data_bit_width = I2S_DATA_BIT_WIDTH_16BIT,
            .slot_bit_width = I2S_SLOT_BIT_WIDTH_AUTO,
            .slot_mode      = I2S_SLOT_MODE_MONO,
            .slot_mask      = I2S_STD_SLOT_LEFT,
            .ws_width       = I2S_DATA_BIT_WIDTH_16BIT,
            .ws_pol         = false,
            .bit_shift      = true,
            .left_align     = true,
            .big_endian     = false,
            .bit_order_lsb  = false
        },
        .gpio_cfg = {
            .mclk = (gpio_num_t)AUDIO_MCLK_PIN,
            .bclk = (gpio_num_t)AUDIO_BCLK_PIN,
            .ws   = (gpio_num_t)AUDIO_LRCK_PIN,
            .dout = I2S_GPIO_UNUSED,
            .din  = (gpio_num_t)AUDIO_MIC_PIN,
            .invert_flags = { .mclk_inv = false, .bclk_inv = false, .ws_inv = false }
        }
    };
    i2s_channel_init_std_mode(rx, &std_cfg);
    i2s_channel_enable(rx);

    static int16_t buf[VOICE_BUF_SAMPLES];
    uint32_t total = 0;
    uint32_t peak  = 0;
    uint32_t lowSince = 0;
    const uint32_t t0 = millis();

    uint32_t tPrev = t0, maxGap = 0, shortReads = 0, firstAt = 0;

    uint32_t wMax = 0, wSum = 0, aMax = 0, aSum = 0;
    g_bootSeen = 0;

    const uint32_t tLimit = (uint32_t)seconds * 1000UL + 3000UL;
    bool stopped = false;

    while (total < maxBytes) {

        feedLoopWDT();

        size_t want = sizeof(buf);
        if (total + want > maxBytes) want = maxBytes - total;

        size_t got = 0;
        if (i2s_channel_read(rx, buf, want, &got, 200) != ESP_OK || got == 0) {
            if (millis() - t0 > tLimit) break;
            continue;
        }

        {
            const uint32_t now = millis();
            if (!firstAt) firstAt = now - t0;
            if (now - tPrev > maxGap) maxGap = now - tPrev;
            tPrev = now;
            if (got < want) shortReads++;
        }

        {
            const uint32_t a = millis();
            f.write((uint8_t*)buf, got);
            const uint32_t d = millis() - a;
            wSum += d;
            if (d > wMax) wMax = d;
        }
        total += got;

        uint32_t chunkPeak = 0;
        for (size_t i = 0; i < got / 2; i++) {
            int v = buf[i];
            if (v < 0) v = -v;
            if ((uint32_t)v > chunkPeak) chunkPeak = (uint32_t)v;
        }
        if (chunkPeak > peak) peak = chunkPeak;

        {
            const uint32_t a = millis();
            recAnimTick(millis() - t0);
            const uint32_t d = millis() - a;
            aSum += d;
            if (d > aMax) aMax = d;
        }

        if (bootStopPressed(&lowSince)) { stopped = true; break; }
        if (millis() - t0 > tLimit) break;
    }

    gfxVideoLeave();

    const uint32_t ms = millis() - t0;

    i2s_channel_disable(rx);
    i2s_del_channel(rx);

    wavHeader(hdr, total);
    f.seek(0);
    f.write(hdr, sizeof(hdr));
    f.close();

    uint32_t onCard = 0;
    if (SD_MMC.exists(path)) {
        File chk = SD_MMC.open(path, FILE_READ);
        if (chk) { onCard = (uint32_t)chk.size(); chk.close(); }
    }
    const uint32_t wantOnCard = total + (uint32_t)sizeof(hdr);
    const bool landed = (onCard == wantOnCard);

    snprintf(g_msg, sizeof(g_msg), "saved %s", path + strlen(VOICE_DIR) + 1);

    snprintf(g_savedName, sizeof(g_savedName), "%s", path + strlen(VOICE_DIR) + 1);
    g_savedMs = ms;

    if (!landed) {
        snprintf(g_msg, sizeof(g_msg), "not saved to card");
        g_savedName[0] = 0;
        return false;
    }
    return true;
}

void voiceRecordRun() {
    g_recPending = false;
    g_recording  = true;

    g_blotPhase   = 0;
    g_animFrame   = 0;
    g_animReady   = false;
    g_animWorkMs  = g_animWorkMax = g_animFrames = 0;

#if REC_FIELD_DOTS

    g_dmSeed = (float)(esp_random() % (uint32_t)DM_PERIOD);
#else

    const uint32_t seed = esp_random();
    blotReseed(seed);
#endif

    const bool saved = recordRun(VOICE_MAX_SECONDS);


    g_recording = false;
    scanDir();
    g_sel = 0;
    g_top = 0;

    g_savedAt = 0;
    g_scr    = saved ? VSCR_SAVED : VSCR_LIST;
    g_dirty  = true;
}

static bool playChannelOpen() {
    if (g_tx) return true;

    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    if (i2s_new_channel(&chan_cfg, &g_tx, NULL) != ESP_OK) {
        return false;
    }

    i2s_std_config_t cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_SAMPLE_RATE),
        .slot_cfg = {
            .data_bit_width = I2S_DATA_BIT_WIDTH_16BIT,
            .slot_bit_width = I2S_SLOT_BIT_WIDTH_AUTO,
            .slot_mode      = I2S_SLOT_MODE_STEREO,
            .slot_mask      = I2S_STD_SLOT_BOTH,
            .ws_width       = I2S_DATA_BIT_WIDTH_16BIT,
            .ws_pol         = false,
            .bit_shift      = true,
            .left_align     = true,
            .big_endian     = false,
            .bit_order_lsb  = false
        },
        .gpio_cfg = {
            .mclk = (gpio_num_t)AUDIO_MCLK_PIN,
            .bclk = (gpio_num_t)AUDIO_BCLK_PIN,
            .ws   = (gpio_num_t)AUDIO_LRCK_PIN,
            .dout = (gpio_num_t)AUDIO_SPK_PIN,
            .din  = I2S_GPIO_UNUSED,
            .invert_flags = { .mclk_inv = false, .bclk_inv = false, .ws_inv = false }
        }
    };
    i2s_channel_init_std_mode(g_tx, &cfg);
    i2s_channel_enable(g_tx);
    return true;
}

void voicePlay() {
    if (g_playing || g_playPending) return;
    if (g_card < 0 || !g_codecOk) return;

    if (g_stt != STT_OFF) { snprintf(g_msg, sizeof(g_msg), "busy: transcribing"); g_dirty = true; return; }

    g_playPending = true;
    snprintf(g_msg, sizeof(g_msg), "playing...");
    g_dirty = true;
}

void voiceStopPlayback() {
    g_playPending = false;
    if (!g_playing && !g_playFile) return;

    g_playing = false;
    if (g_playFile) g_playFile.close();
    g_playLeft = 0;

    digitalWrite(AUDIO_PA_PIN, LOW);
    snprintf(g_msg, sizeof(g_msg), "stopped");
    g_dirty = true;
}

static void pumpPlayback() {
    if (!g_playing) return;

    if (!g_playFile || g_playLeft == 0) {
        voiceStopPlayback();
        snprintf(g_msg, sizeof(g_msg), "played");
        return;
    }

    static int16_t mono[VOICE_BUF_SAMPLES];
    static int16_t stereo[VOICE_BUF_SAMPLES * 2];

    size_t want = sizeof(mono);
    if (want > g_playLeft) want = g_playLeft;

    int got = g_playFile.read((uint8_t*)mono, want);
    if (got <= 0) {
        voiceStopPlayback();
        snprintf(g_msg, sizeof(g_msg), "played");
        return;
    }
    g_playLeft -= (uint32_t)got;

    const int frames = got / 2;
    for (int i = 0; i < frames; i++) {
        stereo[i * 2]     = mono[i];
        stereo[i * 2 + 1] = mono[i];
    }

    size_t written = 0;
    i2s_channel_write(g_tx, stereo, (size_t)frames * 4, &written, 500);
}

void voiceDelete() {
    if (g_card < 0 || g_card >= g_count) return;

    if (!g_confirm) {
        g_confirm = true;
        g_dirty   = true;
        return;
    }
    g_confirm = false;

    voiceStopPlayback();

    char tp[64];
    txtPathFor(g_cardPath, tp, sizeof(tp));

    if (SD_MMC.exists(g_cardPath)) SD_MMC.remove(g_cardPath);
    if (SD_MMC.exists(tp)) SD_MMC.remove(tp);

    scanDir();
    g_scr  = VSCR_LIST;
    g_card = -1;
    if (g_sel >= g_count) g_sel = (g_count > 0) ? g_count - 1 : 0;
    snprintf(g_msg, sizeof(g_msg), "deleted");
    g_dirty = true;
}

static void textLoad(const char* src, size_t len) {
    if (!g_text) {
        g_text = (char*)heap_caps_malloc(VOICE_TEXT_MAX, MALLOC_CAP_SPIRAM);
    }
    if (!g_text) { g_textLen = 0; g_lineCount = 0; return; }

    if (len > VOICE_TEXT_MAX - 1) len = VOICE_TEXT_MAX - 1;
    memcpy(g_text, src, len);
    g_text[len] = 0;
    g_textLen = len;

    const int maxPx = SCREEN_W - 2 * 16;
    g_lineCount = 0;
    int start = 0;
    while (start < (int)g_textLen && g_lineCount < VOICE_MAX_LINES) {

        int nl = start;
        while (nl < (int)g_textLen && g_text[nl] != '\n' && g_text[nl] != '\r') nl++;

        int p = start;
        while (p < nl) {
            int fit = p;
            while (fit < nl) {
                int q = fit;
                while (q < nl && g_text[q] != ' ') q++;
                char save = g_text[q];
                g_text[q] = 0;
                const bool ok = gfxTextW(g_text + p, FS_BODY, false) <= maxPx;
                g_text[q] = save;
                if (!ok) break;
                fit = q;
                while (fit < nl && g_text[fit] == ' ') fit++;
            }
            if (fit == p) {
                fit = p;
                while (fit < nl && gfxTextW(g_text + fit, FS_BODY, false) <= maxPx) fit++;
                if (fit == p) fit = p + 1;
            }
            g_lineOff[g_lineCount++] = (uint16_t)p;
            if (g_lineCount >= VOICE_MAX_LINES) break;
            p = fit;
        }
        start = nl + 1;
    }
    g_lineOff[g_lineCount] = (uint16_t)g_textLen;
    g_scroll = 0;
}

static bool transcriptLoad() {
    char tp[64];
    txtPathFor(g_cardPath, tp, sizeof(tp));

    if (!SD_MMC.exists(tp)) return false;
    File f = SD_MMC.open(tp, FILE_READ);
    if (!f) return false;

    size_t n = f.size();
    if (n == 0) { f.close(); return false; }

    char* tmp = (char*)heap_caps_malloc(n + 1, MALLOC_CAP_SPIRAM);
    if (!tmp) tmp = (char*)malloc(n + 1);
    if (!tmp) { f.close(); return false; }

    n = f.read((uint8_t*)tmp, n);
    f.close();
    tmp[n] = 0;

    while (n > 0 && (tmp[n - 1] == '\n' || tmp[n - 1] == '\r' || tmp[n - 1] == ' ')) tmp[--n] = 0;

    textLoad(tmp, n);
    free(tmp);
    return g_lineCount > 0;
}

void voiceTranscribe() {
    if (g_card < 0 || g_card >= g_count) return;
    if (g_stt != STT_OFF) return;

    if (transcriptLoad()) {
        g_cardText = true;
        g_scr = VSCR_TRANSCRIPT;
        g_dirty = true;
        return;
    }

    if (g_cardSize < 128) {
        snprintf(g_msg, sizeof(g_msg), "recording is empty");
        g_dirty = true;
        return;
    }
    if (!STT_KEY_PRESENT) {
        snprintf(g_msg, sizeof(g_msg), "no API key");
        g_dirty = true;
        return;
    }

    netStatBegin(NREQ_STT);
    g_stt      = STT_WAIT_WIFI;
    g_sttAt    = millis();
    g_sttTries = 0;
    snprintf(g_msg, sizeof(g_msg), "connecting...");
    netRequestConnect();
    g_dirty = true;
}

static void sttFail(const char* why, int code, uint32_t ms) {
    netStatFail(NREQ_STT, code, ms, (uint8_t)(g_sttTries + 1), why);
    snprintf(g_msg, sizeof(g_msg), "%s", why);
    g_stt = STT_OFF;
    g_dirty = true;
}

static bool sttSubmit() {
    const uint32_t t0 = millis();

    File f = SD_MMC.open(g_cardPath, FILE_READ);
    if (!f) { sttFail("cannot open file", 0, millis() - t0); return false; }

    const uint32_t fsize = (uint32_t)f.size();
    const char* base = strrchr(g_cardPath, '/');
    const char* filename = base ? base + 1 : g_cardPath;

    char pre[256], post[256];
    const int preLen = snprintf(pre, sizeof(pre),
        "--%s\r\nContent-Disposition: form-data; name=\"file\"; filename=\"%s\"\r\n"
        "Content-Type: audio/wav\r\n\r\n", STT_BOUNDARY, filename);

    const int postLen = snprintf(post, sizeof(post),
        "\r\n--%s\r\nContent-Disposition: form-data; name=\"model\"\r\n\r\n%s\r\n"
        "--%s\r\nContent-Disposition: form-data; name=\"response_format\"\r\n\r\ntext\r\n--%s--\r\n",
        STT_BOUNDARY, STT_MODEL, STT_BOUNDARY, STT_BOUNDARY);

    const uint32_t total = (uint32_t)preLen + fsize + (uint32_t)postLen;
    uint8_t* body = (uint8_t*)heap_caps_malloc(total, MALLOC_CAP_SPIRAM);
    if (!body) { f.close(); sttFail("no PSRAM for body", 0, millis() - t0); return false; }

    memcpy(body, pre, preLen);
    const size_t rd = f.read(body + preLen, fsize);
    f.close();
    if (rd != fsize) { free(body); sttFail("short read from SD", 0, millis() - t0); return false; }
    memcpy(body + preLen + fsize, post, postLen);

    char ct[80];
    snprintf(ct, sizeof(ct), "multipart/form-data; boundary=%s", STT_BOUNDARY);

    if (!netPostStart(STT_URL, body, total, ct, GROQ_API_KEY, STT_TIMEOUT_MS)) {
        free(body);
        sttFail("network task busy", 0, millis() - t0);
        return false;
    }

    snprintf(g_sttCard, sizeof(g_sttCard), "%s", g_cardPath);
    g_stt   = STT_POST_WAIT;
    g_sttAt = millis();
    return true;
}

static void sttFinish(const NetHttpResult& res, String& out) {
    const uint32_t ms = millis() - g_sttAt;

    if (res.ok) {
        out.trim();
        if (out.length() < 2) {
            sttFail("empty transcript", res.code, ms);
        } else {
            netStatOk(NREQ_STT, res.code, ms, 1);
            netStatParsed(NREQ_STT, true);
            netStatDetail(NREQ_STT, "%u chars", (unsigned)out.length());

            char tp[64];
            txtPathFor(g_sttCard, tp, sizeof(tp));
            File tf = SD_MMC.open(tp, FILE_WRITE);
            if (tf) { tf.print(out); tf.close(); }

            textLoad(out.c_str(), out.length());
            g_stt    = STT_OFF;
            g_msg[0] = 0;
            g_dirty  = true;

            if (g_card >= 0 && strcmp(g_cardPath, g_sttCard) == 0) {
                g_cardText = true;
                g_scr      = VSCR_TRANSCRIPT;
            }
        }
    } else {

        char why[NETSTAT_DETAIL_MAX];
        if (out.length() > 0)
            snprintf(why, sizeof(why), "%d: %.28s", res.code, out.c_str());
        else if (res.code > 0) snprintf(why, sizeof(why), "http %d from Groq", res.code);
        else if (!res.opened)  snprintf(why, sizeof(why), "no connection");

        else                   netCodeText(res.code, STT_TIMEOUT_MS, why, sizeof(why));
        sttFail(why, res.code, ms);
    }

    const DataState ds = dataState();
    if (ds == DATA_IDLE || ds == DATA_READY) netWifiOff();
}

static const int kPadX = 16;

static int listFirstY() { return CONTENT_Y + 48; }
static const int kRowH = 56;
static int listRows() { return (SCREEN_H - BAR_BOTTOM_H - listFirstY()) / kRowH; }

static void clampTop() {
    const int rows = listRows();
    if (g_sel < g_top) g_top = g_sel;
    if (g_sel >= g_top + rows) g_top = g_sel - rows + 1;
    if (g_top < 0) g_top = 0;
}

static void drawList() {
    gfxText(kPadX, CONTENT_Y + 6, "VOICE NOTES", FS_SECTION, BLACK, true);

    char right[48];
    if (g_listMsg[0]) snprintf(right, sizeof(right), "%s", g_listMsg);
    else              snprintf(right, sizeof(right), "%d records", g_count);
    gfxTextRight(SCREEN_W - kPadX, CONTENT_Y + 10, right, FS_BAR, BLACK);
    gfxHLine(kPadX, SCREEN_W - kPadX, CONTENT_Y + 40, BLACK);

    if (g_count == 0) {
        gfxTextCenter(SCREEN_W / 2, CONTENT_Y + CONTENT_H / 2 - 30,
                      "no voice notes yet", FS_BODY, BLACK);
        gfxTextCenter(SCREEN_W / 2, CONTENT_Y + CONTENT_H / 2 + 20,
                      "APPS - Voice notes - Record new", FS_SECTION, BLACK);
        return;
    }

    const int firstY = listFirstY();
    const int rows   = listRows();

    const int rightW = gfxTextW("99:99  txt  9999 KB", FS_BAR, false) + 16;

    for (int i = 0; i < rows; i++) {
        const int idx = g_top + i;
        if (idx >= g_count) break;

        const int y0 = firstY + i * kRowH;
        const int y1 = y0 + kRowH - 6;
        const bool sel = (idx == g_sel);

        if (sel) gfxFillRect(10, y0, SCREEN_W - 12, y1, BLACK);
        const uint16_t fg = sel ? WHITE : BLACK;

        char name[VOICE_NAME_MAX];
        snprintf(name, sizeof(name), "%s", g_list[idx].name);

        char* dot = strrchr(name, '.');
        if (dot) *dot = 0;
        gfxTextFit(name, sizeof(name), SCREEN_W - 46 - rightW, FS_MENU, sel);
        gfxText(22, y0 + 6, name, FS_MENU, fg, sel);

        char dur[16], size[16], meta[48];
        durText(g_list[idx].secs, dur, sizeof(dur));
        sizeText(g_list[idx].size, size, sizeof(size));
        snprintf(meta, sizeof(meta), "%s  %s  %s", dur,
                 g_list[idx].text ? "txt" : "---", size);
        gfxTextRight(SCREEN_W - 24, y0 + 12, meta, FS_BAR, fg);
    }

    if (g_count > rows) {
        const int ty0 = firstY;
        const int ty1 = firstY + rows * kRowH - 8;
        gfxVLine(SCREEN_W - 6, ty0, ty1, BLACK);
        int th = (ty1 - ty0) * rows / g_count;
        if (th < 12) th = 12;
        const int to = ty0 + (ty1 - ty0 - th) * g_top / (g_count - rows);
        gfxFillRect(SCREEN_W - 8, to, SCREEN_W - 4, to + th, BLACK);
    }
}

static void drawCard() {
    const int x  = DASH_X + 16;
    const int xr = DASH_XR - 16;

    gfxText(x, CONTENT_Y + 14, "VOICE MEMO", FS_MENU_TITLE, BLACK, true);

    char idx[24];
    snprintf(idx, sizeof(idx), "%d / %d", g_card + 1, g_count);
    gfxTextRight(xr, CONTENT_Y + 20, idx, FS_BAR, BLACK);
    gfxHLine(x, xr, CONTENT_Y + 56, BLACK);

    char name[VOICE_NAME_MAX];
    snprintf(name, sizeof(name), "%s", g_cardName);
    gfxTextFit(name, sizeof(name), xr - x, FS_TASK, true);
    gfxText(x, CONTENT_Y + 70, name, FS_TASK, BLACK, true);

    char dur[16];
    durText(g_cardSecs, dur, sizeof(dur));
    gfxText(x, CONTENT_Y + 116, dur, FS_MENU, BLACK, true);

    const int durW = gfxTextW(dur, FS_MENU, true);

    char size[16], line[64];
    sizeText(g_cardSize, size, sizeof(size));
    snprintf(line, sizeof(line), "%s   24 kHz mono 16-bit", size);
    gfxText(x + durW + 22, CONTENT_Y + 126, line, FS_BAR, BLACK);

    snprintf(line, sizeof(line), "transcript: %s",
             g_cardText ? "ready" : "none");
    gfxText(x, CONTENT_Y + 176, line, FS_BAR, BLACK);

    snprintf(line, sizeof(line), "state: %s",
             g_playing ? "playing" : (g_playPending ? "starting" : "ready"));
    gfxText(x, CONTENT_Y + 202, line, FS_BAR, BLACK);

    if (g_msg[0]) {
        gfxHLine(x, xr, CONTENT_Y + 240, BLACK);
        char msg[56];
        snprintf(msg, sizeof(msg), "%s", g_msg);
        gfxTextFit(msg, sizeof(msg), xr - x, FS_SECTION, false);
        gfxText(x, CONTENT_Y + 254, msg, FS_SECTION, BLACK);
    }

    if (g_confirm) {

        const int y0 = SCREEN_H - BAR_BOTTOM_H - 62;
        gfxFillRect(x - 6, y0, xr + 6, y0 + 52, BLACK);
        gfxText(x, y0 + 10, "Delete this recording?", FS_SECTION, WHITE, true);
        gfxTextRight(xr, y0 + 10, "RIGHT yes  LEFT no", FS_BAR, WHITE);
    }
}

static void drawTranscript() {
    gfxText(kPadX, CONTENT_Y + 6, "TRANSCRIPT", FS_SECTION, BLACK, true);

    char right[40];
    const int maxScroll = (g_lineCount > transcriptRows())
                        ? (g_lineCount - transcriptRows()) : 0;
    snprintf(right, sizeof(right), "%d/%d", g_scroll + 1, maxScroll + 1);
    gfxTextRight(SCREEN_W - kPadX, CONTENT_Y + 6, right, FS_BAR, BLACK);
    gfxHLine(kPadX, SCREEN_W - kPadX, CONTENT_Y + 44, BLACK);

    const int topY = CONTENT_Y + 56;
    const int lh   = gfxTextH(FS_BODY, false) + 6;
    const int rows = transcriptRows();

    for (int i = 0; i < rows && (g_scroll + i) < g_lineCount; i++) {
        const int a = g_lineOff[g_scroll + i];
        const int b = g_lineOff[g_scroll + i + 1];
        char buf[96];
        int n = b - a;
        if (n > (int)sizeof(buf) - 1) n = sizeof(buf) - 1;
        memcpy(buf, g_text + a, n);
        buf[n] = 0;
        gfxText(kPadX, topY + i * lh, buf, FS_BODY, BLACK);
    }
}

static const int REC_FIELD_TOP = 0;
static const int REC_FIELD_BOT = SCREEN_H;

static const int REC_STOP_Y = 372;
static const int REC_HINT_Y = 420;

#if !REC_FIELD_DOTS

static const float BLOT_MASS[][6] = {
    { 0.000, -0.100, 0.980, 0.500,  0.000,  2.60 },
    { 0.780, -0.180, 0.520, 0.260,  0.280,  2.40 },
    { 0.500, -0.440, 0.440, 0.240, -0.250,  2.40 },
    { 0.480,  0.380, 0.440, 0.240,  0.280,  2.40 },
    { 0.000,  0.600, 0.400, 0.260,  0.000,  2.20 },
    { 0.720, -0.680, 0.460, 0.075, -0.620,  2.60 },
    { 0.460,  0.740, 0.400, 0.075,  0.620,  2.60 },
    { 0.000,  0.780, 0.300, 0.070,  0.000,  2.40 },
};
static const float BLOT_BITE[][6] = {
    { 0.000, -0.580, 0.130, 0.460,  0.000, -1.60 },
    { 1.140, -0.300, 0.340, 0.150, -0.300, -1.25 },
    { 1.060,  0.420, 0.340, 0.150,  0.300, -1.25 },
    { 0.160,  0.720, 0.200, 0.240,  0.050, -1.40 },
    { 0.620, -0.160, 0.300, 0.090, -0.180, -0.55 },
    { 0.400,  0.260, 0.260, 0.080,  0.220, -0.55 },
};
static const float BLOT_DOT[][4] = {
    { 1.382, -0.408, 0.064, 4.187 }, { 0.599, -1.088, 0.085, 1.356 },
    { 1.042, -0.349, 0.090, 0.692 }, { 0.812, -0.940, 0.089, 1.372 },
    { 1.109,  0.144, 0.058, 4.562 }, { 0.764,  0.862, 0.059, 0.222 },
    { 0.257, -1.124, 0.095, 2.602 }, { 1.140, -0.132, 0.065, 3.385 },
    { 0.945,  1.117, 0.055, 2.291 }, { 1.038, -0.155, 0.067, 0.242 },
    { 0.824, -1.072, 0.089, 4.119 }, { 0.563,  0.964, 0.097, 1.165 },
    { 0.672,  0.933, 0.078, 5.035 }, { 0.890,  0.652, 0.096, 6.053 },
    { 0.353, -1.129, 0.082, 1.703 }, { 1.067,  0.316, 0.078, 2.183 },
    { 0.986,  0.642, 0.085, 0.003 }, { 0.568, -0.897, 0.074, 2.431 },
};

#define BLOT_NMASS ((int)(sizeof(BLOT_MASS) / sizeof(BLOT_MASS[0])))
#define BLOT_NBITE ((int)(sizeof(BLOT_BITE) / sizeof(BLOT_BITE[0])))
#define BLOT_NDOT  ((int)(sizeof(BLOT_DOT)  / sizeof(BLOT_DOT[0])))
#define BLOT_MAXP  (2 * (BLOT_NMASS + BLOT_NBITE + BLOT_NDOT) + 4)

static float g_mass[BLOT_NMASS][6];
static float g_bite[BLOT_NBITE][6];
static float g_dot [BLOT_NDOT][4];

static float g_blotAspect = BLOT_ASPECT;
static bool  g_blotSeeded = false;

typedef struct { float cx, cy, A, B, C, w, hw, hh; } BlotPrim;

static const uint8_t BLOT_BAYER[16] = {
    0, 8, 2, 10,  12, 4, 14, 6,  3, 11, 1, 9,  15, 7, 13, 5
};

static int blotPush(BlotPrim *o, int n, float x, float y,
                    float ax, float ay, float rot, float w) {
    if (w == 0.0f || ax <= 0.0f || ay <= 0.0f) return n;
    for (int m = 0; m < 2; m++) {
        if (m && fabsf(x) <= 1e-6f) break;
        const float px = m ? -x : x;
        const float pr = m ? -rot : rot;
        const float gax = ax * BLOT_GROW * g_blotAspect;
        const float gay = ay * BLOT_GROW;
        const float c = cosf(pr), s = sinf(pr);
        const float ix = 1.0f / (gax * gax), iy = 1.0f / (gay * gay);
        BlotPrim *p = &o[n++];
        p->cx = px;
        p->cy = y;
        p->w  = w;
        p->A  = c * c * ix + s * s * iy;
        p->B  = c * s * ix - c * s * iy;
        p->C  = s * s * ix + c * c * iy;
        p->hw = sqrtf(gax * gax * c * c + gay * gay * s * s);
        p->hh = sqrtf(gax * gax * s * s + gay * gay * c * c);
    }
    return n;
}

static uint32_t blotNext(uint32_t *s) {
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return x;
}

static float blotRnd(uint32_t *s, float lo, float hi) {
    const float u = (float)(blotNext(s) >> 8) * (1.0f / 16777216.0f);
    return lo + (hi - lo) * u;
}

static float blotJitX(float x, uint32_t *s) {
    if (fabsf(x) <= 1e-6f) return 0.0f;
    const float v = x * blotRnd(s, 0.72f, 1.30f);
    if (fabsf(v) >= 0.16f) return v;
    return (x < 0.0f) ? -0.16f : 0.16f;
}

static void blotArchetype() {
    memcpy(g_mass, BLOT_MASS, sizeof(g_mass));
    memcpy(g_bite, BLOT_BITE, sizeof(g_bite));
    memcpy(g_dot,  BLOT_DOT,  sizeof(g_dot));
    g_blotAspect = BLOT_ASPECT;
    g_blotSeeded = true;
}

static void blotReseed(uint32_t seed) {
    blotArchetype();
    uint32_t s = seed ? seed : 0x9E3779B9u;

    g_blotAspect = BLOT_ASPECT * blotRnd(&s, 0.88f, 1.14f);

    for (int i = 0; i < BLOT_NMASS; i++) {
        const float *r = BLOT_MASS[i];

        if (i >= 5 && blotRnd(&s, 0.0f, 1.0f) < 0.28f) {
            g_mass[i][5] = 0.0f;
            continue;
        }
        g_mass[i][0] = blotJitX(r[0], &s);
        g_mass[i][1] = r[1] + blotRnd(&s, -0.18f, 0.18f);
        g_mass[i][2] = r[2] * blotRnd(&s, 0.70f, 1.35f);
        g_mass[i][3] = r[3] * blotRnd(&s, 0.70f, 1.35f);
        g_mass[i][4] = r[4] + blotRnd(&s, -0.45f, 0.45f);
        g_mass[i][5] = r[5] * blotRnd(&s, 0.88f, 1.12f);
    }

    for (int i = 0; i < BLOT_NBITE; i++) {
        const float *r = BLOT_BITE[i];

        if (i >= 4 && blotRnd(&s, 0.0f, 1.0f) < 0.35f) {
            g_bite[i][5] = 0.0f;
            continue;
        }
        g_bite[i][0] = blotJitX(r[0], &s);
        g_bite[i][1] = r[1] + blotRnd(&s, -0.18f, 0.18f);
        g_bite[i][2] = r[2] * blotRnd(&s, 0.70f, 1.35f);
        g_bite[i][3] = r[3] * blotRnd(&s, 0.70f, 1.35f);
        g_bite[i][4] = r[4] + blotRnd(&s, -0.45f, 0.45f);

        g_bite[i][5] = -fabsf(r[5]) * blotRnd(&s, 0.65f, 1.45f);
    }

    for (int i = 0; i < BLOT_NDOT; i++) {
        const float *r = BLOT_DOT[i];
        if (blotRnd(&s, 0.0f, 1.0f) < 0.20f) {
            g_dot[i][2] = 0.0f;
            continue;
        }
        g_dot[i][0] = blotJitX(r[0], &s);
        g_dot[i][1] = r[1] + blotRnd(&s, -0.20f, 0.20f);
        g_dot[i][2] = r[2] * blotRnd(&s, 0.75f, 1.35f);
        g_dot[i][3] = blotRnd(&s, 0.0f, 6.283f);
    }
}

static float blotHash01(uint32_t h, int i) {
    uint32_t x = h ^ ((uint32_t)i * 0x9E3779B9u);
    x ^= x >> 16; x *= 0x7FEB352Du;
    x ^= x >> 15; x *= 0x846CA68Bu;
    x ^= x >> 16;
    return (float)(x >> 8) * (1.0f / 16777216.0f);
}

static float blotNoise(uint32_t h, float u) {
    const float f = floorf(u);
    const float a = u - f;
    const float k = a * a * (3.0f - 2.0f * a);
    const float v0 = blotHash01(h, (int)f);
    const float v1 = blotHash01(h, (int)f + 1);
    return (v0 + (v1 - v0) * k) * 2.0f - 1.0f;
}

static void blotDrift(const float *r, int i, float t, float *d) {
    const uint32_t h = (uint32_t)(i + 1) * 0x85EBCA6Bu;
    const float u = t * 0.05f;
    d[0] = r[0] * (1.0f + 0.06f * blotNoise(h + 1u, u));
    d[1] = r[1] * (1.0f + 0.08f * blotNoise(h + 2u, u * 0.83f));
    d[2] = r[2] * (1.0f + 0.11f * blotNoise(h + 3u, u * 1.27f));
    d[3] = r[3] * (1.0f + 0.13f * blotNoise(h + 4u, u * 1.51f));
    d[4] = r[4] + 0.14f * blotNoise(h + 5u, u * 0.91f);
    d[5] = r[5];
}

static int blotPrims(BlotPrim *o, float t) {

    if (!g_blotSeeded) blotArchetype();

    int n = 0;
    float d[6];
    for (int i = 0; i < BLOT_NMASS; i++) {
        blotDrift(g_mass[i], i, t, d);
        n = blotPush(o, n, d[0], d[1], d[2], d[3], d[4], d[5]);
    }
    for (int i = 0; i < BLOT_NBITE; i++) {
        blotDrift(g_bite[i], i + 40, t, d);
        n = blotPush(o, n, d[0], d[1], d[2], d[3], d[4], d[5]);
    }
    for (int i = 0; i < BLOT_NDOT; i++) {
        const float *s = g_dot[i];

        const float k = 0.5f + 0.5f * blotNoise(0xD1B54A33u + (uint32_t)i * 0x9E3779B9u,
                                                t * 0.16f + s[3]);
        if (k < 0.15f) continue;
        const float r = s[2] * (0.5f + 0.7f * k) * 1.35f;
        n = blotPush(o, n, s[0], s[1], r, r * (1.0f + 0.5f * k), s[3], 2.2f * k);
    }
    return n;
}

static void drawBlot(uint32_t phase) {
    static BlotPrim pr[BLOT_MAXP];
    static int      row[BLOT_MAXP];

    const int CX = SCREEN_W / 2;

    const int CY = (REC_FIELD_TOP + REC_FIELD_BOT) / 2;
    const int yTop = REC_FIELD_TOP;
    const int yBot = REC_FIELD_BOT;

    const float t = (float)phase / 16.07f;

    const int n = blotPrims(pr, t);
    if (!n) return;

    float ux0 = 1e9f, ux1 = -1e9f, uy0 = 1e9f, uy1 = -1e9f;
    for (int i = 0; i < n; i++) {
        if (pr[i].w < 0.0f) continue;
        if (pr[i].cx - pr[i].hw < ux0) ux0 = pr[i].cx - pr[i].hw;
        if (pr[i].cx + pr[i].hw > ux1) ux1 = pr[i].cx + pr[i].hw;
        if (pr[i].cy - pr[i].hh < uy0) uy0 = pr[i].cy - pr[i].hh;
        if (pr[i].cy + pr[i].hh > uy1) uy1 = pr[i].cy + pr[i].hh;
    }
    const float mHalf = -ux0 > ux1 ? -ux0 : ux1;
    float fit = (float)(CY - yTop) / -uy0;
    if ((float)(yBot - CY) / uy1       < fit) fit = (float)(yBot - CY) / uy1;
    if ((float)(CX - 12) / mHalf       < fit) fit = (float)(CX - 12) / mHalf;
    const float S = BLOT_FIT * fit;

    int x0 = (int)floorf(CX + ux0 * S), x1 = (int)ceilf(CX + ux1 * S);
    int y0 = (int)floorf(CY + uy0 * S), y1 = (int)ceilf(CY + uy1 * S);
    if (x0 < 0) x0 = 0;
    if (x1 > SCREEN_W - 1) x1 = SCREEN_W - 1;
    if (y0 < yTop) y0 = yTop;
    if (y1 > yBot - 1) y1 = yBot - 1;
    if (x1 < x0 || y1 < y0) return;

    for (int y = y0; y <= y1; y++) {
        const float dyf = ((float)y - CY) / S;

        int rn = 0;
        for (int i = 0; i < n; i++) {
            const float dy = dyf - pr[i].cy;
            if (dy > pr[i].hh || dy < -pr[i].hh) continue;
            row[rn++] = i;
        }
        if (!rn) continue;

        for (int x = x0; x <= x1; x++) {
            const float dxf = ((float)x - CX) / S;
            float F = 0.0f;
            for (int k = 0; k < rn; k++) {
                const BlotPrim *p = &pr[row[k]];
                const float dx = dxf - p->cx, dy = dyf - p->cy;
                if (dx > p->hw || dx < -p->hw) continue;
                const float q = p->A * dx * dx + 2.0f * p->B * dx * dy
                              + p->C * dy * dy;
                if (q >= 1.0f) continue;
                const float u = 1.0f - q;
                F += p->w * u * u * u;
            }
            const float d = (F - BLOT_T) / BLOT_BW;
            if (d <= 0.0f) continue;

            const int dv = d >= 1.0f ? 255 : (int)(d * 255.0f);
            if (dv < 255 && dv <= BLOT_BAYER[(y & 3) * 4 + (x & 3)] * 16 + 8)
                continue;
            gfxPixel(x, y, BLACK);
        }
    }
}

static void drawDotGrid(int yTop, int yBot) {
    if (BLOT_GRID_DOT <= 0) return;
    const int step = (int)(BLOT_GRID_MM * 9.252f + 0.5f);
    if (step < BLOT_GRID_DOT + 2) return;

    const int h  = BLOT_GRID_DOT / 2;
    const int qx = (SCREEN_W / 2) % step, qy = ((yTop + yBot) / 2) % step;
    for (int y = qy; y < yBot; y += step) {
        if (y < yTop) continue;
        for (int x = qx; x < SCREEN_W; x += step)
            gfxFillRect(x - h, y - h, x - h + BLOT_GRID_DOT - 1,
                        y - h + BLOT_GRID_DOT - 1, BLACK);
    }
}
#endif

#if REC_FIELD_DOTS

static void drawDotMatrix(uint32_t elapsedMs) {
    const int W = SCREEN_W;
    const int H = REC_FIELD_BOT - REC_FIELD_TOP;

    DmParams p = { DM_FREQ, 1.0f, DM_GAMMA, DM_BIAS };
    const float aspect = (float)W / (float)H;

    float t = fmodf(g_dmSeed + (float)elapsedMs * (DM_SPEED_PER_S / 1000.0f),
                    DM_PERIOD);
    if (t < 0.0f) t += DM_PERIOD;

    for (int cy = 0; cy * DM_CELL < H; cy++) {
        const float v = ((float)cy + 0.5f) * (float)DM_CELL / (float)H;
        const int y0 = REC_FIELD_TOP + cy * DM_CELL;

        for (int cx = 0; cx * DM_CELL < W; cx++) {
            const float u = ((float)cx + 0.5f) * (float)DM_CELL / (float)W;
            const float gray = dmCellGray(&p, u, v, t, aspect);
            const float rad  = dmCellRadius(gray, &p);
            const int   x0   = cx * DM_CELL;

            for (int y = 0; y < DM_CELL; y++) {
                const int sy = y0 + y;
                if (sy >= REC_FIELD_BOT) break;
                for (int x = 0; x < DM_CELL; x++) {
                    const int sx = x0 + x;
                    if (sx >= W) break;
                    if (dmCellPixel(x, y, DM_CELL, rad, sx, sy))
                        gfxPixel(sx, sy, BLACK);
                }
            }
        }
    }
}
#endif

static void drawRecFrame(uint32_t phase, uint32_t elapsedMs) {
    gfxClear(WHITE);

#if REC_FIELD_DOTS

    (void)phase;
    drawDotMatrix(elapsedMs);
#else
    const int yTop = REC_FIELD_TOP;
    const int yBot = REC_FIELD_BOT;

    drawDotGrid(yTop, yBot);

    drawBlot(phase);
#endif

    plateTextCenter(SCREEN_W / 2, CONTENT_Y + 16, "RECORDING",
                    FS_MENU_TITLE, true);

    char t[16];
    snprintf(t, sizeof(t), "%u:%02u", (unsigned)(elapsedMs / 60000UL),
             (unsigned)((elapsedMs / 1000UL) % 60UL));
    plateTextCenter(SCREEN_W / 2, REC_STOP_Y, t, FS_SECTION, true);

    plateTextCenter(SCREEN_W / 2, REC_HINT_Y, "BOOT to stop", FS_SECTION, true);
}

static void drawRec() { drawRecFrame(0, 0); }

static void recAnimTick(uint32_t elapsedMs) {

    const uint32_t a = millis();

    if (!g_animReady) {
        g_animFrame++;
        g_blotPhase += BLOT_STEP;

        if (REC_FULL_EVERY > 0 && (g_animFrame % REC_FULL_EVERY) == 0)
            gfxInvalidateBase();

        drawRecFrame(g_blotPhase, elapsedMs);
        g_animReady = true;
    } else if (EPD_3IN97_UpdatePoll() == 0) {
        gfxVideoKick();
        g_animReady = false;
        g_animFrames++;
    }

    const uint32_t b = millis();
    g_animWorkMs += b - a;
    if (b - a > g_animWorkMax) g_animWorkMax = b - a;
}

static void drawSaved() {
    gfxTextCenter(SCREEN_W / 2, CONTENT_Y + 80, "NOTE SAVED",
                  FS_GREETING, BLACK, true);

    const int ry = CONTENT_Y + 168;
    gfxHLine(SCREEN_W / 2 - 150, SCREEN_W / 2 + 150, ry, BLACK);

    char line[VOICE_NAME_MAX];
    snprintf(line, sizeof(line), "%s", g_savedName);
    gfxTextFit(line, sizeof(line), SCREEN_W - 160, FS_BODY, false);
    gfxTextCenter(SCREEN_W / 2, CONTENT_Y + 198, line, FS_BODY, BLACK);

    char dur[16];
    durText((uint16_t)(g_savedMs / 1000UL), dur, sizeof(dur));
    gfxTextCenter(SCREEN_W / 2, CONTENT_Y + 268, dur, FS_SECTION, BLACK, true);
}

static int transcriptRows() {
    const int topY = CONTENT_Y + 56;
    const int lh   = gfxTextH(FS_BODY, false) + 6;
    return (SCREEN_H - BAR_BOTTOM_H - topY) / lh;
}

void voiceRender() {
    switch (g_scr) {
        case VSCR_CARD:       drawCard();       break;
        case VSCR_TRANSCRIPT: drawTranscript(); break;
        case VSCR_REC:        drawRec();        break;
        case VSCR_SAVED:      drawSaved();      break;
        case VSCR_LIST:
        default:              drawList();       break;
    }
}

const char* voiceHints() {
    switch (g_scr) {
        case VSCR_CARD:
            if (g_confirm) return "RIGHT yes     LEFT no";
            return "UP/DOWN move   RIGHT select   LEFT list";
        case VSCR_TRANSCRIPT:
            return "UP/DOWN scroll   LEFT back";
        case VSCR_REC:
            return "BOOT stop";
        case VSCR_SAVED:

            return "LEFT  main";
        case VSCR_LIST:
        default:
            return "UP/DOWN move   RIGHT open   LEFT back";
    }
}

void voiceHandleKey(const KeyEvent& ev) {
    switch (g_scr) {
        case VSCR_LIST:
            switch (ev.action) {
                case KACT_UP:
                    if (g_count) { g_sel = (g_sel - 1 + g_count) % g_count; clampTop(); g_dirty = true; }
                    break;
                case KACT_DOWN:
                    if (g_count) { g_sel = (g_sel + 1) % g_count; clampTop(); g_dirty = true; }
                    break;
                case KACT_SELECT:
                    if (g_count) voiceCardEnter(g_sel);
                    break;
                case KACT_BACK:
                    g_exit = true;
                    break;
                default:
                    break;
            }
            break;

        case VSCR_CARD:

            if (ev.action == KACT_BACK) {
                if (g_confirm) {
                    g_confirm = false;
                    g_dirty = true;
                } else {
                    voiceCardLeave();
                }
            }
            break;

        case VSCR_TRANSCRIPT: {
            const int maxScroll = (g_lineCount > transcriptRows())
                                ? (g_lineCount - transcriptRows()) : 0;
            if (ev.action == KACT_UP && g_scroll > 0)              { g_scroll--; g_dirty = true; }
            if (ev.action == KACT_DOWN && g_scroll < maxScroll)    { g_scroll++; g_dirty = true; }
            if (ev.action == KACT_BACK) {
                g_scr = VSCR_CARD;
                g_dirty = true;
            }
            break;
        }

        case VSCR_REC:

            break;

        case VSCR_SAVED:

            if (ev.action == KACT_BACK) g_exit = true;
            break;

        default:
            break;
    }
}

void voiceTick() {

    if (g_scr == VSCR_SAVED && g_savedAt &&
        millis() - g_savedAt >= SAVED_HOLD_MS) {
        g_exit = true;
    }

    pumpPlayback();

    if (g_stt == STT_WAIT_WIFI) {
        if (netOnline()) {
            g_stt = STT_DRAW_UPLOAD;
            snprintf(g_msg, sizeof(g_msg), "uploading...");
            g_dirty = true;
        } else if (netState() == NET_FAILED ||
                   millis() - g_sttAt > WIFI_CONNECT_TIMEOUT_MS + 5000UL) {
            if (g_sttTries < 1) {

                g_sttTries++;
                g_sttAt = millis();
                netReconnect();
            } else {
                sttFail("wifi not connected", 0, millis() - g_sttAt);
            }
        } else if (netState() == NET_OFF) {

            netRequestConnect();
        }
    } else if (g_stt == STT_DRAW_UPLOAD) {

        g_stt = STT_SUBMIT;
    } else if (g_stt == STT_SUBMIT) {
        sttSubmit();
    }
}

void voiceBackgroundTick() {
    if (g_stt == STT_POST_WAIT) {
        NetHttpResult r;
        String out;
        if (netTake(r, out)) {
            sttFinish(r, out);
        } else if (millis() - g_sttAt > STT_TIMEOUT_MS + 15000UL) {
            sttFail("no answer from network task", 0, millis() - g_sttAt);
        }
    } else if (g_stt != STT_OFF && millis() - g_sttAt > STT_STAGE_LIMIT_MS) {
        sttFail("transcription dropped", 0, millis() - g_sttAt);
    }
}

void voiceFrameSettled() {

    if (g_scr == VSCR_SAVED && !g_savedAt) g_savedAt = millis();

    if (g_recPending) {
        voiceRecordRun();
        return;
    }
    if (g_playPending) {
        g_playPending = false;
        if (!playChannelOpen()) {
            snprintf(g_msg, sizeof(g_msg), "i2s play failed");
            g_dirty = true;
            return;
        }

        g_playFile = SD_MMC.open(g_cardPath, FILE_READ);
        if (!g_playFile) {
            snprintf(g_msg, sizeof(g_msg), "cannot open file");
            g_dirty = true;
            return;
        }
        if (g_cardSize <= 44) {
            g_playFile.close();
            snprintf(g_msg, sizeof(g_msg), "recording is empty");
            g_dirty = true;
            return;
        }

        g_playFile.seek(44);
        g_playLeft = g_cardSize - 44;

        digitalWrite(AUDIO_PA_PIN, HIGH);
        g_playing = true;
    }
}

bool voiceBusy() {
    return g_recording || g_recPending || g_playing || g_playPending || g_stt != STT_OFF;
}

bool voiceOwnsFrame() {
    return g_playing;
}

bool voiceConsumeDirty() {
    const bool d = g_dirty;
    g_dirty = false;
    return d;
}

bool voiceConsumeExit() {
    const bool e = g_exit;
    g_exit = false;
    return e;
}

VoiceScreen voiceScreen() { return g_scr; }


