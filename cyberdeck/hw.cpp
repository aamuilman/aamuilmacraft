#include "hw.h"

#include <Wire.h>
#include <SD_MMC.h>
#include <FS.h>
#include <esp_sleep.h>

#include <esp_system.h>
#include <esp_attr.h>
#include "XPowersLib.h"

#include "net.h"

static XPowersAXP2101 PMU;
static bool g_pmuReady = false;
static bool g_sdReady  = false;

#define PIN_PA_EN 39

bool hwI2CBegin() {
    Wire.begin(I2C_SDA, I2C_SCL);
    Wire.setTimeOut(100);

    Wire.setClock(100000);
    return true;
}

bool hwPowerBegin() {
    if (g_pmuReady) return true;

    if (!PMU.begin(Wire, AXP2101_SLAVE_ADDRESS, I2C_SDA, I2C_SCL)) {
        g_pmuReady = false;
        return false;
    }

    g_pmuReady = true;
    PMU.setDC1Voltage(3300);  PMU.enableDC1();
    PMU.setALDO1Voltage(3300); PMU.enableALDO1();
    PMU.setALDO2Voltage(3300); PMU.enableALDO2();
    PMU.setALDO3Voltage(3300); PMU.enableALDO3();
    PMU.setALDO4Voltage(3300); PMU.enableALDO4();
    PMU.setBLDO1Voltage(3300); PMU.enableBLDO1();
    PMU.setBLDO2Voltage(3300); PMU.enableBLDO2();
    PMU.enableBattDetection();
    PMU.enableBattVoltageMeasure();

    PMU.setPowerKeyPressOnTime(XPOWERS_POWERON_128MS);

    pinMode(PIN_PA_EN, OUTPUT);
    digitalWrite(PIN_PA_EN, LOW);

    PMU.disableBLDO1(); PMU.disableALDO2(); PMU.disableALDO1();
    delay(150);
    PMU.enableALDO1(); PMU.enableALDO2(); PMU.enableBLDO1();
    delay(300);
    return true;
}

int hwBatteryPercent() {
    if (!g_pmuReady || !PMU.isBatteryConnect()) return -1;
    int fg = PMU.getBatteryPercent();
    return (fg < 0) ? -1 : fg;
}

bool hwCharging() {
    return g_pmuReady && PMU.isVbusIn();
}

#define PCF85063_ADDR   0x51

static int bcd2bin(int v) { return (v & 0x0F) + ((v >> 4) * 10); }
static uint8_t bin2bcd(int v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }

static bool rtcReadRegs(uint8_t out[11]) {
    Wire.beginTransmission(PCF85063_ADDR);
    Wire.write((uint8_t)0x00);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom((uint8_t)PCF85063_ADDR, (uint8_t)11) != 11) return false;
    for (int i = 0; i < 11; i++) out[i] = Wire.read();
    return true;
}

int hwRtcRead(struct tm* out) {
    if (!out) return RTC_SILENT;

    uint8_t b[11];
    if (!rtcReadRegs(b)) return RTC_SILENT;

    if (bcd2bin(b[4] & 0x7F) >= 59) {
        uint8_t again[11];
        if (rtcReadRegs(again)) memcpy(b, again, sizeof(b));
    }

    memset(out, 0, sizeof(*out));
    out->tm_sec  = bcd2bin(b[4] & 0x7F);
    out->tm_min  = bcd2bin(b[5] & 0x7F);
    out->tm_hour = bcd2bin(b[6] & 0x3F);
    out->tm_mday = bcd2bin(b[7] & 0x3F);
    out->tm_mon  = bcd2bin(b[9] & 0x1F) - 1;
    out->tm_year = 100 + bcd2bin(b[10]);
    out->tm_isdst = -1;

    out->tm_wday = 0;

    if (out->tm_year + 1900 < RTC_MIN_YEAR) return RTC_UNSET;
    return RTC_OK;
}

bool hwRtcWrite(const struct tm& in) {
    int wd = in.tm_wday;
    if (wd < 0 || wd > 6) wd = 0;

    uint8_t b[8];
    b[0] = 0x04;
    b[1] = bin2bcd(in.tm_sec);
    b[2] = bin2bcd(in.tm_min);
    b[3] = bin2bcd(in.tm_hour);
    b[4] = bin2bcd(in.tm_mday);
    b[5] = bin2bcd(wd + 1);
    b[6] = bin2bcd(in.tm_mon + 1);
    b[7] = bin2bcd(in.tm_year % 100);

    Wire.beginTransmission(PCF85063_ADDR);
    Wire.write(b, sizeof(b));
    return Wire.endTransmission() == 0;
}

bool hwSDBegin() {
    if (g_sdReady) return true;

    SD_MMC.setPins(SD_CLK, SD_CMD, SD_D0, SD_D1, SD_D2, SD_D3);

    if (!SD_MMC.begin("/sdcard", true)) {
        g_sdReady = false;
        return false;
    }
    g_sdReady = true;
    return true;
}

bool hwSDReady() { return g_sdReady; }

void hwPowerOff() {

    if (g_pmuReady) {

        PMU.setPowerKeyPressOnTime(XPOWERS_POWERON_128MS);

        for (int i = 0; i < 3; i++) {
            PMU.shutdown();
            delay(120);
        }

        PMU.writeRegister(XPOWERS_AXP2101_COMMON_CONFIG, 0x01);
        delay(150);
    }

    esp_sleep_enable_ext0_wakeup(GPIO_NUM_0, LOW);
    esp_deep_sleep_start();
}

void hwReboot() {
    delay(100);
    ESP.restart();
}

#define PANIC_HOLD_MS   3000

static bool     g_panicArmed = false;
static uint32_t g_panicSince = 0;

void hwPanicBegin() {
    pinMode(PIGEON_BTN_PIN, INPUT_PULLUP);

    g_panicArmed = (digitalRead(PIGEON_BTN_PIN) == HIGH);
    g_panicSince = 0;
}

void hwPanicTick() {
    const bool     down = (digitalRead(PIGEON_BTN_PIN) == LOW);
    const uint32_t now  = millis();

    if (down) {
        if (g_panicArmed && g_panicSince == 0) g_panicSince = now;
        return;
    }

    g_panicArmed = true;
    if (g_panicSince && now - g_panicSince >= PANIC_HOLD_MS) {
        g_panicSince = 0;
        hwReboot();
    }
    g_panicSince = 0;
}

bool hwBegin() {
    hwI2CBegin();
    bool powerOk = hwPowerBegin();
    hwSDBegin();
    return powerOk;
}

