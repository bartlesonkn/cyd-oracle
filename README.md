# The Oracle: birth chart fortune teller for the Cheap Yellow Display

Firmware for the **ESP32-2432S028** ("Cheap Yellow Display", 2.8" ILI9341 320x240 + XPT2046 resistive touch),
written in C++ on the Arduino framework with PlatformIO. It also runs on an **ESP32-S3 SuperMini with a 2.4"
ST7789 and an EC11 knob** (see [SuperMini S3 build](#supermini-s3-build)).

A pixel-art fortune teller (glowing eyes and a mouth on black) talks to you in 8-bit text:

* **Onboarding**: name (on-screen keyboard), birth year / month / day, **birth hour and minute**
  (always asked, with an "I don't know" escape), then the **city you were born in and the city you live in**:
  type a few letters and pick from the matches. The city sets latitude, longitude and the time zone; the
  UTC offset at birth (daylight saving included) is worked out and shown for you to confirm, and the home
  clock follows daylight saving changes on its own. 8,684 cities (every city over 100k people, plus towns
  over 25k in the US, Canada, UK, Ireland, Australia and New Zealand). Not listed? Type the numbers instead.
* **CHART**: natal chart wheel with zodiac glyphs, equal houses, Ascendant/MC, planet glyphs and
  colour-coded aspect lines. Side list shows each planet's degree and sign. Tap a planet for its meaning,
  **READ** for the full breakdown (Big Three, every planet by sign and house, rising sign and chart ruler,
  Midheaven, element/modality balance, strongest aspects). **TODAY** overlays today's sky (transits).
* **TODAY**: daily personalised reading from today's transits to your natal chart, the Moon's sign of the day,
  Love / Work / Energy stars, lucky number and colour.
* **TAROT**: daily card from the full 78-card 1909 Rider-Waite-Smith deck (upright or reversed, the same card all day), plus THE DECK: browse every card with its picture, scene, and upright and reversed meanings.
* **EMAIL** (under MORE): sends the chart placements, full breakdown, today's reading and tarot card as an email. Uses Gmail with an app password (or any SMTP server with SSL on port 465).
  A full-screen card back; tap to flip it, tap again and the Oracle explains it, tied to today's Moon and your Sun sign.
* **SETUP**: edit birth data, pick a WiFi network and type its password (time comes from NTP),
  set the date by hand, recalibrate touch.

Planet positions are computed on the device (Paul Schlyter's method with the main perturbation terms).
Checked against PyEphem for random dates 1930-2040: every planet within 0.06 degrees; the computed
Ascendant sits on the eastern horizon to within 0.01 degrees.

![screens](screenshots.png)

## SuperMini S3 build

Same Oracle, second build target `supermini-s3`: ESP32-S3 SuperMini (4 MB flash, 2 MB PSRAM), 2.4" ST7789
240x320 (no touch), EC11 rotary encoder with push switch and a KO button. Wiring:

| Signal | GPIO | | Signal | GPIO |
|---|---|---|---|---|
| SCL (SCLK) | 12 | | Encoder A | 4 |
| SDA (MOSI) | 11 | | Encoder B | 5 |
| CS | 10 | | Encoder PUSH | 6 |
| DC | 9 | | KO (BACK) | 13 |
| RES | 8 | | BOOT (also BACK) | 0 |
| BLK | 7 | | WS2812 LED | 48 |

Controls: every screen keeps its buttons; **turn** the knob to move the white highlight, **press** to choose,
**hold** (about a second) to skip a long speech. **KO** (or BOOT) is BACK / CANCEL; on the keyboard and
number pad it deletes a character, and holding it cancels. On text pages KO skips ahead.
SETUP > INVERT COLOURS flips the panel inversion if colours look like a negative.

Build `pio run -e supermini-s3`, or take `oracle-supermini-s3-merged.bin` from the release / Actions run
and flash it at 0x0 (Adafruit WebSerial ESPTool, or
`esptool.py --chip esp32s3 write_flash 0x0 oracle-supermini-s3-merged.bin`). Download mode: hold BOOT,
tap RST, release BOOT; tap RST after flashing. If the knob turns the wrong way set `-DENC_REVERSE=1`,
if it needs two clicks per step set `-DENC_STEPS=2` in `platformio.ini`.

## Build and flash

1. Install [VS Code](https://code.visualstudio.com/) and the **PlatformIO IDE** extension
   (or `pip install platformio` for the command line).
2. Open this folder in VS Code (File > Open Folder). PlatformIO downloads the ESP32 toolchain and
   the two libraries (TFT_eSPI, XPT2046_Touchscreen) on the first build. All TFT_eSPI pin settings are in
   `platformio.ini`, so you do **not** need to edit TFT_eSPI's `User_Setup.h`.
3. Plug the CYD in by USB. If no serial port appears, install the CH340 USB driver.
4. Click **Upload** (the arrow in the PlatformIO toolbar), or run:

   ```
   pio run -t upload
   pio device monitor        # optional, 115200 baud
   ```

   If the upload stalls at "Connecting...", hold the **BOOT** button on the board until it starts.

## Flashing with esptool

**Prebuilt firmware:** every push to `main` is built by GitHub Actions and published on the
repo's [Releases page](../../releases/tag/latest) as `oracle-merged.bin`. Download it and run the command below.

Every build also writes one combined image, `.pio/build/cyd/oracle-merged.bin`. Flash it at offset 0:

```
esptool.py --chip esp32 --port COM3 --baud 921600 write_flash 0x0 oracle-merged.bin
```

(Use your own port: `COM3` on Windows, `/dev/ttyUSB0` on Linux, `/dev/cu.usbserial-*` on macOS. Newer esptool
releases call it `esptool` and accept the same arguments. If it can't connect, hold BOOT while it says "Connecting...".)

Or flash the separate files from `.pio/build/cyd/`, plus `boot_app0.bin` from PlatformIO's
`packages/framework-arduinoespressif32/tools/partitions/` folder:

```
esptool.py --chip esp32 --port COM3 --baud 921600 write_flash -z \
  0x1000 bootloader.bin 0x8000 partitions.bin 0xe000 boot_app0.bin 0x10000 firmware.bin
```

Use `pio run` to build without uploading. If the code is in a GitHub repo, the included workflow
(`.github/workflows/build.yml`) builds it on every push and attaches the .bin files to the run.

## First boot

1. Touch calibration: tap the two crosshairs.
2. The Oracle introduces itself and asks for your birth details. Lat/long: look up your birth town on any map
   (north and east are positive, so New York is 40.7, -74.0). UTC offset: use the one in effect on your birthday,
   including daylight saving (New York in summer is -4).
3. Give it the date: choose **WIFI** (pick your network and type the password) or **ENTER DATE**.
   The CYD has no clock battery, so after a power cut it re-syncs over WiFi or asks again.

Tapping during speech shows the rest of the page at once; **press and hold** to skip the whole speech.
The RGB LED on the back glows purple and pulses while the Oracle talks.

## If something looks wrong

| Symptom | Fix in `platformio.ini` / `include/config.h` |
|---|---|
| Colours inverted (black looks white) | toggle `-DTFT_INVERSION_ON=1` (on by default) |
| Mirrored or garbled picture | swap `-DILI9341_2_DRIVER=1` for `-DILI9341_DRIVER=1` (or `-DST7789_DRIVER=1` on 2-USB boards) |
| Picture upside down | `ROT_LANDSCAPE 3` and `ROT_PORTRAIT 2` in `include/config.h` |
| Taps land in the wrong place | SETUP > CALIBRATE TOUCH |

## Code map

| File | What it does |
|---|---|
| `src/main.cpp` | Menus, onboarding, WiFi and date screens |
| `src/oracle.cpp` | Pixel-art face, typing dialog, keypad, keyboard, list menus |
| `src/astro.cpp` | Ephemeris: planets, Ascendant, Midheaven, retrograde |
| `src/texts.cpp` | Chart breakdown and daily reading text |
| `src/chartview.cpp` | Chart wheel drawing and taps |
| `src/tarot.cpp` | Card back (drawn to the same size as the card scans), flip animation, daily draw, deck catalog |
| `src/deck.cpp` | All 78 cards: names, keywords, scene descriptions, upright and reversed meanings |
| `src/mail.cpp` | Email the chart + reading (SMTP over TLS, Gmail app password) |
| `src/store.cpp` | Saved profiles (with home time zone), clock, NTP |
| `src/glyphs.h` | Zodiac and planet glyph bitmaps (made by `tools/make_glyphs.py`) |
| `src/cities.cpp`, `src/cities_data.h` | City search and time zone rules (generated by `tools/make_cities.py` from GeoNames, CC BY 4.0) |
| `src/hw_cyd.cpp`, `src/hw_s3.cpp` | Board layers: touch on the CYD, knob + buttons on the SuperMini S3 |
| `sim/` | PC simulator: compiles the firmware with g++ against mock libraries and saves screenshots |

Running the simulator (Linux/macOS, needs g++):

```
cd sim
g++ -std=c++17 -O1 -w -Imock -I../include -I../src ../src/*.cpp sim.cpp -o simbin
./simbin outdir 8000 $(date +%s) prefs_nova.txt < s5.txt     # writes .ppm screenshots to outdir/
# SuperMini S3 (knob) version: script lines are "R n shot" (turn), "P ms shot" (press), "B ms shot" (KO)
g++ -std=c++17 -O1 -w -DBOARD_SUPERMINI_S3 -DSIM_KNOB -Imock -I../include -I../src ../src/*.cpp sim.cpp -o sims3
```
