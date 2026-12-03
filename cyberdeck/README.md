# Cyberdeck

A pocket e-paper terminal with a screen that redraws in a couple of seconds and
keeps its last frame when you switch it off. An ESP32-S3, a 3.97" panel, a
keyboard smaller than your thumb, and firmware that turns the whole thing into a
clock, a weather station, a calendar, a notebook, an e-book reader, a voice
recorder, and a game about feeding pigeons.

It is not a desk ornament. It runs off a battery, so it goes in a bag and turns
up wherever you want a screen that is not a phone — and it keeps its last frame
on the glass after you switch it off, which is more than your phone manages.

Hardware: a Waveshare ESP32-S3 board with a 3.97 inch e-paper panel (800×480,
SSD1677) — the panel is the
[3.97" e-Paper HAT+ (G)](https://www.waveshare.com/product/displays/e-paper/epaper-2/3.97inch-e-paper-hat-plus-g.htm)
— an M5Stack CardKB v1.1 keyboard on I2C ([m5stack.com](https://m5stack.com)),
a microSD card, and a USB-C data cable, not the charge-only kind.

How it works, in motion: [@aamuilmacraft on Instagram](https://instagram.com/aamuilmacraft).

## This is version one

It boots, it draws, it talks to Wi-Fi, and it survives being switched off. It
is also the first public release, so the rough edges are real: the time zone is
a `#define` in `config.h`, there is no on-device settings screen for it, and
anything that sounds like a settings menu is three keys and a reboot in a
trench coat.

If it breaks, the issue tracker is open. If it works, star it. If it does
neither, the license says you may keep it anyway.

## What it does

The panel is split in two: menu on the right, dashboard on the left.

* **Dashboard** — a greeting that changes with the hour and the day of the
  year, today's date, the weather with a rude comparison to yesterday, a
  clothing recommendation, and up to three Todoist tasks due today.
* **APPS** — Voice notes, Notes, Checklists, Weather, Calendar, E-book.
* **FUN** — PIGEON. Feed the birds. The birds do not thank you.
* **SYSTEM** — Wi-Fi, Weather coordinates, Eyes (the idle animation in the top
  bar), Status, Reboot.
* **Power off** — says goodbye, parks the panel, cuts the power.

The top bar shows the clock, battery and Wi-Fi. The bottom bar shows whatever
the current screen thinks you should press. Four arrows and Enter are the whole
interface; there is no touchscreen and nothing to get lost in.

## Before you flash

You need:

* a Waveshare ESP32-S3 3.97 inch e-paper board — the one with the AXP2101 and
  the ES8311, because the pin map in `config.h` assumes it. The panel is the
  [3.97" e-Paper HAT+ (G)](https://www.waveshare.com/product/displays/e-paper/epaper-2/3.97inch-e-paper-hat-plus-g.htm)
* an M5Stack CardKB v1.1 keyboard, from [m5stack.com](https://m5stack.com).
  Wire it GND→GND, **3V3**→VCC, SDA→SDA, SCL→SCL. Do not use the 5 V pin; that
  rail only exists while USB is plugged in, and the keyboard will take the I2C
  bus down with it when it loses power
* a FAT32 microSD card, 8 GB is plenty
* Arduino IDE 2.x, or `arduino-cli` if you like your tools with fewer windows
* the **ESP32** board package by Espressif (tested with 3.3.11)
* four libraries: **ArduinoJson**, **PNGdec**, **JPEGDEC**, **XPowersLib**

The sketch needs the 3 MB app partition. In Arduino IDE pick:

```
Board:            ESP32S3 Dev Module
PSRAM:            OPI PSRAM
Flash Size:       16MB
Partition Scheme: 16M Flash (3MB APP / 9.9MB FATFS)
USBMode:          Hardware CDC and JTAG
CDCOnBoot:        Enabled
```

The repository includes `build_opt.h`. It raises
`PNG_MAX_BUFFERED_PIXELS` so an 800-pixel-wide PNG does not get rejected as if
it were corrupt. Leave it alone.

Serial monitor: nothing. The build is silent — it writes nothing to the serial
port and keeps no log files on the card. The port is used only for flashing.

## The case

Two printable halves in `case/`: `cyberdecktop.stl` and `cyberdeckbottom.stl`.
Plain binary STL in millimetres, 132 × 117 mm across and about 10 mm deep each.
GitHub renders them in 3D, so you can spin them around before you slice. It
beats carrying a bare board around in a pocket and calling that a design.

## Flash it

Arduino IDE:

1. Boards Manager → install **esp32** by Espressif.
2. Library Manager → install **ArduinoJson**, **PNGdec**, **JPEGDEC**,
   **XPowersLib**.
3. Open `cyberdeck.ino`, select the port that looks like `usbmodem…`, hit
   **Upload**.

Terminal people:

```sh
arduino-cli core install esp32:esp32
arduino-cli lib install ArduinoJson PNGdec JPEGDEC XPowersLib
arduino-cli compile -b "esp32:esp32:esp32s3:PSRAM=opi,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,USBMode=hwcdc,CDCOnBoot=cdc" .
arduino-cli upload  -b "esp32:esp32:esp32s3:PSRAM=opi,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,USBMode=hwcdc,CDCOnBoot=cdc" -p /dev/cu.usbmodemXXXX .
```

No port in the list? Nine times out of ten it is the cable. The board also
disappears from USB when it runs on battery — that is the board, not the
firmware.

## First boot

The panel is e-paper, so the first frame takes a couple of seconds and the
boot image may look like it is stuck. It is not stuck; e-paper just takes a
moment to agree.

Set up the useful bits:

1. Copy `sd-card/pigeon/` to the root of the SD card as `/pigeon/`, and
   `sd-card/icons/` as `/icons/`. That gives the Pigeon game its sprites and
   the top bar its PNG icons. Both are optional. You can also copy
   `sd-card/poweron.png` and `sd-card/poweroff.png` to the card root as
   `/poweron.png` and `/poweroff.png` for full-screen power art; without them
   the firmware draws its own splash.
2. **SYSTEM → Wi-Fi** — scan, pick your network, type the password on the
   CardKB, choose **Save and connect**.
3. **SYSTEM → Weather** — enter latitude and longitude. Yes, the defaults are
   0,0, which is the Gulf of Guinea. The forecast there is accurate and
   useless.
4. Optional: put a Todoist iCal feed URL in `/todoist.txt` on the SD card (see
   below).
5. Optional: for voice transcription, put a Groq API key into
   `GROQ_API_KEY` in `config.h` and flash again. No key ships in this
   repository, and the transcription screen will say so.

Settings are stored in NVS on the device. Nothing personal ends up in this
repository.

## The Todoist file

Todoist does not let you read tasks without an account, so the firmware reads
the iCal export instead. Get the feed URL from Todoist (Settings → Integrations
→ Calendar, or the "Add to calendar" entry), then create a plain text file at
the root of the SD card:

```
/todoist.txt
```

Put the URL on one line, and nothing else:

```
https://ext.todoist.com/export/ical/todoist?user_id=YOUR_ID&ical_token=YOUR_TOKEN&r_factor=6144
```

`todoist.txt.example` in this repository shows the shape. The firmware reads the
file once, before the first task fetch, trims the line ending, and refuses to
make a network request if the file is missing, empty, or does not start with
`http`. Change the URL, reboot, done.

The export is iCal, not the REST API. Tasks without a date do not appear in the
export at all, so they will not appear on the device either. That is a Todoist
feature, not a firmware bug.

## SD card layout

The card is optional for booting, but most of the interesting screens need it.

| Path | What it is |
| --- | --- |
| `/todoist.txt` | one-line iCal feed URL, optional |
| `/books/` | `.epub` and `.txt` books for the E-book app |
| `/notes/` | created automatically; plain-text notes |
| `/memos/` | created automatically; WAV voice notes |
| `/checklists.txt` | created and seeded automatically |
| `/pigeon/` | Pigeon sprites; copy `sd-card/pigeon/` to the card root |
| `/icons/` | top-bar icons; copy `sd-card/icons/` to the card root |
| `/poweron.png`, `/poweroff.png` | full-screen power art; copy `sd-card/poweron.png` and `sd-card/poweroff.png` to the card root |

The repository ships the Pigeon payload under `sd-card/pigeon/`, the top-bar
icons under `sd-card/icons/`, and the power art as `sd-card/poweron.png` and
`sd-card/poweroff.png`. Copy them to the card root as `/pigeon/`, `/icons/`,
`/poweron.png` and `/poweroff.png`. The game needs its sprites; the icons and
the power art are optional — without `/icons/`, the firmware draws vector
icons itself, and without the power art it draws its own splash.

The icon set is these nine files: `bat_usb.png`, `bat_10.png`, `bat_25.png`,
`bat_50.png`, `bat_75.png`, `bat_100.png`, `wifi_yes.png`, `wifi_no.png`,
`power.png`. They are scaled to 24 px high in the top bar; 44×44 RGBA works
well (`power.png` is 64×64).

## Keys

The CardKB is the whole input. Four arrows, Enter and Esc do everything; the
key count is not a personality test.

| Key | Action |
| --- | --- |
| **Up / Down** | Move the cursor |
| **Right** | Open, toggle, or confirm |
| **Left** | Back |
| **Enter** | Confirm / new line in the note editor |
| **Esc** | Cancel editing |
| **BOOT**, hold ~3 s | Reboot the board in software |
| **PWR**, tap | Wake the board (it goes to the PMIC, not the CPU) |
| **PWR**, hold ~1.5 s | Cut the power |

Inside the Pigeon game, letter keys and Space also work; the game is not
picky about which key means "feed the birds".

## E-paper reality

A partial update lands in about 560 ms; a full repaint takes about 2.1 s and is
the one that flashes. The firmware uses partial updates most of the time and
falls back to a full one when the accumulated ghosting gets embarrassing. A
couple of seconds is not video, but it is quick enough that the thing feels like
a screen and not a slideshow. When the screen pauses for half a second, it is
not hung; it is drawing.

Do not expect video or 60 fps.

## Power

The board's **PWR** button is wired to the AXP2101 PMIC, not to the ESP32. A
short press powers the board on; a long press cuts the power at the PMIC. The
firmware can also shut down politely through **Power off** in the root menu,
which says goodbye first.

The thing runs from its Li-Po with no cable, which is the entire reason it
counts as portable. The panel keeps showing its last frame after the power is
cut. That is normal for e-paper and is not a sign that the board is still alive.

## Version one, and honest about it

This is v1. It boots, it draws, it fetches weather, it reads a book, it records
a memo, and it shuts up when told. No theme editor, no plugin system, no
battery calibration wizard, and no settings menu worth the name. The time zone
is still a `#define`, and I know.

If people build it, star it, or send the sort of angry issue that suggests
somebody cares, it keeps growing. If the repo stays quiet, so be it: this is a
personal project that already does what I wanted it to do, and I am perfectly
capable of enjoying my own pigeon game in silence.

Either way, issues and sane pull requests are welcome. Complaints about the
refresh rate will be read, nodded at, and filed under "e-paper".

## Legal, or the part everyone skips

* **MIT, as-is.** The firmware is provided under the MIT license in `LICENSE`,
  without warranty of any kind, express or implied — no fitness for a purpose,
  no merchantability, no guarantee that it will not eat your SD card. Third-party
  code, fonts and libraries keep their own licenses; the texts are in
  `licenses/`. You build and run this at your own risk.
* **No affiliation.** This is an independent project. It is not made, endorsed,
  sponsored or supported by Waveshare, M5Stack, Todoist, Groq, Open-Meteo,
  Espressif, JetBrains or Google. Product names and trademarks belong to their
  owners and are used only to say what the thing plugs into.
* **Hardware is your problem.** This project talks to a lithium battery, a
  charger and a power-management IC. Use a protected cell and a charger you
  trust. Check polarity before you solder, do not short the rails, and do not
  leave a bare cell on a desk to think about its choices. If you change the PMIC
  setup, the power path or the shutdown code, you are on your own. I am not
  liable for a dead board, a swollen battery, a fire, or a USB port that stops
  speaking to you.
* **Your keys, your accounts.** Wi-Fi credentials, coordinates, notes, memos
  and the Todoist and Groq tokens you provide are yours. Settings live in NVS
  on the board, and anyone with physical access to the board can read them — so
  treat a second-hand cyberdeck like a second-hand phone. Nothing leaves the
  device except the requests listed below.
* **Your data on the card.** Books, notes and memos are plain files on a FAT32
  card. There is no encryption and no backup. Pull the card and copy what
  matters; do not expect me to recover it, and do not blame the firmware when a
  cheap card dies.
* **The microphone.** The voice-notes feature records what you point it at.
  Recording other people without their consent is illegal in a lot of places
  and rude in the rest. That is on you.
* **Network services.** The device talks to these, and only when you ask it to:

  * NTP (`pool.ntp.org`, `time.nist.gov`) for the clock
  * Open-Meteo for the weather
  * the Todoist iCal URL you put in `/todoist.txt`
  * Groq for voice transcription, only if you put a key in `config.h`

  Those services have their own terms and privacy policies. The firmware sends
  them nothing except the requests above; there is no telemetry, no analytics,
  no update check, no account, no phone-home. What they do with a request is
  between you and them.
* **No promises of correctness.** The weather can be wrong, the clock can
  drift, the greeting can be rude, and the pigeon does not care. This is a
  personal project shared as it is, not a product with a support contract.

The Pigeon sprites in `sd-card/pigeon/`, the top-bar icons in `sd-card/icons/`,
the power art in `sd-card/poweron.png` and `sd-card/poweroff.png`, and the case
models in `case/` are my own work and are covered by the MIT license above.
