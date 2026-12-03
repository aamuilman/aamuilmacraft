#include "ui.h"
#include "ui_kit.h"
#include "gfx.h"
#include "hw.h"
#include "splash.h"
#include "icons.h"
#include "net.h"
#include "data.h"
#include "pigeon.h"
#include "notes.h"
#include "checklist.h"
#include "wset.h"
#include "wxset.h"
#include "status.h"
#include "eyes.h"
#include "voice.h"
#include "calendar.h"
#include "book.h"
#include <time.h>
#include <math.h>
#include <string.h>

enum UiScreen : uint8_t { UI_MAIN = 0, UI_GAME, UI_NOTES, UI_WIFI,
                          UI_WEATHER, UI_NOTELIST, UI_STATUS, UI_VOICE, UI_CALENDAR,
                          UI_EBOOK, UI_CHECKLIST, UI_WXCFG };

enum MenuLevel : uint8_t { ML_ROOT = 0, ML_APPS, ML_FUN, ML_SYSTEM, ML_NOTES,
                           ML_VOICE, ML_MEMO };

enum RootItem : uint8_t { ROOT_APPS = 0, ROOT_FUN, ROOT_SYSTEM, ROOT_POWER, ROOT_COUNT };

static const char* kRootLabels[ROOT_COUNT] = {"APPS", "FUN", "SYSTEM", "Power off"};

enum AppId : uint8_t {
    APP_VOICE = 0, APP_NOTES, APP_CHECKLIST, APP_WEATHER, APP_CALENDAR,
    APP_EBOOK, APP_COUNT
};

static const char* kAppLabels[APP_COUNT] = {
    "Voice notes", "Notes", "Checklists", "Weather", "Calendar", "E-book"
};
static const int kAppCount = APP_COUNT;

enum FunId : uint8_t { FUN_PIGEON = 0, FUN_COUNT };

static const char* kFunLabels[FUN_COUNT] = {"PIGEON"};
static const int kFunCount = FUN_COUNT;

enum SysItem : uint8_t {
    SYS_WIFI = 0, SYS_WEATHER, SYS_EYES, SYS_STATUS, SYS_REBOOT, SYS_COUNT
};

static const char* kSysLabels[SYS_COUNT] = {"Wi-Fi", "Weather", "Eyes",
                                            "Status", "Reboot"};
static const int kSysCount = SYS_COUNT;

enum NoteItem : uint8_t { NOTE_NEW = 0, NOTE_ALL, NOTE_COUNT };

static const char* kNoteLabels[NOTE_COUNT] = {"New note", "All notes"};
static const int kNoteCount = NOTE_COUNT;

enum VoiceItem : uint8_t { VOICE_REC = 0, VOICE_LIST, VOICE_COUNT };

static const char* kVoiceLabels[VOICE_COUNT] = {"Record new", "All notes"};
static const int kVoiceCount = VOICE_COUNT;

enum MemoItem : uint8_t { MEMO_PLAY = 0, MEMO_STOP, MEMO_TRANSCRIBE, MEMO_DELETE,
                          MEMO_BACK, MEMO_COUNT };

static const char* kMemoLabels[MEMO_COUNT] = {"Play", "Stop", "Transcribe",
                                              "Delete", "Back"};
static const int kMemoCount = MEMO_COUNT;

static UiScreen  g_screen   = UI_MAIN;
static MenuLevel g_level    = ML_ROOT;
static int       g_rootIdx  = 0;

static bool      g_onIcons  = false;
static int       g_iconSlot = 0;
static int       g_appIdx   = 0;
static int       g_funIdx   = 0;

static int       g_sysIdx   = 0;
static int       g_noteIdx  = 0;
static int       g_voiceIdx = 0;
static int       g_memoIdx  = 0;

static bool      g_noteFromList = false;

static bool     g_dirty     = true;
static char     g_lastClock[8] = {0};
static DataState g_lastData = DATA_IDLE;
static NetState  g_lastNet  = NET_OFF;

static const int kMenuTitleY = CONTENT_Y + 10;
static const int kMenuTop    = CONTENT_Y + 52;
static const int kMenuRowH   = 66;

static const int kIconRowTop   = CONTENT_Y + 6;
static const int kIconRowH     = 64;
static const int kIconGap      = 12;
static const int kIconX        = MENU_X + 22;
static const int kIconStep     = 48 + kIconGap;
static const int kIconY        = kIconRowTop + (kIconRowH - 48) / 2;
static const int kIconRuleY    = kIconRowTop + kIconRowH + 12;
static const int kIconListTop  = kIconRuleY + 12;

enum IconSlot : uint8_t { SLOT_REC = 0, SLOT_CHECKLIST, SLOT_COUNT };

