#pragma once
// Audio playback (ESP32-audioI2S) running in its own task. The UI talks to it through
// commands and reads a snapshot of its state, so the Audio object is only touched by one task.
#include <Arduino.h>

enum class PlayMode : uint8_t { Idle, File, Radio };

struct PlayerState {
  PlayMode mode = PlayMode::Idle;
  bool running = false;     // decoder active
  bool paused = false;
  bool connecting = false;  // waiting for a stream / file to start
  char source[256] = "";    // file path or stream URL
  char title[128] = "";     // ID3 title (files) or file name
  char artist[96] = "";
  char album[96] = "";
  char station[96] = "";    // radio: station name
  char streamTitle[160] = "";
  char codec[8] = "";
  uint32_t bitrate = 0;     // bit/s
  uint32_t sampleRate = 0;
  uint32_t pos = 0, dur = 0;  // seconds
  uint8_t volume = 12;      // 0..21
  char error[64] = "";
  uint32_t version = 0;     // bumps on every text change
  uint8_t spectrum[16] = {};  // live spectrum analyzer, 0..255 per band
  uint8_t peaks[16] = {};
};

void playerBegin(uint8_t volume);
void playerPlayFile(const char *path);
void playerPlayUrl(const char *url, const char *stationName);
void playerStop();
void playerPauseResume();
void playerSetVolume(uint8_t v);
void playerSeek(int seconds);   // relative, files only
PlayerState playerGet();
bool playerTakeEof();           // true once after a file finished
