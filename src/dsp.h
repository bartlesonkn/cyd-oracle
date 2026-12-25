// Turns 16-bit stereo audio into codes for the ESP32's 8-bit DAC.
//
// At a safe volume only a handful of the DAC's 256 levels are in use, which on its
// own sounds like gravel. So the signal is oversampled and the rounding error is fed
// back (second-order noise shaping), which moves the noise above the audible range.
#pragma once
#include <math.h>
#include <stdint.h>

// Oversampling factor that puts the DAC rate between 88 kHz and 192 kHz.
inline int oversampleFor(int rate) { return rate >= 32000 ? 4 : (88000 + rate - 1) / rate; }
// Resting level of the output, in DAC codes. The DAC passes on ripple from the 3.3 V supply
// in proportion to its level, and the amplifier makes that audible. So sound rides just high
// enough to fit (MAX_GAIN is 26 codes either way) instead of at the middle, 128, and when
// nothing plays the output goes to 0.
static const int REST_CODE = 48;
static const int MAX_OVERSAMPLE = 11;   // 8 kHz streams

class Dsp {
  float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;   // high-pass
  float z1 = 0, z2 = 0;
  float gain = 0, target = 0, prev = 0, peak = 0;
  int32_t e1 = 0, e2 = 0;
  int os = 4;
  float bias = 0, glide = 1 / 12000.0f;
 public:
  int oversample() const { return os; }
  void setRate(int rate) {
    os = oversampleFor(rate);
    glide = 3.7f / rate;                               // 0.27 s up to the resting level, twice that down
    // 2nd-order Butterworth high-pass at 120 Hz: small speakers can't play lower
    // than that, and trying only wastes power and rattles the cone.
    float w = 2 * (float)M_PI * 120 / rate, c = cosf(w), al = sinf(w) / 1.41421356f, a0 = 1 + al;
    b0 = (1 + c) / 2 / a0; b1 = -(1 + c) / a0; b2 = b0;
    a1 = -2 * c / a0; a2 = (1 - al) / a0;
    z1 = z2 = 0;
  }
  void setGain(float g) { target = g; }
  float takePeak() { float p = peak; peak = 0; return p; }

  // Writes oversample() stereo frames, both channels equal, for one input sample.
  bool atRest() const { return bias >= REST_CODE; }
  bool muted() const { return bias <= 0 && prev == 0; }

  uint16_t *push(int left, int right, uint16_t *out) {
    float x = (left + right) * (0.5f / 32768);
    float y = b0 * x + z1;
    z1 = b1 * x - a1 * y + z2;
    z2 = b2 * x - a2 * y;
    if (fabsf(y) > peak) peak = fabsf(y);
    gain += (target - gain) * 0.002f;                  // no clicks when the volume changes
    return emit(y * gain, out);
  }
  // Silence. Lets the last sound die away, then glides to the resting level (wake) or to
  // 0 V (mute), slowly enough not to thump.
  uint16_t *pushSilence(uint16_t *out, bool wake) {
    float t = prev * 0.995f;
    if (fabsf(t) < 1e-5f) t = 0;
    if (t == 0 && wake) bias = fminf(bias + REST_CODE * glide, REST_CODE);
    else if (t == 0) bias = fmaxf(bias - REST_CODE * glide / 2, 0);
    return emit(t, out);
  }

 private:
  uint16_t *emit(float cur, uint16_t *out) {
    float step = (cur - prev) / os, v = prev;
    for (int i = 0; i < os; i++) {
      v += step;
      int32_t want = (int32_t)((v * 128 + bias) * 65536.0f);   // DAC codes, 16.16
      int32_t u = want + 2 * e1 - e2;
      int32_t q = (u + 32768) >> 16;
      if (q < 0) q = 0;
      if (q > 255) q = 255;
      int32_t e = u - q * 65536;
      if (e > 131072) e = 131072;
      if (e < -131072) e = -131072;
      e2 = e1; e1 = e;
      if (cur == 0 && prev == 0 && (bias <= 0 || bias >= REST_CODE)) { q = (int)bias; e1 = e2 = 0; }            // true silence, no idle hiss
      *out++ = q << 8;
      *out++ = q << 8;
    }
    prev = cur;
    return out;
  }
};

inline float volumeToGain(int step, int steps, float maxGain) {
  return step <= 0 ? 0 : maxGain * powf(10, (step - steps) * 2 / 20.0f);
}
