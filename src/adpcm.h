// IMA ADPCM decoder: 4 bits per sample, low nibble first, each clip starting from zero.
// tools/voice/make_pack.py holds the matching encoder.
#pragma once
#include <stdint.h>

class Adpcm {
  int pred = 0, idx = 0;
 public:
  void reset() { pred = idx = 0; }
  int16_t next(uint8_t nibble) {
    static const int16_t STEP[89] = {
      7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88,
      97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658,
      724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660,
      4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818,
      18500, 20350, 22385, 24623, 27086, 29794, 32767};
    static const int8_t MOVE[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
    int step = STEP[idx], d = step >> 3;
    if (nibble & 4) d += step;
    if (nibble & 2) d += step >> 1;
    if (nibble & 1) d += step >> 2;
    pred += (nibble & 8) ? -d : d;
    if (pred > 32767) pred = 32767;
    if (pred < -32768) pred = -32768;
    idx += MOVE[nibble & 7];
    if (idx < 0) idx = 0;
    if (idx > 88) idx = 88;
    return pred;
  }
};
