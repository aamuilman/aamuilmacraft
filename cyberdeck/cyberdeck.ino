#include <Arduino.h>

#include "config.h"
#include "hw.h"
#include "keys.h"
#include "encoder.h"
#include "store.h"
#include "net.h"
#include "netstat.h"
#include "data.h"
#include "gfx.h"
#include "icons.h"
#include "notes.h"
#include "splash.h"
#include "ui.h"
#include "status.h"
#include "voice.h"
#include "book.h"
#include "checklist.h"

void setup() {
    Serial.begin(115200);

    hwBegin();
    keysBegin();

    EPD_3IN97_SetWaitHook(keysWaitHook);

    encoderBegin();
    hwPanicBegin();
    storeBegin();
    netBegin();
    netTimeSeed();

    if (!gfxBegin()) {
        return;
    }

    netWorkerStart();
    splashShow();
    iconsLoad();

    uiBegin();
    uiMarkDirty();
    dataRequestRefresh();

    enableLoopWDT();
}

void loop() {
#if !NET_WORKER
    netTick();
#endif

    dataTick();
    netTimeTick();

    KeyEvent ev;

    for (int i = 0; i < 8 && keysPendingPop(&ev); i++) {
        uiHandleKey(ev);
    }
    for (int i = 0; i < 4 && keysPoll(&ev); i++) {
        uiHandleKey(ev);
    }
    for (int i = 0; i < 4 && encoderPoll(&ev); i++) {
        uiHandleKey(ev);
    }

    hwPanicTick();

    uiTick();

    delay(10);
}

