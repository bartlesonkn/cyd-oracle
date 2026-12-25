#!/bin/sh
# Usage: test/run.sh <path to ESP8266Audio>    (needs g++ and ffmpeg)
set -e
cd "$(dirname "$0")"
LIB=${1:-../.pio/libdeps/cyd/ESP8266Audio}
T=$(mktemp -d)
mkdir "$T/inc"; echo '#include <stdint.h>
#define PROGMEM
#define pgm_read_byte(p) (*(p))
#define pgm_read_word(p) (*(const uint16_t *)(p))' > "$T/inc/pgmspace.h"
for c in "$LIB"/src/libhelix-mp3/*.c; do gcc -w -O2 -DARDUINO -I"$T/inc" -c "$c" -o "$T/$(basename "$c").o"; done
g++ -std=gnu++17 -O2 -Wall -DARDUINO -I"$LIB/src" dsp_test.cpp "$T"/*.o -o dsp_test
for spec in "44100 2 128k" "48000 2 128k" "24000 1 56k"; do
  set -- $spec
  ffmpeg -v error -y -f lavfi -i "sine=1000:r=$1:d=4,volume=6" -ac $2 -b:a $3 "$T/a.mp3"
  ./dsp_test "$T/a.mp3" "$T/$1.u8" 0.025
  python3 - "$T/$1.u8" "$1" <<'P'
import sys, numpy as np
r = int(sys.argv[2]); rate = r * 4
x = np.fromfile(sys.argv[1], np.uint8)[rate:rate * 3].astype(float) - 128
w = np.hanning(len(x)); s = abs(np.fft.rfft(x * w)) ** 2
f = np.fft.rfftfreq(len(x), 1 / rate)
sig = s[abs(f - 1000) < 5].sum(); band = (f > 100) & (f < 10000) & (abs(f - 1000) > 20)
snr = 10 * np.log10(sig / s[band].sum())
print(f"  {r} Hz: tone over noise, 100 Hz to 10 kHz: {snr:.1f} dB")
assert snr > 35
P
done
rm -r "$T"
echo PASS
