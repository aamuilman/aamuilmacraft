#pragma once
#include <Arduino.h>

#define FW_VERSION      "v1.0"

#define SCREEN_W        800
#define SCREEN_H        480

#define BAR_TOP_H       40
#define BAR_BOTTOM_H    34
#define CONTENT_Y       BAR_TOP_H
#define CONTENT_H       (SCREEN_H - BAR_TOP_H - BAR_BOTTOM_H)

#define DASH_COL_W      496
#define DASH_X          0
#define DASH_XR         (DASH_COL_W - 1)
#define MENU_X          DASH_COL_W

#define FRAME_ROTATE    ROTATE_0
#define FRAME_MIRROR    MIRROR_NONE

#define MAX_PARTIAL_RUN            8
#define FULL_REFRESH_DIFF_PERCENT  30

#define GAME_MAX_PARTIAL_RUN       24
#define GAME_DIFF_PERCENT          45

#define GFX_FB_IN_PSRAM 1

#define EPD_SPI_HW      1
#define EPD_SPI_HZ      20000000

#define EPD_BUSY_ASSERT_TIMEOUT_MS  100
#define EPD_BUSY_POLL_MS            1
#define EPD_UPDATE_TIMEOUT_MS       5000

#define NOTES_DIR           "/notes"
#define NOTES_MAX_BYTES     8192
#define NOTES_AUTOSAVE_MS   5000
#define NOTE_NAME_MAX       24
#define NOTE_TITLE_MAX      44
#define NOTE_LIST_MAX       24

#define NOTES_PATH          "/notes.txt"

#define CHECKLIST_PATH      "/checklists.txt"
#define CHECKLIST_TMP_PATH  "/checklists.tmp"
#define CHECKLIST_FILE_MAX  16384
#define CHECKLIST_LIST_MAX  24
#define CHECKLIST_NAME_MAX  32
#define CHECKLIST_ITEM_MAX  32
#define CHECKLIST_TEXT_MAX  40

#define WIFI_PANEL_MAX      64

#define I2C_SDA         41
#define I2C_SCL         42

#define SD_CLK          16
#define SD_CMD          17
#define SD_D0           15
#define SD_D1           7
#define SD_D2           8
#define SD_D3           18

#define AUDIO_MCLK_PIN      13
#define AUDIO_BCLK_PIN      14
#define AUDIO_LRCK_PIN      47
#define AUDIO_MIC_PIN       21
#define AUDIO_SPK_PIN       48
#define AUDIO_PA_PIN        39

#define AUDIO_SAMPLE_RATE   24000
#define VOICE_MAX_SECONDS   60
#define VOICE_DIR           "/memos"
#define VOICE_MAX_FILES     64

#define VOICE_BUF_SAMPLES   1024

#define VOICE_REC_DMA_DESC  48

#define BOOT_STOP_MS        80

#define SAVED_HOLD_MS       2500

#define BLOT_STEP           30

#define REC_FULL_EVERY      16

#define BLOT_FIT            0.960f

#define BLOT_ASPECT         1.28f

#define BLOT_T              0.76f
#define BLOT_BW             2.15f

#define BLOT_GROW           1.55f

#define BLOT_GRID_MM        5.0f
#define BLOT_GRID_DOT       3

#define REC_FIELD_DOTS      1
#define DM_FREQ         2.20f

#define DM_GAMMA        0.80f

#define DM_BIAS        -0.05f

#define DM_CELL         8

#define DM_SPEED_PER_S  0.13f

#define AUDIO_VOLUME        75

#define ENC_UP_PIN      4
#define ENC_PRESS_PIN   5
#define ENC_DOWN_PIN    6

#define STT_URL             "https://api.groq.com/openai/v1/audio/transcriptions"
#define STT_MODEL           "whisper-large-v3-turbo"
#define STT_BOUNDARY        "----CyberdeckVoiceNoteBoundary"
#define STT_TIMEOUT_MS      90000
#define GROQ_API_KEY        ""

#define STT_KEY_PRESENT     (sizeof(GROQ_API_KEY) > 1)

#define VOICE_TEXT_MAX      (24 * 1024)

#define BOOT_SPLASH_MS  2000

#define POWERON_PATH    "/poweron.png"
#define POWEROFF_PATH   "/poweroff.png"

#define LOADER_W        260
#define LOADER_H        10
#define LOADER_BOTTOM   44
#define LOADER_FILL_W   72
#define LOADER_STEP_MS  60

#define ICONS_DIR       "/icons"
#define ICON_TOPBAR_H   24
#define ICON_MENU_H     34
#define ICON_ALPHA_MIN  128
#define ICON_FILE_MAX   65536
#define ICON_SRC_MAX    64

#define BATT_ICON_FULL  95

#define CARDKB_ADDR     0x5F

#define KEY_LEFT        0xB4
#define KEY_UP          0xB5
#define KEY_DOWN        0xB6
#define KEY_RIGHT       0xB7
#define KEY_ENTER       0x0D
#define KEY_ESC         0x1B
#define KEY_BACKSPACE   0x08
#define KEY_TAB         0x09

#define KEY_DEL         0x7F

