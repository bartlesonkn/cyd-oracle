# ESP32-S3 music player

Two separate PlatformIO firmwares for the same hardware:

| Folder | What it is |
|---|---|
| `screen-test/` | Hardware bring-up: display, backlight, encoder, K0 key, battery reader |
| `player/` | The music player itself (coming next) |

## Hardware and wiring

ESP32-S3 Super Mini (4 MB flash, 2 MB PSRAM), 2.4" ST7789 240x320 SPI TFT board with an EC11 rotary
encoder (header `GND VCC SCL SDA RES DC CS BLK A B PUSH K0`), PCM5102 I2S DAC, micro SD module
(3.3 V only), LiPo with a 10k/10k voltage divider.

| Part | Signal | GPIO |
|---|---|---|
| TFT | SCL / SDA / CS / DC | 12 / 11 / 10 / 9 |
| TFT | RES | tied to 3.3 V (software reset) |
| TFT | BLK (backlight, PWM) | 15 (back pad) |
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
