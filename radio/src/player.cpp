#include "player.h"
#include "config.h"
#include "dsp.h"
#include "http.h"
#include "icy.h"
#include "mp3stream.h"
#include "ring.h"
#include <driver/dac.h>
#include <driver/i2s.h>
#include <esp_freertos_hooks.h>

static const i2s_port_t PORT = I2S_NUM_0;   // the only one wired to the internal DAC
static const size_t RING_BYTES = 65536;     // about 4 s at 128 kbit/s
static const int DMA_BUFS = 8, DMA_FRAMES = 1023;   // 4092 bytes, the DMA limit

static Ring ring;
static Dsp dsp;
static Mp3Stream mp3;
static SemaphoreHandle_t mtx;               // guards info, wantUrl
static PlayInfo info;
static String wantUrl;
static std::atomic<uint32_t> want{0};       // goes up on every play/stop/tone request
static std::atomic<int> toneSel{TONE_NONE};
static std::atomic<bool> flushReq{false};   // network task asks the audio task to empty the ring
static std::atomic<bool> streaming{false};  // the ring holds (or is about to hold) a live stream
static std::atomic<float> gainReq{0}, level{0};

static void lock() { xSemaphoreTake(mtx, portMAX_DELAY); }
static void unlock() { xSemaphoreGive(mtx); }
static void setState(PlayState s) { lock(); info.state = s; unlock(); }

// ---------------------------------------------------------------------------
// Audio task
// ---------------------------------------------------------------------------
static int curRate = 0;

static void setRate(int rate) {
  if (rate == curRate) return;
  curRate = rate;
  dsp.setRate(rate);
  i2s_set_sample_rates(PORT, rate * dsp.oversample());
}

static uint16_t outBuf[64 * MAX_OVERSAMPLE * 2];

static void send(uint16_t *end) {
  size_t done;
  i2s_write(PORT, outBuf, (end - outBuf) * 2, &done, portMAX_DELAY);
}

// The amplifier also picks up ripple on the board's supply. Waking up for every DMA buffer
// to write silence was audible as a 172 Hz buzz, so when nothing plays, the DAC is held at
// its middle level and the whole audio path sleeps.
static bool parked = false;
static int quiet = 0;                       // samples of silence sent since the last sound

static void unpark() {
  quiet = 0;
  if (!parked) return;
  i2s_start(PORT);                          // its buffers still hold the middle level
  delay(2);
  dac_i2s_enable();
  parked = false;
}

static void sendPcm(const int16_t *pcm, int frames, int channels) {
  unpark();
  dsp.setGain(gainReq);
  while (frames > 0) {
    int n = min(frames, 64);
    uint16_t *o = outBuf;
    for (int i = 0; i < n; i++, pcm += channels) o = dsp.push(pcm[0], pcm[channels - 1], o);
    send(o);
    frames -= n;
  }
  level = max(level.load(), dsp.takePeak());
}

static void idle() {
  if (parked) { delay(5); return; }
  uint16_t *o = outBuf;
  for (int i = 0; i < 64; i++) o = dsp.pushSilence(o);
  send(o);
  quiet += 64;
  // Long enough to glide to the middle and then fill every DMA buffer with it.
  if (quiet < 2600 + DMA_BUFS * DMA_FRAMES / dsp.oversample()) return;
  dac_output_voltage(DAC_CHANNEL_2, 128);
  dac_i2s_disable();
  i2s_stop(PORT);
  parked = true;
}

// Keeps the processor from napping between jobs. Its current then stays steady, instead of
// pulsing in time with the audio work, which the amplifier would turn into a buzz.
static bool stayAwake() { return false; }

static void playTone(int kind, uint32_t &pos) {
  static float phase = 0;
  static const int NOTES[] = {523, 659, 784, 1047, 784, 659, 523, 0};
  const int rate = 44100;
  int16_t pcm[256];
  setRate(rate);
  if (pos == 0) phase = 0;
  int hz = 0;
  for (int i = 0; i < 256; i++, pos++) {
    float f = 440, amp = 0.5f;
    switch (kind) {
      case TONE_200: f = 200; break;
      case TONE_1K:  f = 1000; break;
      case TONE_3K:  f = 3000; break;
      case TONE_SWEEP: f = 150 * powf(8000 / 150.0f, (pos % (rate * 8)) / (rate * 8.0f)); break;
      case TONE_MELODY: {
        uint32_t len = rate / 4, at = pos % len;
        f = NOTES[(pos / len) % 8];
        amp *= expf(-4.0f * at / len) * min(1.0f, at / 200.0f);
        break;
      }
    }
    phase += 2 * (float)M_PI * f / rate;
    if (phase > 2 * (float)M_PI) phase -= 2 * (float)M_PI;
    pcm[i] = f ? (int16_t)(32767 * amp * sinf(phase)) : 0;
    hz = f;
  }
  lock(); info.toneHz = hz; unlock();
  sendPcm(pcm, 256, 1);
}

