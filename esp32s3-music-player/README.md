# ESP32-S3 music player

Two separate PlatformIO firmwares for the same hardware:

| Folder | What it is |
|---|---|
| `screen-test/` | Hardware bring-up: display, backlight, encoder, K0 key, battery reader |
| `player/` | The music player: SD music, internet radio, radio recording |

## Hardware and wiring

ESP32-S3 Super Mini (4 MB flash, 2 MB PSRAM), 2.4" ST7789 240x320 SPI TFT board with an EC11 rotary
encoder (header `GND VCC SCL SDA RES DC CS BLK A B PUSH K0`), PCM5102 I2S DAC, micro SD module
(3.3 V only), LiPo with a 10k/10k voltage divider.

| Part | Signal | GPIO |
|---|---|---|
| TFT | SCL / SDA / CS / DC | 12 / 11 / 10 / 9 |
| TFT | RES | tied to 3.3 V (software reset) |
| TFT | BLK (backlight, PWM) | 16 (back pad) |
| TFT | VCC / GND | 3.3 V / GND |
| Encoder | A / B / PUSH | 7 / 8 / 43 (43 is labelled TX) |
| Key | K0 (square button) | 14 (back pad) |
| SD card (own SPI bus) | SCK / MOSI / MISO / CS | 2 / 1 / 44 / 13 |
| PCM5102 | BCK / LRCK / DIN | 4 / 5 / 6 (SCK, FMT, FLT, DEMP to GND; XSMT to 3.3 V) |
| Battery | divider midpoint (+100 nF to GND) | 3 |

## Screen test

Build and flash: open `screen-test/` in VS Code with the PlatformIO extension and press Upload, or run
`pio run -t upload`. Serial monitor: `pio device monitor` (115200).
Without PlatformIO: flash `firmware.factory.bin` at address 0x0 with the Espressif web flasher
(https://espressif.github.io/esptool-js/) in Chrome.
If the board doesn't show up, hold BOOT, tap RESET, release BOOT, then upload again.

If the picture is shifted or the red frame on page 3 misses an edge, the panel needs offsets
(some ST7789 boards are 240x280 or 170x320).

Controls: turn the encoder to change page. PUSH = page action; hold PUSH to invert colours.
K0 = back to page 1 (on page 5 it just counts presses); hold K0 to step the backlight 100/50/20/5%.

1. **Solid fills**: PUSH steps through red, green, blue, white, black. Red showing as blue = colour order
   wrong; white showing black = inversion wrong (hold PUSH).
2. **Colour bars**: white, yellow, cyan, green, magenta, red, blue, black, plus a hue strip.
3. **Edges**: the red frame must touch all four edges with no gap or noise, and the circle must look round.
4. **Gradients**: smooth red, green, blue and grey ramps.
5. **Inputs**: encoder position and raw steps, PUSH and K0 states with press counts, battery voltage,
   percentage and raw ADC, backlight level. PUSH resets the counters.
6. **Speed**: animation with the frame rate.

## Music player

Build and flash: open `player/` in PlatformIO and press Upload (`pio run -t upload`), or flash
`firmware.factory.bin` at 0x0 with the web flasher. The first build downloads the audio library.

### SD card

Format the card as FAT32. On first start the player creates:

| File / folder | What it's for |
|---|---|
| `/player.txt` | Time zone (`tz=`) and, optionally, WiFi networks (`wifi=Name|password`) |
| `/stations.txt` | My stations (`Name|URL`, one per line), pre-filled with a few. Saving a station on the player adds it here |
| `/Music/` | Put music here (any folders work, the browser starts at the card root) |
| `/Recordings/` | Radio recordings, one folder per station |

Plays MP3, M4A/AAC, FLAC, OGG Vorbis, Opus and WAV (16 to 48 kHz). A folder plays as a playlist.

### WiFi

Settings > WiFi lists the networks around you. Pick yours and type the password with the encoder
(turn to choose a letter, PUSH to type it, K0 to delete, hold PUSH to join). Networks that work are
saved on the player and rejoined automatically. Hold PUSH on a saved network to forget it.

### Internet radio

RADIO on the home screen opens:

- **My stations**: your saved list (`/stations.txt`).
- **Top stations**: the 100 most played stations worldwide.
- **Search**: type part of a station name with the encoder keyboard.
- **Genres** and **Countries**: browse every station by tag or by country.

Everything except My stations comes live from the free [radio-browser.info](https://www.radio-browser.info)
directory (about 50,000 stations), so it needs WiFi. Hold PUSH on any station to save it to My
stations, and again to remove it. Next / previous station step through the list you picked from.

### Spotify and Apple Music

These can't run on this board. Neither service lets a small device log in and stream by itself
(Apple Music is DRM protected). The only way onto an ESP32 is as a speaker you cast to from your
phone (Spotify Connect via [cspot](https://github.com/feelfreelinux/cspot), AirPlay for Apple
Music), and the projects that do it, like [squeezelite-esp32](https://github.com/sle118/squeezelite-esp32),
need at least 4 MB of PSRAM. The Super Mini has 2 MB. An ESP32-S3 with 8 MB PSRAM (N16R8) could
run a separate cast-receiver firmware.

### Look

Cyber theme: neon on black with a grid, cut-corner panels and mono fonts. Now playing shows a
live 16-band spectrum analyzer as a ring around the play state, over a scrolling synthwave grid.

### Controls

| Where | Turn | PUSH | Hold PUSH | K0 | Hold K0 |
|---|---|---|---|---|---|
| Home | move | open | stop (on the Now Playing card) | | |
| Lists | move | open / play | save / unsave station | back | home |
| Now playing (music) | volume | pause / play | next track | menu | previous track |
| Now playing (radio) | volume | record on / off | next station | menu | previous station |
| WiFi | move | join | forget saved network | back | |
| Keyboard (password / search) | choose key | type | join / search | delete | cancel |
| Settings | move / adjust | change | | back | |

Music keeps playing in the menus. The bottom of every screen shows what the keys do.

### Radio recording

Press PUSH on the Now Playing screen while a station plays to record. The player opens a second connection to the station and
saves the stream as it arrives (no re-encoding). Each time the station announces a new song, a new
file starts, named after the track:

```
/Recordings/SomaFM Groove Salad/2026-12-20 2105 Artist - Title.mp3
```

MP3 and AAC files get an ID3v2.4 tag with the title, artist, station (as album), genre, date and
the stream URL. Every track is also listed in `/Recordings/<station>/tracklist.txt`. The first and
last file of a session are partial songs. Recording stops by itself if the stream drops, the card
fills up or the battery falls below 3.3 V. Dates need WiFi time; without it files are numbered.
HLS (`.m3u8`) stations play but can't be recorded.

### Settings

WiFi, brightness, screen-off timer (any key wakes it), shuffle, repeat, reload the SD card (after
editing the text files) and About (battery, SD, IP address). Volume, brightness and the last station
are remembered.
