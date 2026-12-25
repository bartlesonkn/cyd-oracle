// Pulls MP3 frames out of a byte ring and decodes them with the Helix decoder.
#pragma once
#include "ring.h"
#include <libhelix-mp3/mp3dec.h>

class Mp3Stream {
  HMP3Decoder dec = nullptr;
  uint8_t buf[4096];
  int len = 0, skip = 0;
  int kbps_ = 0, rate_ = 0, ch_ = 2;

  void drop(int n) { len -= n; memmove(buf, buf + n, len); }
 public:
  bool begin() { return (dec = MP3InitDecoder()); }
  // For a new stream. The first frames would lean on the old stream's data, so skip them.
  void reset() { len = 0; kbps_ = 0; skip = 2; }
  int kbps() const { return kbps_; }
  int rate() const { return rate_; }
  int channels() const { return ch_; }

  // Decodes one frame into pcm (room for 1152 stereo frames). Returns the number of
  // frames, 0 if the ring ran dry, or -1 if it skipped bytes it couldn't use.
  int decode(Ring &ring, int16_t *pcm) {
    if (!dec) return 0;
    if (len < 2048) len += ring.read(buf + len, sizeof(buf) - len);
    int at = MP3FindSyncWord(buf, len);
    if (at < 0) {
      if (len < 2) return 0;
      drop(len - 1);
      return -1;
    }
    if (at) drop(at);
    MP3FrameInfo fi;
    if (len < 4) return 0;
    if (MP3GetNextFrameInfo(dec, &fi, buf) != ERR_MP3_NONE || fi.layer != 3 || fi.samprate <= 0) { drop(1); return -1; }
    uint8_t *p = buf;
    int left = len;
    int err = MP3Decode(dec, &p, &left, pcm, 0);
    if (err == ERR_MP3_INDATA_UNDERFLOW) {
      if (len >= 2048) { drop(1); return -1; }
      return 0;
    }
    if (err == ERR_MP3_MAINDATA_UNDERFLOW) {   // normal for the first frame or two after tuning in
      drop(p > buf ? p - buf : 1);
      return -1;
    }
    if (err != ERR_MP3_NONE) { drop(1); return -1; }
    drop(p - buf);
    MP3GetLastFrameInfo(dec, &fi);
    if (fi.nChans < 1 || fi.outputSamps <= 0) return -1;
    kbps_ = fi.bitrate / 1000; rate_ = fi.samprate; ch_ = fi.nChans;
    if (skip) { skip--; return -1; }
    return fi.outputSamps / fi.nChans;
  }
};
