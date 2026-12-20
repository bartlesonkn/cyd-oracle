#pragma once
// Records an internet radio stream to the SD card while it plays.
//
// The recorder opens its own connection to the station and saves the stream as it arrives
// (no re-encoding, so MP3 stays MP3 and AAC stays AAC). When the station sends a new
// track title (ICY metadata), the recording is split into a new file named after the track:
//
//   /Recordings/<Station>/<date time> <Artist - Title>.mp3
//
// Each MP3/AAC file starts with an ID3v2.4 tag (title, artist, station as album, genre,
// date, comment with the stream URL), and every track is also listed in
//   /Recordings/<Station>/tracklist.txt
#include <Arduino.h>

struct RecorderState {
  bool active = false;
  char station[64] = "";
  char track[160] = "";      // current stream title
  char file[200] = "";       // current file path
  uint32_t bytes = 0;        // total bytes written this session
  uint32_t startedMs = 0;
  uint16_t tracks = 0;       // files written this session
  char error[64] = "";       // last error (stays after stop)
};

bool recorderStart(const char *url, const char *stationName);
void recorderStop();
bool recorderActive();
RecorderState recorderGet();
