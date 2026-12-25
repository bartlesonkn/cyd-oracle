# CYD Radio

Internet radio and speaker test for the **ESP32-2432S028** ("Cheap Yellow Display"). A separate app from the
Oracle: the board runs one or the other.

* **21 built-in stations** on an old-style tuning dial. Tap the dial, use `<<` / `>>`, or pick from LIST.
* **FIND A STATION** searches the free [radio-browser.info](https://www.radio-browser.info) directory by name.
  The last 8 stations you pick stay on the dial.
* **SPEAKER TEST** (in MENU, also offered before WiFi is set up): tones from 200 Hz to 3 kHz, a sweep and a melody.
* Shows the song title and loudness, reconnects by itself, and remembers station, volume and WiFi.

## Speaker

Connect a small 8 ohm speaker to the two pins of the **SPEAK** socket, either way round, with the board unplugged.
Neither wire may touch GND: the amplifier drives both. Volume steps are 2 dB. The red ones can exceed 0.5 W, so
leave them alone with a 0.5 W speaker. The limits are `MAX_GAIN` and `VOLUME_RED` in `src/config.h`; they
assume the amplifier's gain is about 14.5, as reported for this board, not measured on yours.

## Flash

**Oracle already on the board** (keeps its people, WiFi and touch calibration, which the radio also uses):

```
esptool.py --chip esp32 --port COM3 --baud 921600 write_flash 0x10000 radio-app.bin
```

To go back, write the Oracle's app to the same address. **Blank board, or start fresh** (erases saved settings):

```
esptool.py --chip esp32 --port COM3 --baud 921600 write_flash 0x0 radio-merged.bin
```

Hold the screen while powering on to redo the touch calibration.

## Build and test

`pio run` in this folder writes `.pio/build/cyd/firmware.bin` (the app) and `radio-merged.bin`.

* `test/run.sh`: runs an MP3 through the decoder and DAC processing on a PC and measures the noise.
* `sim/run.sh`: draws the screens on a PC.
* `tools/check_stations.py`: connects to every station. GitHub Actions runs it on each push.

Stations must be plain `http://` MP3 streams; edit `src/stations.h` to change the built-in ones. HTTPS and AAC
are not supported.

## How the sound works

The network task fills a 64 KB buffer (about 4 s) and the audio task decodes it with the Helix MP3 decoder
(from ESP8266Audio, GPL-3.0). The CYD's amplifier is so strong that only a few of the 8-bit DAC's levels are
usable, so the signal is oversampled 4x with noise shaping to push the rounding noise above hearing. Audio uses
only GPIO26, because the other DAC pin, GPIO25, is the touch clock.

The amplifier also turns ripple on the 3.3 V supply into sound, by way of the DAC. So sound rides on a low DAC
level, the output drops to 0 V when nothing plays, and the processor never naps, which keeps its current steady.