static void audioTask(void *) {
  // Bring the output up from 0 V gently, so the speaker doesn't thump at power-on.
  for (int v = 0; v <= 128; v++) {
    for (int i = 0; i < 128; i++) outBuf[i] = v << 8;
    for (int k = 0; k < 4; k++) send(outBuf + 128);
  }
  static int16_t pcm[1152 * 2];
  bool filling = true;
  int lastTone = TONE_NONE;
  uint32_t tonePos = 0;
  while (true) {
    if (flushReq) {
      ring.clear();
      mp3.reset();
      filling = true;
      flushReq = false;
    }
    int t = toneSel;
    if (t != lastTone) { lastTone = t; tonePos = 0; }
    if (t != TONE_NONE) { playTone(t, tonePos); continue; }
    if (!streaming) { idle(); continue; }

    if (filling) {
      // Start once about 1.5 s of sound is waiting (the bitrate is unknown on first fill).
      size_t need = constrain(mp3.kbps() ? mp3.kbps() * 190 : 24000, 8000, (int)RING_BYTES * 3 / 4);
      size_t have = ring.used();
      lock();
      info.bufferPct = min(100, (int)(have * 100 / need));
      unlock();
      if (have < need) { idle(); continue; }
      filling = false;
    }
    int frames = mp3.decode(ring, pcm);
    if (frames == 0) {               // ran dry
      filling = true;
      lock(); if (info.state == ST_PLAYING) info.state = ST_BUFFERING; unlock();
      continue;
    }
    if (frames < 0) { vTaskDelay(1); continue; }   // skipped something undecodable
    setRate(mp3.rate());
    lock();
    if (streaming && (info.state == ST_BUFFERING || info.state == ST_PLAYING)) info.state = ST_PLAYING;
    info.kbps = mp3.kbps(); info.rate = mp3.rate();
    info.bufferPct = ring.used() * 100 / RING_BYTES;
    unlock();
    sendPcm(pcm, frames, mp3.channels());
  }
}

// ---------------------------------------------------------------------------
// Network task
// ---------------------------------------------------------------------------
static uint32_t job = 0;                    // the request the network task is working on
static bool jobCurrent() { return want == job; }

static void fail(const String &why) { lock(); info.error = why; info.state = ST_RETRY; unlock(); }

static bool isPlaylist(const String &type, const String &url) {
  return type.indexOf("mpegurl") >= 0 || type.indexOf("scpls") >= 0 ||
         ((url.endsWith(".m3u") || url.endsWith(".pls")) && !type.startsWith("audio/mpeg"));
}

// The first stream address in an .m3u or .pls file ("http://..." or "File1=http://...").
static String firstUrl(WiFiClient &c) {
  String line;
  uint32_t t0 = millis();
  while (jobCurrent() && millis() - t0 < 8000) {
    int b = c.read();
    bool end = b < 0 && !c.connected();
    if (b < 0 && !end) { delay(5); continue; }
    if (!end && b >= 32) { if (line.length() < 400) line += (char)b; continue; }
    int k = line.indexOf("http");
    if (k == 0 || (k > 0 && line.startsWith("File"))) return line.substring(k);
    line = "";
    if (end) break;
  }
  return "";
}

// Plays one connection until it drops or another request comes in. True if any audio arrived.
static bool runStream(const String &url) {
  WiFiClient c;
  HttpReply r;
  setState(ST_CONNECTING);
  if (!httpOpen(c, url, r, jobCurrent)) {
    if (jobCurrent()) fail(r.error);
    return false;
  }
  if (isPlaylist(r.type, url)) {
    String next = firstUrl(c);
    c.stop();
    if (!jobCurrent()) return false;
    if (!next.length()) { fail("Empty playlist"); return false; }
    if (!httpOpen(c, next, r, jobCurrent)) {
      if (jobCurrent()) fail(r.error);
      return false;
    }
  }
  if (r.type.length() && !r.type.startsWith("audio/mpeg") && !r.type.startsWith("audio/mp3") &&
      !r.type.startsWith("application/octet-stream")) {
    fail("Not an MP3 stream");
    return false;
  }
  if (!jobCurrent()) return false;
  IcyParser icy;
  icy.begin(r.metaint);
  setState(ST_BUFFERING);
  streaming = true;
  static uint8_t buf[1460];
  uint32_t lastData = millis(), total = 0;
  while (jobCurrent()) {
    // Read only what fits, so the parser never has to drop audio.
    int room = min(ring.space(), sizeof(buf));
    int n = room >= 512 ? c.read(buf, room) : 0;
    if (n > 0) {
      lastData = millis();
      total += n;
      icy.feed(buf, n, [](const uint8_t *d, size_t k) { ring.write(d, k); },
               [](const std::string &t) { lock(); info.title = t.c_str(); unlock(); });
      continue;
    }
    if (room < 512) lastData = millis();    // buffer full: the station isn't the one stalling
    if (n <= 0 && !c.available() && !c.connected()) { fail("Station hung up"); break; }
    if (millis() - lastData > 8000) { fail("Stream stalled"); break; }
    delay(5);
  }
  c.stop();
  // Let what is already buffered play out before reconnecting.
  uint32_t t0 = millis();
  while (jobCurrent() && ring.used() > 2000 && millis() - t0 < 5000) delay(20);
  return total > 20000;
}

