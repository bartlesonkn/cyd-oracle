# ESP32-S3 music player

Two separate PlatformIO firmwares for the same hardware:

| Folder | What it is |
|---|---|
| `screen-test/` | Hardware bring-up: display, encoder, keys, backlight, battery reader |
| `player/` | The music player itself (coming next) |

## Hardware and wiring

ESP32-S3 Super Mini (4 MB flash, 2 MB PSRAM), SPI TFT board with a rotary encoder and K0 key
(header `GND VCC SCL SDA RES DC CS BLK A B PUSH K0`), PCM5102 I2S DAC, micro SD module (3.3 V only),
LiPo with a 10k/10k voltage divider.

The display and the SD card share one SPI bus (SCK and MOSI), each with its own CS. That frees
GPIO1 and GPIO2 for K0 and the backlight.

| Part | Signal | GPIO |
|---|---|---|
| TFT | SCL / SDA / CS / DC | 12 / 11 / 10 / 9 |
| TFT | RES | 3.3 V (firmware sends a software reset) |
| TFT | BLK (backlight, PWM) | 2 |
| TFT | VCC / GND | 3.3 V / GND |
| Encoder | A / B / PUSH | 7 / 8 / 43 (43 is labelled TX) |
| Key | K0 | 1 |
| SD card | SCK / MOSI (shared) / MISO / CS | 12 / 11 / 44 / 13 |
| PCM5102 | BCK / LRCK / DIN | 4 / 5 / 6 (SCK, FMT, FLT, DEMP to GND; XSMT to 3.3 V) |
| Battery | divider midpoint (+100 nF to GND) | 3 |

## Screen test

There are two builds, one per likely display controller:

| Build | Display |
|---|---|
| `st7789` | 240x320, usually 2.0" or 2.4" |
| `st7735` | 128x160, usually 1.8" |

Build and flash: open `screen-test/` in VS Code with the PlatformIO extension and pick the env, or run
`pio run -e st7789 -t upload` (or `-e st7735`). Serial monitor: `pio device monitor` (115200).
Without PlatformIO: flash `firmware.factory.bin` at address 0x0 with the Espressif web flasher
(https://espressif.github.io/esptool-js/) in Chrome.
If the board doesn't show up, hold BOOT, tap RESET, release BOOT, then upload again.

Which controller? Try the ST7789 build first. If the screen stays white or shows noise, or the picture
only fills part of the screen, try the ST7735 build. The page-3 size readout and red frame confirm it.

Controls: turn the encoder to change page. PUSH = page action (long: rotate 180 degrees).
K0 = backlight level (long: invert colours).

1. **Solid fills**: PUSH steps through red, green, blue, white, black. Red showing as blue = colour order
   wrong; white showing black = inversion wrong (long-press K0).
2. **Colour bars**: white, yellow, cyan, green, magenta, red, blue, black, plus a hue strip.
3. **Edges**: the red frame must touch all four edges with no gap or noise, and the circle must look round.
4. **Gradients**: smooth red, green, blue and grey ramps.
5. **Inputs**: encoder position and raw steps, PUSH and K0 states with press counts, battery voltage,
   percentage and raw ADC, backlight level. PUSH resets the counters.
6. **Speed**: animation with the frame rate.
