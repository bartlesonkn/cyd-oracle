#!/bin/sh
# Draws the radio's screens on a PC: scripted taps in, screenshots out (sim/out/*.ppm).
# Script lines: x y holdMs screenshot-taken-before-the-tap ("-" for none)
set -e
cd "$(dirname "$0")"; mkdir -p out
g++ -std=gnu++17 -O1 -w -Imock -I../src ../src/main.cpp ../src/ui.cpp ../src/hw.cpp sim.cpp -o radio-sim
CAL="touch2.ok 1
touch2.x0 200
touch2.x1 3750
touch2.y0 240
touch2.y1 3800"
P=out/prefs.txt
echo "$CAL" > $P
# first run: welcome, wifi, password, playing
./radio-sim out 4000 0 $P <<S
100 50 100 welcome
100 50 100 wifi
80 100 100 password
280 190 100 -
200 50 100 playing
200 220 100 tuned
100 110 100 list
290 220 100 -
100 50 100 menu
260 100 100 test
60 180 100 test_sweep
200 180 100 test_vol
30 15 100 -
100 80 100 menu2
60 100 100 search
280 190 100 search2
100 100 100 hits
0 0 100 found
S
echo "$CAL
wifi.ssid HomeNet
wifi.pass x" > $P
SIMFAIL=1 ./radio-sim out 4000 0 $P <<S
0 239 100 retry
S