static const uint8_t kRecIconBits[288] PROGMEM = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x1F, 0xFF, 0xFF, 0xF8, 0x00,
    0x00, 0x7F, 0xFF, 0xFF, 0xFF, 0x00,
    0x01, 0xFF, 0xFF, 0xFF, 0xFF, 0x80,
    0x03, 0xE0, 0x00, 0x00, 0x07, 0xC0,
    0x07, 0x80, 0x00, 0x00, 0x01, 0xE0,
    0x07, 0x00, 0x00, 0x00, 0x00, 0xF0,
    0x0E, 0x00, 0x0F, 0xF0, 0x00, 0x70,
    0x0E, 0x00, 0x1F, 0xF8, 0x00, 0x70,
    0x1C, 0x00, 0x3E, 0x7C, 0x00, 0x38,
    0x1C, 0x00, 0x38, 0x1C, 0x00, 0x38,
    0x1C, 0x00, 0x38, 0x1C, 0x00, 0x38,
    0x1C, 0x00, 0x38, 0x0C, 0x00, 0x38,
    0x1C, 0x00, 0x38, 0x0C, 0x00, 0x38,
    0x1C, 0x00, 0x38, 0x0C, 0x00, 0x38,
    0x1C, 0x00, 0x38, 0x0C, 0x00, 0x1C,
    0x1C, 0x00, 0x38, 0x0C, 0x00, 0x1C,
    0x1C, 0x00, 0x38, 0x0C, 0x00, 0x1C,
    0x1C, 0x00, 0x38, 0x0C, 0x00, 0x1C,
    0x1C, 0x1C, 0x38, 0x0C, 0x18, 0x1C,
    0x1C, 0x1C, 0x38, 0x0C, 0x18, 0x1C,
    0x1C, 0x1C, 0x38, 0x1C, 0x38, 0x1C,
    0x1C, 0x1C, 0x38, 0x1C, 0x38, 0x1C,
    0x1C, 0x1C, 0x3C, 0x3C, 0x38, 0x1C,
    0x1C, 0x0E, 0x1F, 0xF8, 0x78, 0x1C,
    0x1C, 0x0E, 0x0F, 0xF0, 0x70, 0x1C,
    0x1C, 0x07, 0x03, 0xC0, 0xF0, 0x1C,
    0x1C, 0x07, 0x80, 0x01, 0xE0, 0x1C,
    0x1C, 0x03, 0xE0, 0x07, 0xC0, 0x1C,
    0x1C, 0x01, 0xF8, 0x1F, 0x80, 0x3C,
    0x1C, 0x00, 0x7F, 0xFF, 0x00, 0x38,
    0x1C, 0x00, 0x3F, 0xFC, 0x00, 0x38,
    0x1C, 0x00, 0x03, 0xE0, 0x00, 0x38,
    0x1C, 0x00, 0x01, 0xC0, 0x00, 0x38,
    0x1C, 0x00, 0x01, 0xC0, 0x00, 0x38,
    0x0E, 0x00, 0x01, 0xC0, 0x00, 0x70,
    0x0E, 0x00, 0x01, 0x80, 0x00, 0x70,
    0x0F, 0x00, 0x00, 0x00, 0x00, 0xF0,
    0x07, 0x80, 0x00, 0x00, 0x01, 0xE0,
    0x03, 0xE0, 0x00, 0x00, 0x07, 0xC0,
    0x01, 0xFF, 0x80, 0x01, 0xFF, 0x80,
    0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0x00,
    0x00, 0x1F, 0xFF, 0xFF, 0xF8, 0x00,
    0x00, 0x00, 0x7F, 0xFF, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static const uint8_t kRecIconSelBits[288] PROGMEM = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x1F, 0xFF, 0xFF, 0xF8, 0x00,
    0x00, 0x7F, 0xFF, 0xFF, 0xFF, 0x00,
    0x01, 0xFF, 0xFF, 0xFF, 0xFF, 0x80,
    0x03, 0xFF, 0xFF, 0xFF, 0xFF, 0xC0,
    0x07, 0xFF, 0xFF, 0xFF, 0xFF, 0xE0,
    0x07, 0xFF, 0xFF, 0xFF, 0xFF, 0xF0,
    0x0F, 0xFF, 0xF0, 0x0F, 0xFF, 0xF0,
    0x0F, 0xFF, 0xE0, 0x07, 0xFF, 0xF0,
    0x1F, 0xFF, 0xC0, 0x03, 0xFF, 0xF8,
    0x1F, 0xFF, 0xC7, 0xE3, 0xFF, 0xF8,
    0x1F, 0xFF, 0xC7, 0xE3, 0xFF, 0xF8,
    0x1F, 0xFF, 0xC7, 0xE1, 0xFF, 0xF8,
    0x1F, 0xFF, 0xC7, 0xE1, 0xFF, 0xF8,
    0x1F, 0xFF, 0xC7, 0xE1, 0xFF, 0xF8,
    0x1F, 0xFF, 0xC7, 0xE1, 0xFF, 0xFC,
    0x1F, 0xFF, 0xC7, 0xE1, 0xFF, 0xFC,
    0x1F, 0xFF, 0xC7, 0xE1, 0xFF, 0xFC,
    0x1F, 0xFF, 0xC7, 0xE1, 0xFF, 0xFC,
    0x1F, 0xE3, 0xC7, 0xE1, 0xE7, 0xFC,
    0x3F, 0xE3, 0xC7, 0xE1, 0xC3, 0xFC,
    0x3F, 0xE3, 0xC7, 0xE1, 0xC7, 0xFC,
    0x3F, 0xE3, 0xC7, 0xE3, 0xC7, 0xFC,
    0x1F, 0xE3, 0xC3, 0xC3, 0xC7, 0xFC,
    0x1F, 0xF1, 0xE0, 0x07, 0x87, 0xFC,
    0x1F, 0xF1, 0xF0, 0x07, 0x8F, 0xFC,
    0x1F, 0xF8, 0xF8, 0x1F, 0x0F, 0xFC,
    0x1F, 0xF8, 0x7F, 0xFE, 0x1F, 0xFC,
    0x1F, 0xFC, 0x1F, 0xF8, 0x3F, 0xFC,
    0x1F, 0xFE, 0x07, 0xE0, 0x7F, 0xF8,
    0x1F, 0xFF, 0x00, 0x00, 0xFF, 0xF8,
    0x1F, 0xFF, 0xC0, 0x03, 0xFF, 0xF8,
    0x1F, 0xFF, 0xF8, 0x1F, 0xFF, 0xF8,
    0x1F, 0xFF, 0xFE, 0x3F, 0xFF, 0xF8,
    0x1F, 0xFF, 0xFE, 0x3F, 0xFF, 0xF8,
    0x0F, 0xFF, 0xFE, 0x3F, 0xFF, 0xF0,
    0x0F, 0xFF, 0xFE, 0x7F, 0xFF, 0xF0,
    0x0F, 0xFF, 0xFF, 0xFF, 0xFF, 0xF0,
    0x07, 0xFF, 0xFF, 0xFF, 0xFF, 0xE0,
    0x03, 0xFF, 0xFF, 0xFF, 0xFF, 0xC0,
    0x01, 0xFF, 0xFF, 0xFF, 0xFF, 0x80,
    0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0x00,
    0x00, 0x1F, 0xFF, 0xFF, 0xF8, 0x00,
    0x00, 0x00, 0x7F, 0xFE, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static const uint8_t kChecklistIconBits[288] PROGMEM = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x1F, 0xFF, 0xFF, 0xF8, 0x00,
    0x00, 0x7F, 0xFF, 0xFF, 0xFF, 0x00,
    0x01, 0xFF, 0xFF, 0xFF, 0xFF, 0x80,
    0x03, 0xE0, 0x00, 0x00, 0x07, 0xC0,
    0x07, 0x80, 0x00, 0x00, 0x01, 0xE0,
    0x07, 0x00, 0x00, 0x00, 0x00, 0xF0,
    0x0E, 0x00, 0x00, 0x00, 0x00, 0x70,
    0x0E, 0x00, 0x00, 0x00, 0x00, 0x70,
    0x1C, 0x00, 0x00, 0x00, 0x00, 0x38,
    0x1C, 0x00, 0x00, 0x00, 0x00, 0x38,
    0x1C, 0x00, 0x20, 0x00, 0x00, 0x38,
    0x1C, 0x00, 0x70, 0x00, 0x00, 0x38,
    0x1C, 0x00, 0xF0, 0x00, 0x00, 0x38,
    0x1C, 0x09, 0xE0, 0xFF, 0xF0, 0x38,
    0x1C, 0x1F, 0xC1, 0xFF, 0xF8, 0x1C,
    0x1C, 0x1F, 0x81, 0xFF, 0xF8, 0x1C,
    0x1C, 0x0F, 0x00, 0x00, 0x00, 0x1C,
    0x1C, 0x06, 0x20, 0x00, 0x00, 0x1C,
    0x1C, 0x00, 0x70, 0x00, 0x00, 0x1C,
    0x1C, 0x00, 0xF0, 0x00, 0x00, 0x1C,
    0x1C, 0x09, 0xE0, 0xFF, 0xF0, 0x1C,
    0x1C, 0x1F, 0xC1, 0xFF, 0xF8, 0x1C,
    0x1C, 0x1F, 0x80, 0xFF, 0xF8, 0x1C,
    0x1C, 0x0F, 0x00, 0x00, 0x00, 0x1C,
    0x1C, 0x06, 0x20, 0x00, 0x00, 0x1C,
    0x1C, 0x00, 0x70, 0x00, 0x00, 0x1C,
    0x1C, 0x00, 0xF0, 0x00, 0x00, 0x1C,
    0x1C, 0x09, 0xE0, 0xFF, 0xF0, 0x1C,
    0x1C, 0x1F, 0xC1, 0xFF, 0xF8, 0x38,
    0x1C, 0x1F, 0x80, 0xFF, 0xF8, 0x38,
    0x1C, 0x0F, 0x00, 0x00, 0x00, 0x38,
    0x1C, 0x06, 0x00, 0x00, 0x00, 0x38,
    0x1C, 0x00, 0x00, 0x00, 0x00, 0x38,
    0x1C, 0x00, 0x00, 0x00, 0x00, 0x38,
    0x0E, 0x00, 0x00, 0x00, 0x00, 0x70,
    0x0E, 0x00, 0x00, 0x00, 0x00, 0x70,
    0x0F, 0x00, 0x00, 0x00, 0x00, 0xF0,
    0x07, 0x80, 0x00, 0x00, 0x01, 0xE0,
    0x03, 0xE0, 0x00, 0x00, 0x07, 0xC0,
    0x01, 0xFF, 0x80, 0x01, 0xFF, 0x80,
    0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0x00,
    0x00, 0x1F, 0xFF, 0xFF, 0xF8, 0x00,
    0x00, 0x00, 0x7F, 0xFE, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static const uint8_t kChecklistIconSelBits[288] PROGMEM = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x1F, 0xFF, 0xFF, 0xF8, 0x00,
    0x00, 0x7F, 0xFF, 0xFF, 0xFF, 0x00,
    0x01, 0xFF, 0xFF, 0xFF, 0xFF, 0x80,
    0x03, 0xFF, 0xFF, 0xFF, 0xFF, 0xC0,
    0x07, 0xFF, 0xFF, 0xFF, 0xFF, 0xE0,
    0x07, 0xFF, 0xFF, 0xFF, 0xFF, 0xF0,
    0x0F, 0xFF, 0xFF, 0xFF, 0xFF, 0xF0,
    0x0F, 0xFF, 0xFF, 0xFF, 0xFF, 0xF0,
    0x1F, 0xFF, 0xFF, 0xFF, 0xFF, 0xF8,
    0x1F, 0xFF, 0xFF, 0xFF, 0xFF, 0xF8,
    0x1F, 0xFF, 0xDF, 0xFF, 0xFF, 0xF8,
    0x1F, 0xFF, 0x8F, 0xFF, 0xFF, 0xF8,
    0x1F, 0xFF, 0x0F, 0xFF, 0xFF, 0xF8,
    0x1F, 0xF6, 0x1F, 0x00, 0x0F, 0xFC,
    0x1F, 0xE0, 0x3E, 0x00, 0x07, 0xFC,
    0x1F, 0xE0, 0x7E, 0x00, 0x07, 0xFC,
    0x1F, 0xF0, 0xFF, 0xFF, 0xFF, 0xFC,
    0x1F, 0xF9, 0xDF, 0xFF, 0xFF, 0xFC,
    0x1F, 0xFF, 0x8F, 0xFF, 0xFF, 0xFC,
    0x1F, 0xFF, 0x0F, 0xFF, 0xFF, 0xFC,
    0x1F, 0xF6, 0x1F, 0x00, 0x0F, 0xFC,
    0x1F, 0xE0, 0x3E, 0x00, 0x07, 0xFC,
    0x1F, 0xE0, 0x7E, 0x00, 0x07, 0xFC,
    0x1F, 0xF0, 0xFF, 0xFF, 0xFF, 0xFC,
    0x1F, 0xF9, 0xDF, 0xFF, 0xFF, 0xFC,
    0x1F, 0xFF, 0x8F, 0xFF, 0xFF, 0xFC,
    0x1F, 0xFF, 0x0F, 0xFF, 0xFF, 0xFC,
    0x1F, 0xF6, 0x1F, 0x00, 0x0F, 0xFC,
    0x1F, 0xE0, 0x3E, 0x00, 0x07, 0xFC,
    0x1F, 0xE0, 0x7F, 0x00, 0x07, 0xF8,
    0x1F, 0xF0, 0xFF, 0xFF, 0xFF, 0xF8,
    0x1F, 0xF9, 0xFF, 0xFF, 0xFF, 0xF8,
    0x1F, 0xFF, 0xFF, 0xFF, 0xFF, 0xF8,
    0x1F, 0xFF, 0xFF, 0xFF, 0xFF, 0xF8,
    0x0F, 0xFF, 0xFF, 0xFF, 0xFF, 0xF0,
    0x0F, 0xFF, 0xFF, 0xFF, 0xFF, 0xF0,
    0x0F, 0xFF, 0xFF, 0xFF, 0xFF, 0xF0,
    0x07, 0xFF, 0xFF, 0xFF, 0xFF, 0xE0,
    0x03, 0xFF, 0xFF, 0xFF, 0xFF, 0xC0,
    0x01, 0xFF, 0xFF, 0xFF, 0xFF, 0x80,
    0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0x00,
    0x00, 0x1F, 0xFF, 0xFF, 0xF8, 0x00,
    0x00, 0x00, 0x7F, 0xFF, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static const UiIcon kRecIcon    = { 48, 48, 6, kRecIconBits    };