#define WIFI_CONNECT_TIMEOUT_MS  15000
#define NTP_SERVER_1    "pool.ntp.org"
#define NTP_SERVER_2    "time.nist.gov"
#define TIMEZONE_OFFSET 0
#define TIMEZONE_DST    0

#define WIFI_SCAN_MAX        24
#define WIFI_SSID_MAX        33

#define WIFI_SCAN_TIMEOUT_MS 15000

#define NET_FAIL_SHORT_MAX   16

#define RTC_MIN_YEAR    2020
#define RTC_MIN_EPOCH   1577836800UL

#define RTC_WRITE_PERIOD_MS  (24UL * 60UL * 60UL * 1000UL)

#define DATA_NET_QUIET_MS        5000

#define DATA_REQ_EXTRA_MS        25000

#define NET_WORKER      1
#define NET_TASK_CORE   0
#define NET_TASK_STACK  12288
#define NET_TASK_PRIO   1

#define DEFAULT_WEATHER_LAT  "0.00"
#define DEFAULT_WEATHER_LON  "0.00"

#define WEATHER_COORD_MAX   12

#define NVS_WX_LAT          "wlat"
#define NVS_WX_LON          "wlon"

#define WEATHER_URL_HEAD    "https://historical-forecast-api.open-meteo.com/v1/forecast?latitude="
#define WEATHER_URL_QUERY   "&daily=weather_code,temperature_2m_max,temperature_2m_min," \
                            "precipitation_sum,precipitation_probability_max,wind_speed_10m_max," \
                            "uv_index_max,sunrise,sunset" \
                            "&current=temperature_2m,weather_code,wind_speed_10m" \
                            "&past_days=1&forecast_days=4&timezone=auto" \
                            "&wind_speed_unit=ms"
#define WEATHER_TIMEOUT_MS  8000

#define WEATHER_FORECAST_DAYS   3

#define TODOIST_URL_PATH    "/todoist.txt"
#define TODOIST_URL_MAX     1024
#define TODOIST_TIMEOUT_MS  8000

#define TODO_MAX_SHOWN      3


#define NVS_NAMESPACE   "cyberdeck"

#define DEFAULT_WIFI_SSID   ""
#define DEFAULT_WIFI_PASS   ""

#define FS_CLOCK        30
#define FS_BAR          17
#define FS_GREETING     54

#define FS_QUAL         26

#define FS_TODAY        36
#define FS_COMPARE      56

#define FS_TEMP         26

#define FS_TASK         30
#define FS_SECTION      38

#define FS_BODY         38
#define FS_MENU         40
#define FS_MENU_TITLE   30
#define FS_SPLASH       88
#define FS_WX_TEMP      88

#define FS_NOTE         26

#define PIGEON_ASSET_DIR    "/pigeon"

#define PIGEON_SPOT_COUNT   20
#define PIGEON_MAX          20

#define PIGEON_SIT_MS       20000
#define PIGEON_EAT_MS       10000

#define PIGEON_SPEED_MIN    45.0f
#define PIGEON_SPEED_MAX    75.0f
#define PIGEON_FOOD_SPEED   75.0f

#define PIGEON_SPAWN_MIN_MS 1500
#define PIGEON_SPAWN_MAX_MS 4300

#define PIGEON_FLY_FRAME_MS  220
#define PIGEON_EAT_FRAME_MS  260

#define PIGEON_HAND_FRAMES   4

#define PIGEON_FOOD_X       400
#define PIGEON_FOOD_Y       393
#define PIGEON_GATHER_R     32
#define PIGEON_GATHER_STEP  10

#define PIGEON_HAND_X       270
#define PIGEON_HAND_Y       0

#define PIGEON_SPRITE_HALO  1

#define PIGEON_EXIT_MARGIN  55

#define PIGEON_PLAQUE_X     27
#define PIGEON_PLAQUE_Y     8
#define PIGEON_PLAQUE_W     129
#define PIGEON_PLAQUE_H     40

#define PIGEON_FLUSH_MS     250
#define PIGEON_HINT_MS      3000

#define PIGEON_BTN_PIN      0
#define PIGEON_NVS_NS       "pigeon"

#define PIGEON_DITHER       1
#define PIGEON_INK_THRESHOLD 150

#define FS_PIGEON_SCORE     34
#define FS_PIGEON_HINT      34

#define BOOKS_DIR           "/books"
#define BOOKS_MAX_FILES     64
#define BOOK_NAME_MAX       64

#define BOOK_TITLE_MAX      128

#define FS_BOOK             38
#define BOOK_LINE_GAP_PCT   0
#define BOOK_PARA_INDENT    30

#define BOOK_LEFT           46
#define BOOK_RIGHT          46
#define BOOK_HEAD_H         34
#define BOOK_PAD_TOP        12
#define BOOK_PAD_BOTTOM     12

#define BOOK_CHAPTER_MAX    (160 * 1024)
#define BOOK_LINES_MAX      3000

#define SHELF_BOX_X         24
#define SHELF_BOX_Y         62
#define SHELF_INFO_X        296
#define SHELF_LIST_X        296
#define SHELF_LIST_Y        240
#define SHELF_ROW_H         46

#define COVER_MAX_W         240
#define COVER_MAX_H         330

#define BOOK_NVS_LAST       "bk_last"