static void netTask(void *) {
  int tries = 0;
  while (true) {
    uint32_t w = want;
    if (w != job) {
      // New request: silence the old stream before touching the ring.
      job = w;
      tries = 0;
    }
    streaming = false;
    flushReq = true;
    while (flushReq) delay(2);
    lock();
    String url = wantUrl;
    if (!url.length() && toneSel == TONE_NONE) info.state = ST_STOPPED;
    unlock();
    if (!url.length()) { while (jobCurrent()) delay(10); continue; }
    if (WiFi.status() != WL_CONNECTED) {
      setState(ST_NO_WIFI);
      for (int i = 0; i < 25 && jobCurrent(); i++) delay(10);
      continue;
    }
    if (runStream(url)) tries = 0;
    if (!jobCurrent()) continue;
    uint32_t waitMs = min(15000, 1000 << min(tries++, 4)), t0 = millis();
    while (jobCurrent() && millis() - t0 < waitMs) delay(20);
  }
}

// ---------------------------------------------------------------------------
// Interface
// ---------------------------------------------------------------------------
bool playerBegin() {
  mtx = xSemaphoreCreateMutex();
  if (!ring.begin(RING_BYTES) || !mp3.begin()) return false;
  i2s_config_t cfg = {};
  cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX | I2S_MODE_DAC_BUILT_IN);
  cfg.sample_rate = 44100 * 4;
  cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_MSB;
  cfg.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
  cfg.dma_buf_count = DMA_BUFS;
  cfg.dma_buf_len = DMA_FRAMES;
  cfg.tx_desc_auto_clear = false;           // zeros would mean 0 V, a loud pop
  if (i2s_driver_install(PORT, &cfg, 0, nullptr) != ESP_OK) return false;
  // Left channel only: that is GPIO26. The right one is GPIO25, the touch clock.
  i2s_set_dac_mode(I2S_DAC_CHANNEL_LEFT_EN);
  dac_output_disable(DAC_CHANNEL_1);
  setRate(44100);
  esp_register_freertos_idle_hook_for_cpu(stayAwake, 0);
  esp_register_freertos_idle_hook_for_cpu(stayAwake, 1);
  // Audio outranks the screen on core 1; the network shares core 0 with WiFi.
  return xTaskCreatePinnedToCore(audioTask, "audio", 8192, nullptr, 5, nullptr, 1) == pdPASS &&
         xTaskCreatePinnedToCore(netTask, "net", 8192, nullptr, 2, nullptr, 0) == pdPASS;
}

static void request(const String &url, int t) {
  lock();
  wantUrl = url;
  info.title = ""; info.error = "";
  info.kbps = info.rate = info.bufferPct = info.toneHz = 0;
  info.state = url.length() ? ST_CONNECTING : t != TONE_NONE ? ST_TONE : ST_STOPPED;
  toneSel = t;
  streaming = false;
  want++;
  unlock();
}

void playerPlay(const String &url) { request(url, TONE_NONE); }
void playerTone(Tone t) { request("", t); }
void playerStop() { request("", TONE_NONE); }
void playerVolume(int step) { gainReq = volumeToGain(step, VOLUME_STEPS, MAX_GAIN); }

PlayInfo playerInfo() {
  lock();
  PlayInfo i = info;
  unlock();
  return i;
}

float playerLevel() { return level.exchange(0); }

int stationSearch(const String &words, FoundStation *out, int maxN) {
  static const char *const HOSTS[] = {"all.api.radio-browser.info", "de1.api.radio-browser.info",
                                      "de2.api.radio-browser.info"};
  String path = String("/m3u/stations/search?name=") + urlEncode(words) +
                "&codec=MP3&is_https=false&hidebroken=true&order=clickcount&reverse=true&limit=" + String(maxN);
  for (const char *host : HOSTS) {
    WiFiClient c;
    HttpReply r;
    if (!httpOpen(c, String("http://") + host + path, r, [] { return true; })) continue;
    int n = 0;
    String line, name;
    uint32_t t0 = millis();
    while (n < maxN && millis() - t0 < 10000) {
      int b = c.read();
      if (b < 0) { if (!c.connected()) break; delay(2); continue; }
      if (b != '\n') { if (b != '\r' && line.length() < 400) line += (char)b; continue; }
      int comma = line.indexOf(',');
      if (line.startsWith("#EXTINF") && comma > 0) {
        name = foldAscii(line.substring(comma + 1).c_str()).c_str();
        name.trim();
      } else if (line.startsWith("http://") && line.length() < 200 && name.length()) {
        out[n].name = name;
        out[n++].url = line;
        name = "";
      }
      line = "";
    }
    return n;
  }
  return -1;
}