static const UiIcon kRecIconSel = { 48, 48, 6, kRecIconSelBits };
static const UiIcon kChecklistIcon    = { 48, 48, 6, kChecklistIconBits    };
static const UiIcon kChecklistIconSel = { 48, 48, 6, kChecklistIconSelBits };

static int iconSlotX(int slot) { return kIconX + slot * kIconStep; }

static const int kGreetY     = CONTENT_Y + 10;
static const int kDateY      = CONTENT_Y + 57;
static const int kRuleY      = CONTENT_Y + 103;
static const int kDashTop    = CONTENT_Y + 127;

static const int kDashTaskRows = 1;

static void drawBatteryIcon(int x, int y, int pct) {
    const int w = 30, h = 15;

    gfxRect(x, y, x + w - 1, y + h - 1, BLACK);
    gfxRect(x + 1, y + 1, x + w - 2, y + h - 2, BLACK);
    gfxFillRect(x + w, y + 4, x + w + 1, y + h - 5, BLACK);

    if (pct < 0) return;
    if (pct > 100) pct = 100;
    int inner = w - 8;
    int fill  = inner * pct / 100;
    if (fill > 0) gfxFillRect(x + 4, y + 4, x + 3 + fill, y + h - 5, BLACK);
}

static IconId batteryIconFor(int pct) {
    if (pct < 0)               return ICON_COUNT;
    if (pct >= BATT_ICON_FULL) return ICON_BAT_100;
    if (pct >= 75)             return ICON_BAT_75;
    if (pct >= 50)             return ICON_BAT_50;
    if (pct >= 25)             return ICON_BAT_25;
    return ICON_BAT_10;
}

