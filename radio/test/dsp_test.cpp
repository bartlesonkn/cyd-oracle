// PC test: MP3 -> ring -> decoder -> DAC codes, plus stream metadata parsing.
// Build and run with test/run.sh
#include "../src/dsp.h"
#include "../src/icy.h"
#include "../src/mp3stream.h"
#include <assert.h>
#include <stdio.h>
#include <vector>

int main(int argc, char **argv) {
  setvbuf(stdout, nullptr, _IONBF, 0);
  // --- metadata: audio must come out byte-identical whatever the chunk size ---
  std::vector<uint8_t> audio, wire;
  for (int i = 0; i < 5000; i++) audio.push_back(rand());
  std::string m = "StreamTitle='Bj\xC3\xB6rk - It\xE2\x80\x99s Oh';StreamUrl='';";
  m.resize((m.size() + 15) / 16 * 16);
  for (int i = 0; i < 5000; i++) {
    wire.push_back(audio[i]);
    if (i % 1000 == 999) {
      if (i == 1999) { wire.push_back(m.size() / 16); wire.insert(wire.end(), m.begin(), m.end()); }
      else wire.push_back(0);
    }
  }
  for (int chunk : {1, 7, 1000, 1460, 9999}) {
    IcyParser p; p.begin(1000);
    std::vector<uint8_t> got; std::string title;
    for (size_t i = 0; i < wire.size(); i += chunk)
      p.feed(&wire[i], std::min<size_t>(chunk, wire.size() - i),
             [&](const uint8_t *d, size_t n) { got.insert(got.end(), d, d + n); },
             [&](const std::string &t) { title = t; });
    assert(got == audio);
    assert(title == "Bjork - It's Oh");
  }
  assert(foldAscii("Caf\xE9") == "Cafe" && foldAscii("caf\xC3\xA9") == "cafe" && foldAscii("\xC3") == "A");
  puts("metadata ok");

  // --- mp3 file (after some junk, as when joining mid-frame) to 8-bit DAC codes ---
  FILE *f = fopen(argv[1], "rb"), *o = fopen(argv[2], "wb");
  float gain = atof(argv[3]);
  Ring ring; ring.begin(65536);
  Mp3Stream mp3; mp3.begin(); mp3.reset();
  Dsp dsp;
  static int16_t pcm[2304]; static uint16_t out[MAX_OVERSAMPLE * 2];
  int rate = 0, frames = 0, skipped = 0, lo = 255, hi = 0; bool eof = false;
  fseek(f, 700, SEEK_SET);
  while (true) {
    while (!eof && ring.space() >= 1460) { uint8_t b[1460]; size_t n = fread(b, 1, 1460, f); if (!n) eof = true; ring.write(b, n); }
    int n = mp3.decode(ring, pcm);
    if (n == 0) break;
    if (n < 0) { skipped++; continue; }
    frames++;
    if (mp3.rate() != rate) { rate = mp3.rate(); dsp.setRate(rate); dsp.setGain(gain); }
    while (!dsp.atRest()) dsp.pushSilence(out, true);
    for (int i = 0; i < n; i++) {
      uint16_t *e = dsp.push(pcm[i * mp3.channels()], pcm[i * mp3.channels() + mp3.channels() - 1], out);
      for (uint16_t *q = out; q < e; q += 2) { uint8_t c = *q >> 8; lo = std::min<int>(lo, c); hi = std::max<int>(hi, c); fputc(c, o); }
    }
  }
  printf("frames %d skipped %d rate %d x%d kbps %d codes %d..%d\n", frames, skipped, rate, dsp.oversample(), mp3.kbps(), lo, hi);
  // Stopping must end in a steady 0.
  int steps = 0;
  while (!dsp.muted()) { dsp.pushSilence(out, false); assert(++steps < 100000); }
  for (int i = 0; i < 1000; i++) { uint16_t *e = dsp.pushSilence(out, false); for (uint16_t *q = out; q < e; q++) assert(*q == 0); }
  // Full scale at the top volume step must fit without clipping.
  Dsp loud; loud.setRate(44100); loud.setGain(0.20f);
  while (!loud.atRest()) loud.pushSilence(out, true);
  for (int i = 0; i < 44100; i++) {
    int v = 32767 * sin(i * 2 * M_PI * 1000 / 44100);
    uint16_t *e = loud.push(v, v, out);
    for (uint16_t *q = out; q < e; q++) assert(*q >> 8 > 10 && *q >> 8 < 90);
  }
  assert(frames > 50 && skipped < 30);
}
