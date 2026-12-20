# ESP32-S3 music player

Two separate PlatformIO firmwares for the same hardware:

| Folder | What it is |
|---|---|
| `screen-test/` | Hardware bring-up: display, buttons, battery reader |
| `player/` | The music player itself (coming next) |

## Hardware and wiring

ESP32-S3 Super Mini (4 MB flash, 2 MB PSRAM), GC9A01 1.28" 240x240 round display, PCM5102 I2S DAC,
micro SD module (3.3 V only), 3 buttons, LiPo with a 10k/10k voltage divider.

| Part | Signal | GPIO |
|---|---|---|
| GC9A01 | SCLK / MOSI / CS / DC | 12 / 11 / 10 / 9 |
| GC9A01 | RST, BL | tied to 3.3 V (firmware sends a software reset) |
| SD card | SCK / MOSI / MISO / CS | 2 / 1 / 44 / 13 |
| PCM5102 | BCK / LRCK / DIN | 4 / 5 / 6 (SCK, FMT, FLT, DEMP to GND; XSMT to 3.3 V) |
| Buttons | A / B / C (to GND, internal pull-ups) | 7 / 8 / 43 (43 is labelled TX) |
| Battery | divider midpoint (+100 nF to GND) | 3 |

## Screen test

Build and flash: open `screen-test/` in VS Code with the PlatformIO extension and press Upload,
or run `pio run -t upload` in that folder. Serial monitor: `pio device monitor` (115200).
Without PlatformIO: flash `firmware.factory.bin` at address 0x0 with the Espressif web flasher
(https://espressif.github.io/esptool-js/) in Chrome.
If the board doesn't show up, hold BOOT, tap RESET, release BOOT, then upload again.

Pages (A = previous, B = next):

1. **Solid fills**: press C to step through red, green, blue, white, black. If red shows as blue the
   colour order is wrong; if white shows black, the inversion is wrong (long-press C to flip it).
2. **Colour wheel**: red should be at 3 o'clock, then yellow, green, cyan, blue, magenta clockwise.
3. **Geometry**: the red ring should sit evenly on the edge of the glass all the way round.
4. **Gradients**: smooth red, green, blue and grey ramps.
5. **Hardware**: live button states with press counts, battery voltage, percentage and raw ADC, PSRAM size.
   Compare the voltage with a multimeter on the battery.
6. **Speed**: animation with the frame rate.

Long-press C on any page to flip the display inversion.