static void drawWifiIcon(int x, int y, bool on, int rssi) {

    const int barW = 4, gap = 3, base = y + 14;
    int level = 0;
    if (on) {
        if (rssi > -55)      level = 4;
        else if (rssi > -65) level = 3;
        else if (rssi > -75) level = 2;
        else                 level = 1;
    }
    for (int i = 0; i < 4; i++) {
        int h  = 5 + i * 3;
        int bx = x + i * (barW + gap);
        int by = base - h;
        if (i < level) gfxFillRect(bx, by, bx + barW - 1, base, BLACK);
        else           gfxRect(bx, by, bx + barW - 1, base, BLACK);
    }
    if (!on) {
        gfxHLine(x, x + 4 * (barW + gap) - gap - 1, y + 7, BLACK);
    }
}

static void drawPlugIcon(int x, int y, int size) {
    const int w   = size;
    const int ph  = 5;
    const int pw  = 4;
    const int gap = 6;
    const int cw  = 6;

    int px0 = x + (w - (2 * pw + gap)) / 2;
    gfxFillRect(px0, y, px0 + pw - 1, y + ph - 1, BLACK);
    gfxFillRect(px0 + pw + gap, y, px0 + 2 * pw + gap - 1, y + ph - 1, BLACK);

    int by = y + ph + 2;
    gfxRect(x, by, x + w - 1, by + ph * 2 - 1, BLACK);

    int cx = x + (w - cw) / 2;
    gfxFillRect(cx, by + ph * 2, cx + cw - 1, by + ph * 2 + 4, BLACK);
}

static void drawPowerIcon(int x, int y, int size, uint16_t color) {

    int r  = size / 2;
    int cx = x + r, cy = y + r;
    for (int a = -55; a <= 235; a += 3) {
        float rad = a * (float)M_PI / 180.0f;
        int px = cx + (int)lroundf(cosf(rad) * r);
        int py = cy + (int)lroundf(sinf(rad) * r);
        gfxPixel(px, py, color);
        gfxPixel(px, py + 1, color);
    }
    gfxVLine(cx, y, y + r, color);
    gfxVLine(cx + 1, y, y + r, color);
}

static void powerOffSequence() {


    if (!splashShowPowerOff()) {
        gfxClear(WHITE);
        gfxTextCenter(SCREEN_W / 2, 150, "Power off", FS_GREETING, BLACK, true);
        gfxHLine(SCREEN_W / 2 - 200, SCREEN_W / 2 + 200, 240, BLACK);
        gfxTextCenter(SCREEN_W / 2, 262, "see you soon", FS_BODY, BLACK);
        gfxFlushFull();
    }

    delay(800);
    gfxSleep();
    hwPowerOff();
}

#define ICON_PLUG_X     629
#define ICON_BATT_R     695
#define ICON_PCT_RIGHT  748
#define ICON_WIFI_R     786
#define BATT_ICON_W     32
#define WIFI_ICON_W     25

static void drawTopBar() {

    gfxFillRectGray(0, 0, SCREEN_W - 1, BAR_TOP_H - 1);

    eyesDraw();

    char clock[8];
    netFormatTime(clock, sizeof(clock));
    gfxText(16, (BAR_TOP_H - gfxTextH(FS_CLOCK, true)) / 2, clock, FS_CLOCK, BLACK, true);

    const int iconY = (BAR_TOP_H - ICON_TOPBAR_H) / 2;

    bool wifiOn = netOnline() || netState() == NET_CONNECTING;
    const IconId wifiId = wifiOn ? ICON_WIFI_YES : ICON_WIFI_NO;
    if (iconsHave(wifiId))
        iconsDraw(wifiId, ICON_WIFI_R - iconsWidth(wifiId, ICON_TOPBAR_H), iconY,
                  ICON_TOPBAR_H, BLACK);
    else
        drawWifiIcon(ICON_WIFI_R - WIFI_ICON_W, (BAR_TOP_H - 17) / 2, wifiOn, netRSSI());

    int pct = hwBatteryPercent();
    if (pct >= 0) {
        char pbuf[8];
        snprintf(pbuf, sizeof(pbuf), "%d%%", pct);
        gfxTextRight(ICON_PCT_RIGHT, (BAR_TOP_H - gfxTextH(FS_BAR, false)) / 2,
                     pbuf, FS_BAR, BLACK);
    }

    const bool onUsb = hwCharging();
    const IconId battId = onUsb ? ICON_BAT_USB : batteryIconFor(pct);

    if (battId != ICON_COUNT && iconsHave(battId)) {
        iconsDraw(battId, ICON_BATT_R - iconsWidth(battId, ICON_TOPBAR_H),
                  iconY, ICON_TOPBAR_H, BLACK);
    } else {
        drawBatteryIcon(ICON_BATT_R - BATT_ICON_W, (BAR_TOP_H - 17) / 2, pct);
        if (onUsb) drawPlugIcon(ICON_PLUG_X, (BAR_TOP_H - 17) / 2 - 3, 24);
    }

    gfxHLine(0, SCREEN_W - 1, BAR_TOP_H - 1, BLACK);
}

static void drawBottomBar(const char* hints) {
    const int y = SCREEN_H - BAR_BOTTOM_H;
    gfxFillRectGray(0, y, SCREEN_W - 1, SCREEN_H - 1);
    gfxHLine(0, SCREEN_W - 1, y, BLACK);

    if (hints && *hints) {
        const int ty = y + (BAR_BOTTOM_H - gfxTextH(FS_BAR, false)) / 2;
        gfxTextCenter(SCREEN_W / 2, ty, hints, FS_BAR, BLACK);
    }
}

static int menuItemCount() {
    switch (g_level) {
        case ML_APPS:   return kAppCount;
        case ML_FUN:    return kFunCount;
        case ML_SYSTEM: return kSysCount;
        case ML_NOTES:  return kNoteCount;
        case ML_VOICE:  return kVoiceCount;
        case ML_MEMO:   return kMemoCount;
        default:        return ROOT_COUNT;
    }
}

static int* menuIndexPtr() {
    switch (g_level) {
        case ML_APPS:   return &g_appIdx;
        case ML_FUN:    return &g_funIdx;
        case ML_SYSTEM: return &g_sysIdx;
        case ML_NOTES:  return &g_noteIdx;
        case ML_VOICE:  return &g_voiceIdx;
        case ML_MEMO:   return &g_memoIdx;
        default:        return &g_rootIdx;
    }
}

static const char* menuLabel(int i) {
    switch (g_level) {
        case ML_APPS:   return (i >= 0 && i < kAppCount) ? kAppLabels[i] : "";
        case ML_FUN:    return (i >= 0 && i < kFunCount) ? kFunLabels[i] : "";
        case ML_SYSTEM: return (i >= 0 && i < kSysCount) ? kSysLabels[i] : "";
        case ML_NOTES:  return (i >= 0 && i < kNoteCount) ? kNoteLabels[i] : "";
        case ML_VOICE:  return (i >= 0 && i < kVoiceCount) ? kVoiceLabels[i] : "";
        case ML_MEMO:   return (i >= 0 && i < kMemoCount) ? kMemoLabels[i] : "";
        default:        return (i >= 0 && i < ROOT_COUNT) ? kRootLabels[i] : "";
    }
}

static const char* menuTitle() {
    switch (g_level) {
        case ML_APPS:   return "APPS";
        case ML_FUN:    return "FUN";
        case ML_SYSTEM: return "SYSTEM";
        case ML_NOTES:  return "NOTES";
        case ML_VOICE:  return "VOICE";
        case ML_MEMO:   return "MEMO";
        default:        return "";
    }
}

