// The sound side of the radio: a network task fills a buffer, an audio task
// decodes it to the speaker. The screen code only uses these functions.
#pragma once
#include <Arduino.h>

enum PlayState { ST_STOPPED, ST_NO_WIFI, ST_CONNECTING, ST_BUFFERING, ST_PLAYING, ST_RETRY, ST_TONE };
enum Tone { TONE_NONE, TONE_200, TONE_440, TONE_1K, TONE_3K, TONE_SWEEP, TONE_MELODY };

struct PlayInfo {
  PlayState state = ST_STOPPED;
  int bufferPct = 0;       // how full the stream buffer is
  int kbps = 0, rate = 0;  // of the MP3 stream
  int toneHz = 0;
  String title;            // current song, plain ASCII
  String error;            // why the last connection failed
};

bool playerBegin();              // call before hwBegin(): sets up the DAC on GPIO26
void playerPlay(const String &url);
void playerTone(Tone t);
void playerStop();
void playerVolume(int step);     // 0..VOLUME_STEPS
PlayInfo playerInfo();
float playerLevel();             // loudest sample (0..1) since the last call, before volume

struct FoundStation { String name, url; };
// Searches radio-browser.info for MP3 stations the radio can play. Blocks for a few seconds.
// Returns the number found, or -1 if the directory could not be reached.
int stationSearch(const String &words, FoundStation *out, int maxN);