static int menuTop() { return *menuTitle() ? kMenuTop : kIconListTop; }

static int menuRows() {
    return (SCREEN_H - BAR_BOTTOM_H - menuTop()) / kMenuRowH;
}

static void drawMenu() {

    gfxVLine(DASH_XR, CONTENT_Y, SCREEN_H - BAR_BOTTOM_H - 1, BLACK);

    const char* title = menuTitle();
    if (*title) gfxText(MENU_X + 18, kMenuTitleY, title, FS_MENU_TITLE, BLACK);

    if (g_level == ML_ROOT) {
        uiIcon(g_onIcons && g_iconSlot == SLOT_REC ? kRecIconSel : kRecIcon,
               iconSlotX(SLOT_REC), kIconY, BLACK);
        uiIcon(g_onIcons && g_iconSlot == SLOT_CHECKLIST ? kChecklistIconSel
                                                        : kChecklistIcon,
               iconSlotX(SLOT_CHECKLIST), kIconY, BLACK);

        gfxHLine(MENU_X + 10, SCREEN_W - 12, kIconRuleY, BLACK);
    }

    int count = menuItemCount();
    int* sel  = menuIndexPtr();
    if (count <= 0) return;
    if (*sel >= count) *sel = count - 1;
    if (*sel < 0) *sel = 0;

    const int rows = menuRows();

    int first = 0;
    if (count > rows) {
        first = *sel - rows + 1;
        if (first < 0) first = 0;
        if (first > count - rows) first = count - rows;
    }

    for (int i = 0; i < rows; i++) {
        int idx = first + i;
        if (idx >= count) break;

        int y0 = menuTop() + i * kMenuRowH;
        int y1 = y0 + kMenuRowH - 8;

        bool selected = (idx == *sel) && !(g_level == ML_ROOT && g_onIcons);

        if (selected) gfxFillRect(MENU_X + 10, y0, SCREEN_W - 12, y1, BLACK);

        uint16_t fg = selected ? WHITE : BLACK;
        int textX = MENU_X + 22;

        const int rowInkH = gfxTextH(FS_MENU, false);
        const int textY   = y0 + (y1 - y0 + 1 - rowInkH) / 2;

        if (g_level == ML_ROOT && idx == ROOT_POWER) {
            const int iconW = iconsHave(ICON_POWER) ? iconsWidth(ICON_POWER, ICON_MENU_H)
                                                    : ICON_MENU_H;
            const int iconY = y0 + (y1 - y0 + 1 - ICON_MENU_H) / 2;
            if (!iconsDraw(ICON_POWER, MENU_X + 22, iconY, ICON_MENU_H, fg))
                drawPowerIcon(MENU_X + 22, iconY, ICON_MENU_H, fg);
            textX = MENU_X + 22 + iconW + 16;
        }
        gfxText(textX, textY, menuLabel(idx), FS_MENU, fg, selected);

        if (g_level == ML_SYSTEM && idx == SYS_EYES)
            gfxTextRight(SCREEN_W - 24, textY, eyesEnabled() ? "on" : "off",
                         FS_MENU, fg, selected);
    }

    if (count > rows) {
        int ty0 = menuTop();
        int ty1 = menuTop() + rows * kMenuRowH - 8;
        gfxVLine(SCREEN_W - 5, ty0, ty1, BLACK);
        int th = (ty1 - ty0) * rows / count;
        if (th < 14) th = 14;
        int to = ty0 + (ty1 - ty0 - th) * first / (count - rows);
        gfxFillRect(SCREEN_W - 7, to, SCREEN_W - 3, to + th, BLACK);
    }
}

static const char* greetingText() {
    static char buf[48];
    static const char* kAddress[] = {"chief", "mate", "boss", "dude",
                                     "buddy", "champ", "tiger", "homie",
                                     "fella", "amigo", "bro",   "pal",
                                     "ace",   "chum"};
    const int kAddrCount = (int)(sizeof(kAddress) / sizeof(kAddress[0]));

    int hour = 12, doy = 0;
    struct tm ti;
    if (netTimeValid() && netLocalNow(&ti)) {
        hour = ti.tm_hour;
        doy  = ti.tm_yday;
    }

    const char* who = kAddress[(doy < 0 ? 0 : doy) % kAddrCount];

    if (hour >= 5 && hour < 12)       snprintf(buf, sizeof(buf), "Morning, %s", who);
    else if (hour >= 12 && hour < 17) snprintf(buf, sizeof(buf), "Sup, %s", who);
    else if (hour >= 17 && hour < 22) snprintf(buf, sizeof(buf), "Evening, %s", who);
    else                              snprintf(buf, sizeof(buf), "Up late, %s", who);
    return buf;
}

static const char* weatherText(int code) {
    switch (code) {
        case 0:                     return "Clear";
        case 1:                     return "Mainly clear";
        case 2:                     return "Partly cloudy";
        case 3:                     return "Overcast";
        case 45: case 48:           return "Fog";
        case 51: case 53: case 55:  return "Drizzle";
        case 56: case 57:           return "Freezing drizzle";
        case 61: case 63: case 65:  return "Rain";
        case 66: case 67:           return "Freezing rain";
        case 71: case 73: case 75:  return "Snow";
        case 77:                    return "Snow grains";
        case 80: case 81: case 82:  return "Rain showers";
        case 85: case 86:           return "Snow showers";
        case 95:                    return "Thunderstorm";
        case 96: case 99:           return "Thunderstorm, hail";
        default:                    return "Unknown";
    }
}

static void drawDashboard() {
    const int x  = DASH_X + 12;
    const int xr = DASH_XR - 12;
    const int w  = xr - x;

    char greet[48];
    snprintf(greet, sizeof(greet), "%s", greetingText());
    gfxTextFit(greet, sizeof(greet), w, FS_GREETING, true);
    gfxText(x, kGreetY, greet, FS_GREETING, BLACK, true);

    char wd[16] = {0}, dm[16] = {0}, today[48];
    netFormatWeekday(wd, sizeof(wd));
    netFormatDayMonth(dm, sizeof(dm));
    if (wd[0] && dm[0]) snprintf(today, sizeof(today), "Today, %s %s", wd, dm);
    else                snprintf(today, sizeof(today), "Today");
    gfxTextFit(today, sizeof(today), w, FS_TODAY, true);
    gfxText(x, kDateY, today, FS_TODAY, BLACK, true);

    gfxHLine(x, xr, kRuleY, BLACK);

    int y = kDashTop;

    if (dataWeatherReady()) {
        const WeatherData& wth = dataWeather();
        char buf[48];

        const int diff = wth.tempToday - wth.tempYesterday;
        if (diff > 0)      snprintf(buf, sizeof(buf), "Warmer");
        else if (diff < 0) snprintf(buf, sizeof(buf), "Colder");
        else               snprintf(buf, sizeof(buf), "Same");
        gfxText(x, y, buf, FS_COMPARE, BLACK, true);
        y += gfxTextH(FS_COMPARE, true) + 8;

        if (diff == 0) snprintf(buf, sizeof(buf), "as yesterday");
        else           snprintf(buf, sizeof(buf), "than yesterday by %d°",
                                diff > 0 ? diff : -diff);
        gfxText(x, y, buf, FS_QUAL, BLACK);
        y += gfxTextH(FS_QUAL, false) + 24;

        char adv1[96], adv2[96];
        gfxTextWrap2(dataWeatherAdvice(), w, FS_SECTION, true,
                     adv1, sizeof(adv1), adv2, sizeof(adv2));
        gfxText(x, y, adv1, FS_SECTION, BLACK, true);
        const int advStep = gfxTextH(FS_SECTION, true) + 6;
        if (adv2[0]) gfxText(x, y + advStep, adv2, FS_SECTION, BLACK, true);
        y += advStep + gfxTextH(FS_SECTION, true) + 12;

        snprintf(buf, sizeof(buf), "Now %d°  High %d°  Low %d°",
                 wth.tempNow, wth.tempToday, wth.tempTodayMin);
        gfxTextFit(buf, sizeof(buf), w, FS_TEMP, false);
        gfxText(x, y, buf, FS_TEMP, BLACK);
        y += gfxTextH(FS_TEMP, false);
    } else {

        char st[48];
        snprintf(st, sizeof(st), "%s", dataStatusText());
        gfxTextFit(st, sizeof(st), w, FS_SECTION, false);
        gfxText(x, y, st, FS_SECTION, BLACK);
        y += gfxTextH(FS_SECTION, false);
    }

    y += 20;
    gfxHLine(x, xr, y, BLACK);
    y += 18;

    const int taskStep = gfxTextH(FS_TASK, false) + 8;

    if (dataTasksFetched()) {
        const int n = dataTaskCount();
        char buf[128];

        if (n > 0)
            snprintf(buf, sizeof(buf), "You have %d thing%s today",
                     n, (n == 1) ? "" : "s");
        else
            snprintf(buf, sizeof(buf), "No tasks, have a good one");
        gfxTextFit(buf, sizeof(buf), w, FS_TASK, true);
        gfxText(x, y, buf, FS_TASK, BLACK, true);
        y += taskStep;

        for (int i = 0; i < n && i < kDashTaskRows; i++) {
            const TaskItem& t = dataTask(i);
            if (t.timeLabel.length() > 0)
                snprintf(buf, sizeof(buf), "> %s  %s", t.timeLabel.c_str(), t.title.c_str());
            else
                snprintf(buf, sizeof(buf), "> %s", t.title.c_str());
            gfxTextFit(buf, sizeof(buf), w, FS_TASK, false);
            gfxText(x, y, buf, FS_TASK, BLACK);
            y += taskStep;
        }
    }
}

static const int kWxLeft   = DASH_X + 12;
static const int kWxLeftR  = DASH_XR - 12;
static const int kWxRight  = MENU_X + 12;
static const int kWxRightR = SCREEN_W - 12;
static const int kWxHeadY  = CONTENT_Y + 10;
static const int kWxRuleY  = CONTENT_Y + 52;
static const int kWxRowY   = CONTENT_Y + 68;
static const int kWxRowStep= 116;
static const int kWxCondDy = 40;

static void drawWeatherScreen() {
    gfxVLine(DASH_XR, CONTENT_Y, SCREEN_H - BAR_BOTTOM_H - 1, BLACK);

    gfxText(kWxLeft,  kWxHeadY, "TODAY",    FS_SECTION, BLACK, true);
    gfxText(kWxRight, kWxHeadY, "FORECAST", FS_SECTION, BLACK, true);
    gfxHLine(kWxLeft,  kWxLeftR,  kWxRuleY, BLACK);
    gfxHLine(kWxRight, kWxRightR, kWxRuleY, BLACK);

    if (!dataWeatherReady()) {
        char st[48];
        snprintf(st, sizeof(st), "%s", dataStatusText());
        gfxTextFit(st, sizeof(st), kWxLeftR - kWxLeft, FS_SECTION, false);
        gfxText(kWxLeft, kWxRuleY + 26, st, FS_SECTION, BLACK);
        return;
    }

    const WeatherData& w = dataWeather();
    char buf[48];
    int  y = kWxRuleY + 18;

    snprintf(buf, sizeof(buf), "Now %d°", w.tempNow);
    gfxText(kWxLeft, y, buf, FS_WX_TEMP, BLACK, true);
    y += gfxTextH(FS_WX_TEMP, true) + 17;

    snprintf(buf, sizeof(buf), "%s", weatherText(w.codeToday));
    gfxTextFit(buf, sizeof(buf), kWxLeftR - kWxLeft, FS_GREETING, true);
    gfxText(kWxLeft, y, buf, FS_GREETING, BLACK, true);
    y += gfxTextH(FS_GREETING, true) + 22;

    gfxHLine(kWxLeft, kWxLeftR, y, BLACK);
    y += 16;

    snprintf(buf, sizeof(buf), "High %d°   Low %d°", w.tempToday, w.tempTodayMin);
    gfxTextFit(buf, sizeof(buf), kWxLeftR - kWxLeft, FS_TODAY, true);
    gfxText(kWxLeft, y, buf, FS_TODAY, BLACK, true);
    y += gfxTextH(FS_TODAY, true) + 14;

    snprintf(buf, sizeof(buf), "Rain %d%%   %.1f mm", w.precipProb, w.precipSum);
    gfxText(kWxLeft, y, buf, FS_TEMP, BLACK);
    y += gfxTextH(FS_TEMP, false) + 9;

    snprintf(buf, sizeof(buf), "Wind %.1f m/s", w.windMax);
    gfxText(kWxLeft, y, buf, FS_TEMP, BLACK);
    y += gfxTextH(FS_TEMP, false) + 9;

    if (w.sunrise[0] && w.sunset[0])
        snprintf(buf, sizeof(buf), "Sunrise %s   Sunset %s", w.sunrise, w.sunset);
    else
        snprintf(buf, sizeof(buf), "Sunrise --:--   Sunset --:--");
    gfxText(kWxLeft, y, buf, FS_TEMP, BLACK);
    y += gfxTextH(FS_TEMP, false) + 28;

    gfxHLine(kWxLeft, kWxLeftR, y - 16, BLACK);

    const int diff = w.tempToday - w.tempYesterday;
    if (diff == 0) snprintf(buf, sizeof(buf), "Same as yesterday");
    else           snprintf(buf, sizeof(buf), "%s than yesterday by %d°",
                            diff > 0 ? "Warmer" : "Colder",
                            diff > 0 ? diff : -diff);
    gfxTextFit(buf, sizeof(buf), kWxLeftR - kWxLeft, FS_QUAL, false);
    gfxText(kWxLeft, y, buf, FS_QUAL, BLACK);

    for (int d = 0; d < WEATHER_FORECAST_DAYS; d++) {
        const DayForecast& f = w.next[d];
        const int ry = kWxRowY + d * kWxRowStep;

        gfxText(kWxRight, ry, f.label, FS_SECTION, BLACK, true);
        snprintf(buf, sizeof(buf), "%d°/%d°", f.tMax, f.tMin);
        gfxTextRight(kWxRightR, ry, buf, FS_SECTION, BLACK, true);

        snprintf(buf, sizeof(buf), "%s", weatherText(f.code));
        gfxTextFit(buf, sizeof(buf), kWxRightR - kWxRight, FS_TEMP, false);
        gfxText(kWxRight, ry + kWxCondDy, buf, FS_TEMP, BLACK);

        if (d + 1 < WEATHER_FORECAST_DAYS)
            gfxHLine(kWxRight, kWxRightR, ry + kWxRowStep - 30, BLACK);
    }
}

static const char* bottomHints() {

    if (g_screen == UI_NOTES)    return notesHints();
    if (g_screen == UI_NOTELIST) return notesListHints();
    if (g_screen == UI_CHECKLIST) return checklistHints();
    if (g_screen == UI_VOICE)    return voiceHints();
    if (g_screen == UI_WIFI)    return wsetHints();
    if (g_screen == UI_WXCFG)   return wxsetHints();
    if (g_screen == UI_STATUS)  return statusHints();
    if (g_screen == UI_CALENDAR) return calendarHints();
    if (g_screen == UI_EBOOK)   return bookHints();
    if (g_screen == UI_WEATHER) return "LEFT back";

    if (g_screen == UI_MAIN && g_level == ML_SYSTEM && g_sysIdx == SYS_EYES)
        return "UP/DOWN move   RIGHT toggle   LEFT back";

    return "UP/DOWN move   RIGHT open   LEFT back";
}

static void render() {
    gfxClear(WHITE);

    if (g_screen == UI_NOTES) {
        notesRender();
    } else if (g_screen == UI_NOTELIST) {
        notesListRender();
    } else if (g_screen == UI_CHECKLIST) {

        checklistRender();
    } else if (g_screen == UI_VOICE) {

        if (voiceScreen() == VSCR_CARD) drawMenu();
        voiceRender();
    } else if (g_screen == UI_WIFI) {

        drawMenu();
        wsetRender();
    } else if (g_screen == UI_WXCFG) {

        drawMenu();
        wxsetRender();
    } else if (g_screen == UI_STATUS) {

        drawMenu();
        statusRender();
    } else if (g_screen == UI_WEATHER) {
        drawWeatherScreen();
    } else if (g_screen == UI_CALENDAR) {

        calendarRender();
    } else if (g_screen == UI_EBOOK) {

        bookRender();
    } else {
        drawMenu();
        drawDashboard();
    }

    const bool recFrame = (g_screen == UI_VOICE) && (voiceScreen() == VSCR_REC);
    if (!recFrame) {
        drawTopBar();

        if (!(g_screen == UI_CHECKLIST && checklistEditing()))
            drawBottomBar(bottomHints());
    }

    gfxFlush();

    char clock[8];
    netFormatTime(clock, sizeof(clock));
    snprintf(g_lastClock, sizeof(g_lastClock), "%s", clock);
    g_lastData = dataState();
    g_lastNet  = netState();
    g_dirty = false;
}

void uiBegin() {
    g_screen   = UI_MAIN;
    g_level    = ML_ROOT;
    g_rootIdx  = 0;
    g_onIcons  = false;
    g_iconSlot = SLOT_REC;
    g_appIdx  = 0;
    g_funIdx  = 0;
    g_sysIdx  = 0;
    g_noteIdx = 0;
    g_voiceIdx = 0;
    g_memoIdx = 0;
    g_noteFromList = false;
    g_dirty   = true;
    g_lastClock[0] = 0;
    g_lastData = DATA_IDLE;
    g_lastNet  = netState();
    eyesBegin();

    pigeonBegin();
}

void uiMarkDirty() { g_dirty = true; }

bool uiRealtimeBusy() {
    return g_screen == UI_GAME || voiceBusy();
}

void uiTick() {

    voiceBackgroundTick();

    if (g_screen == UI_GAME) {
        pigeonTick();
        return;
    }

    if (g_screen == UI_NOTES) {
        notesTick();
        if (notesConsumeExit()) {

            bool deleted = notesConsumeDeleted();
            if (g_noteFromList || deleted) {
                notesListEnter();
                g_screen = UI_NOTELIST;
            } else {
                g_screen = UI_MAIN;
            }
            g_dirty = true;
        }
    } else if (g_screen == UI_NOTELIST) {
        int open = notesListConsumeOpen();
        if (open >= 0) {
            notesEnterExisting(open);
            g_noteFromList = true;
            g_screen = UI_NOTES;
            g_dirty  = true;
        } else if (notesListConsumeExit()) {
            g_screen = UI_MAIN;
            g_noteFromList = false;
            g_dirty  = true;
        }
    } else if (g_screen == UI_WIFI) {

        if (wsetConsumeDirty()) g_dirty = true;

        if (wsetConsumeExit()) {
            g_screen = UI_MAIN;
            g_dirty  = true;
        }
    } else if (g_screen == UI_WXCFG) {

        if (wxsetConsumeExit()) {
            g_screen = UI_MAIN;
            g_dirty  = true;
        }
    } else if (g_screen == UI_STATUS) {
        if (statusConsumeExit()) {
            g_screen = UI_MAIN;
            g_dirty  = true;
        }
    } else if (g_screen == UI_VOICE) {
        voiceTick();

        if (voiceConsumeCardEnter()) { g_level = ML_MEMO; g_memoIdx = 0; }
        if (voiceConsumeCardExit())   g_level = ML_VOICE;
        if (voiceConsumeDirty())    g_dirty = true;

        if (voiceConsumeExit()) {
            g_screen = UI_MAIN;
            g_dirty  = true;
        }

        if (voiceOwnsFrame()) return;
    } else if (g_screen == UI_CALENDAR) {

        if (dataState() != g_lastData) g_dirty = true;

        if (calendarConsumeExit()) {
            g_screen = UI_MAIN;
            g_dirty  = true;
        }
    } else if (g_screen == UI_CHECKLIST) {

        if (checklistConsumeExit()) {
            g_screen = UI_MAIN;
            g_dirty  = true;
        }
    } else if (g_screen == UI_EBOOK) {

        if (bookConsumeExit()) {
            bookLeave();
            g_screen = UI_MAIN;
            g_dirty  = true;
        }
    }

    char clock[8];
    netFormatTime(clock, sizeof(clock));
    if (strncmp(clock, g_lastClock, sizeof(g_lastClock)) != 0) g_dirty = true;

    if (dataState() != g_lastData) g_dirty = true;

    if (netState() != g_lastNet) g_dirty = true;

    eyesTick();

    if (dataState() != g_lastData) {
        const DataState ds = dataState();
        if (ds == DATA_WIFI_WAIT || ds == DATA_WEATHER || ds == DATA_WEATHER_WAIT ||
            ds == DATA_TASKS || ds == DATA_TASKS_WAIT || ds == DATA_ERROR)
            eyesLook(EYE_NET);
        else if (ds == DATA_READY)
            eyesLook(EYE_DATA);
    }
    if (netState() != g_lastNet) {
        if      (netState() == NET_FAILED) eyesLook(EYE_NET);
        else if (netState() == NET_OFF)    eyesLook(EYE_FORWARD);

    }

    if (eyesBusy()) g_dirty = true;

    if (g_dirty) render();

    if (g_screen == UI_VOICE && !g_dirty) voiceFrameSettled();
}

void uiHandleKey(const KeyEvent& ev) {
    if (ev.action == KACT_NONE) return;

    if (g_screen == UI_GAME) {
        if (ev.action == KACT_BACK) {
            g_screen = UI_MAIN;
            g_dirty  = true;
            gfxResetRefreshPolicy();
        } else {
            pigeonHandleKey(ev);
        }
        return;
    }

    if (g_screen == UI_NOTES) {
        notesHandleKey(ev);
        return;
    }

    if (g_screen == UI_NOTELIST) {
        notesListHandleKey(ev);
        return;
    }

    if (g_screen == UI_CHECKLIST) {
        checklistHandleKey(ev);
        return;
    }

    if (g_screen == UI_WIFI) {
        wsetHandleKey(ev);
        return;
    }

    if (g_screen == UI_WXCFG) {
        wxsetHandleKey(ev);
        return;
    }

    if (g_screen == UI_STATUS) {
        statusHandleKey(ev);
        return;
    }

    if (g_screen == UI_WEATHER) {
        if (ev.action == KACT_BACK) {
            g_screen = UI_MAIN;
            g_dirty  = true;
        }
        return;
    }

    if (g_screen == UI_VOICE) {
        if (voiceScreen() != VSCR_CARD || ev.action == KACT_BACK) {
            voiceHandleKey(ev);
            return;
        }
    }

    if (g_screen == UI_CALENDAR) {
        calendarHandleKey(ev);
        return;
    }

    if (g_screen == UI_EBOOK) {
        bookHandleKey(ev);
        return;
    }

    int count = menuItemCount();
    int* sel  = menuIndexPtr();

    const int  selBefore   = *sel;
    const bool iconsBefore = g_onIcons;

    const int  slotBefore  = g_iconSlot;

    switch (ev.action) {
        case KACT_UP:

            if (g_level == ML_ROOT) {
                if (!g_onIcons) {
                    if (g_rootIdx == 0) g_onIcons = true;
                    else                g_rootIdx--;
                } else if (g_iconSlot + 1 < SLOT_COUNT) {
                    g_iconSlot++;
                }
                g_dirty = true;
                break;
            }
            *sel = (*sel - 1 + count) % count;
            g_dirty = true;
            break;

        case KACT_DOWN:

            if (g_level == ML_ROOT && g_onIcons) {
                if (g_iconSlot > 0) g_iconSlot--;
                else { g_onIcons = false; g_rootIdx = 0; }
                g_dirty = true;
                break;
            }
            *sel = (*sel + 1) % count;
            g_dirty = true;
            break;

        case KACT_BACK:

            if (g_onIcons) {
                g_onIcons = false;
                g_rootIdx = 0;
                g_dirty = true;
            } else if (g_level != ML_ROOT) {
                g_level = ML_ROOT;

                g_onIcons = false;
                g_dirty = true;
            }
            break;

        case KACT_SELECT:
            if (g_level == ML_ROOT) {
                if (g_onIcons && g_iconSlot == SLOT_REC) {

                    voiceRecordRequest();
                    g_screen = UI_VOICE;
                    g_dirty  = true;
                } else if (g_onIcons) {

                    checklistEnter();
                    g_screen = UI_CHECKLIST;
                    g_dirty  = true;
                } else if (g_rootIdx == ROOT_APPS) {
                    g_level = ML_APPS;
                    g_dirty = true;
                } else if (g_rootIdx == ROOT_FUN) {
                    g_level = ML_FUN;
                    g_dirty = true;
                } else if (g_rootIdx == ROOT_SYSTEM) {
                    g_level = ML_SYSTEM;
                    g_dirty = true;
                } else if (g_rootIdx == ROOT_POWER) {
                    powerOffSequence();
                }
            } else if (g_level == ML_APPS) {
                if (g_appIdx == APP_NOTES) {

                    g_level  = ML_NOTES;
                    g_noteIdx = 0;
                    g_dirty  = true;
                } else if (g_appIdx == APP_CHECKLIST) {

                    checklistEnter();
                    g_screen = UI_CHECKLIST;
                    g_dirty  = true;
                } else if (g_appIdx == APP_VOICE) {

                    g_level   = ML_VOICE;
                    g_voiceIdx = 0;
                    g_dirty   = true;
                } else if (g_appIdx == APP_WEATHER) {

                    if (!dataWeatherReady()) dataRequestRefresh();
                    g_screen = UI_WEATHER;
                    g_dirty  = true;
                } else if (g_appIdx == APP_EBOOK) {

                    bookEnter();
                    g_screen = UI_EBOOK;
                    g_dirty  = true;
                } else if (g_appIdx == APP_CALENDAR) {

                    if (!dataTasksFetched()) dataRequestRefresh();
                    calendarEnter();
                    g_screen = UI_CALENDAR;
                    g_dirty  = true;
                }
            } else if (g_level == ML_FUN) {
                g_screen = UI_GAME;
                pigeonEnter();
            } else if (g_level == ML_SYSTEM) {
                if (g_sysIdx == SYS_WIFI) {
                    wsetEnter();
                    g_screen = UI_WIFI;
                    g_dirty  = true;
                } else if (g_sysIdx == SYS_WEATHER) {
                    wxsetEnter();
                    g_screen = UI_WXCFG;
                    g_dirty  = true;
                } else if (g_sysIdx == SYS_EYES) {

                    eyesSetEnabled(!eyesEnabled());
                    g_dirty = true;
                } else if (g_sysIdx == SYS_STATUS) {
                    statusEnter();
                    g_screen = UI_STATUS;
                    g_dirty  = true;
                } else if (g_sysIdx == SYS_REBOOT) {
                    hwReboot();
                }
            } else if (g_level == ML_NOTES) {
                if (g_noteIdx == NOTE_NEW) {
                    notesEnterNew();
                    g_noteFromList = false;
                    g_screen = UI_NOTES;
                    g_dirty  = true;
                } else if (g_noteIdx == NOTE_ALL) {

                    notesListEnter();
                    g_noteFromList = false;
                    g_screen = UI_NOTELIST;
                    g_dirty  = true;
                }
            } else if (g_level == ML_VOICE) {
                if (g_voiceIdx == VOICE_REC) {

                    voiceRecordRequest();
                    g_screen = UI_VOICE;
                    g_dirty  = true;
                } else if (g_voiceIdx == VOICE_LIST) {

                    voiceListEnter();
                    g_screen = UI_VOICE;
                    g_dirty  = true;
                }
            } else if (g_level == ML_MEMO) {
                switch (g_memoIdx) {
                    case MEMO_PLAY:       voicePlay();          break;
                    case MEMO_STOP:       voiceStopPlayback();  break;
                    case MEMO_TRANSCRIBE: voiceTranscribe();    break;
                    case MEMO_DELETE:     voiceDelete();        break;
                    case MEMO_BACK:
                        voiceCardLeave();
                        g_level = ML_VOICE;
                        break;
                    default: break;
                }
                g_dirty = true;
            }
            break;

        default:
            break;
    }

    if (*sel != selBefore || g_onIcons != iconsBefore || g_iconSlot != slotBefore)
        eyesLook(EYE_MENU);
}


