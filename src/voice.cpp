#include "voice.h"
#include "config.h"
#include "speech.h"

#if !HAS_VOICE
void voiceBegin() {}
VoiceState voiceState() { return VOICE_UNSUPPORTED; }
String voiceName() { return ""; }
bool voiceOn() { return false; }
bool voiceEnabled() { return false; }
void voiceEnable(bool) {}
int voiceVolume() { return 0; }
void voiceSetVolume(int) {}
void voiceSaveSettings() {}
uint32_t voiceSay(const String &, const char *) { return 0; }
void voiceSayAll(const String &, const char *) {}
bool voiceBusy() { return false; }
void voiceStop() {}
float voiceLevel() { return 0; }
#else

#include "adpcm.h"
#include "dsp.h"
#include <Preferences.h>
#include <SD.h>
#include <SPI.h>
#include <atomic>
#include <driver/dac.h>
#include <driver/i2s.h>
#include <driver/rtc_io.h>
#include <esp_freertos_hooks.h>

// oracle.vox: header, index sorted by hash, then the clips (4-bit IMA ADPCM).
// tools/voice/make_pack.py writes it.
static const char *const PACK_FILE = "/oracle.vox";
struct PackHeader { char magic[8]; uint32_t count, rate; char voice[48]; };
struct PackEntry { uint32_t hash, offset, samplesPause; };   // pause: top 8 bits, in units of 10 ms
static const int INDEX_STEP = 64;

static SPIClass sdSpi(VSPI);
static File indexFile, dataFile;                // one per task, so their positions don't collide
static PackHeader pack;
static std::vector<uint32_t> firstHash;         // hash of every INDEX_STEP-th entry
static VoiceState state = VOICE_NO_CARD;
static bool enabled = true;
static int volume = 7;

static QueueHandle_t queue = nullptr;
static std::atomic<uint32_t> queued{0}, finished{0};
static std::atomic<bool> stopReq{false}, failed{false};
static std::atomic<float> level{0}, gain{0};

// ---------------------------------------------------------------------------
// Audio task
// ---------------------------------------------------------------------------
static const i2s_port_t PORT = I2S_NUM_0;       // the only one wired to the internal DAC
static const int DMA_BUFS = 6, DMA_FRAMES = 1023;
static const int CHUNK = 64;
static Dsp dsp;
static bool soundOpen = false;
static uint16_t outBuf[CHUNK * MAX_OVERSAMPLE * 2];

// Keeps the processor from napping while he talks. The amplifier turns the change in
// current into a buzz.
static bool stayAwake() { return false; }

// The amplifier's input is held at 0 V whenever he is quiet.
static void restPins() {
  rtc_gpio_deinit(GPIO_NUM_26);
  pinMode(26, OUTPUT);
  digitalWrite(26, LOW);
  // GPIO25 is the other DAC pin and also the touch clock: hand it back to the touch code.
  rtc_gpio_deinit(GPIO_NUM_25);
  pinMode(TOUCH_CLK, OUTPUT);
  digitalWrite(TOUCH_CLK, LOW);
}

static bool openSound() {
  if (soundOpen) return true;
  i2s_config_t cfg = {};
  cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX | I2S_MODE_DAC_BUILT_IN);
  cfg.sample_rate = pack.rate * oversampleFor(pack.rate);
  cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_MSB;
  cfg.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
  cfg.dma_buf_count = DMA_BUFS;
  cfg.dma_buf_len = DMA_FRAMES;
  cfg.tx_desc_auto_clear = false;               // a gap would drop the output to 0 V, a loud pop
  if (i2s_driver_install(PORT, &cfg, 0, nullptr) != ESP_OK) return false;
  i2s_set_dac_mode(I2S_DAC_CHANNEL_LEFT_EN);    // GPIO26 only
  dac_output_disable(DAC_CHANNEL_1);
  rtc_gpio_deinit(GPIO_NUM_25);
  pinMode(TOUCH_CLK, OUTPUT);
  i2s_set_sample_rates(PORT, cfg.sample_rate);
  dsp = Dsp();
  dsp.setRate(pack.rate);
  esp_register_freertos_idle_hook_for_cpu(stayAwake, 0);
  esp_register_freertos_idle_hook_for_cpu(stayAwake, 1);
  soundOpen = true;
  return true;
}

static void closeSound() {
  esp_deregister_freertos_idle_hook_for_cpu(stayAwake, 0);
  esp_deregister_freertos_idle_hook_for_cpu(stayAwake, 1);
  i2s_driver_uninstall(PORT);                   // gives back about 24 KB
  restPins();
  soundOpen = false;
}

static void send(uint16_t *end) {
  size_t done;
  i2s_write(PORT, outBuf, (end - outBuf) * 2, &done, portMAX_DELAY);
}

static void sendSilence(bool wake) {
  uint16_t *o = outBuf;
  for (int i = 0; i < CHUNK; i++) o = dsp.pushSilence(o, wake);
  send(o);
  level = level * 0.9f;
}

static void playClip(const VoiceClip &clip) {
  static uint8_t in[512];
  Adpcm dec;
  while (!dsp.atRest() && !stopReq) sendSilence(true);
  if (!dataFile.seek(clip.offset)) { failed = true; return; }
  uint32_t left = clip.samples;
  int have = 0, pos = 0;                        // in nibbles
  while (left && !stopReq) {
    uint16_t *o = outBuf;
    int n = min(left, (uint32_t)CHUNK);
    dsp.setGain(gain);
    for (int i = 0; i < n; i++) {
      if (pos >= have) {
        int got = dataFile.read(in, min((left - i + 1) / 2, (uint32_t)sizeof(in)));
        if (got <= 0) { failed = true; return; }
        have = got * 2; pos = 0;
      }
      int16_t s = dec.next(pos & 1 ? in[pos >> 1] >> 4 : in[pos >> 1] & 15);
      pos++;
      o = dsp.push(s, s, o);
    }
    send(o);
    level = max(dsp.takePeak(), level * 0.9f);
    left -= n;
  }
  for (uint32_t i = 0; i < clip.pauseMs * pack.rate / 1000 && !stopReq; i += CHUNK) sendSilence(true);
}

static void audioTask(void *) {
  uint32_t quietChunks = 0;
  while (true) {
    if (stopReq) {
      xQueueReset(queue);
      finished = queued.load();
      stopReq = false;
    }
    VoiceClip clip;
    if (xQueueReceive(queue, &clip, soundOpen ? 0 : pdMS_TO_TICKS(5)) == pdTRUE) {
      quietChunks = 0;
      if (!failed && openSound()) playClip(clip);
      if (!stopReq) finished++;
      continue;
    }
    if (!soundOpen) { level = 0; continue; }
    // Stay ready for the next sentence for half a second, then glide down to 0 V, let the
    // zeros reach the pin and switch the sound off.
    quietChunks++;
    sendSilence(quietChunks * CHUNK < pack.rate / 2);
    if (!dsp.muted()) continue;
    for (int i = 0; i < (DMA_BUFS + 1) * DMA_FRAMES / (CHUNK * dsp.oversample()) + 1; i++) sendSilence(false);
    closeSound();
  }
}

// ---------------------------------------------------------------------------
// Voice file
// ---------------------------------------------------------------------------
static VoiceState openPack() {
  indexFile.close(); dataFile.close();
  SD.end();
  firstHash.clear();
  if (!SD.begin(SD_CS, sdSpi, 20000000)) return VOICE_NO_CARD;
  indexFile = SD.open(PACK_FILE);
  dataFile = SD.open(PACK_FILE);
  if (!indexFile || !dataFile) return VOICE_NO_FILE;
  if (indexFile.read((uint8_t *)&pack, sizeof(pack)) != sizeof(pack) || memcmp(pack.magic, "ORVOX1\0", 8) ||
      pack.count == 0 || pack.count > 200000 || pack.rate < 8000 || pack.rate > 48000) return VOICE_BAD_FILE;
  pack.voice[sizeof(pack.voice) - 1] = 0;
  PackEntry e = {};
  for (uint32_t i = 0; i < pack.count; i += INDEX_STEP) {
    if (!indexFile.seek(sizeof(pack) + i * sizeof(e)) || indexFile.read((uint8_t *)&e, sizeof(e)) != sizeof(e))
      return VOICE_BAD_FILE;
    firstHash.push_back(e.hash);
  }
  // A copy that was cut short lacks its last clip, which the last entry of the file points at.
  uint32_t end;
  if (!indexFile.seek(sizeof(pack) + pack.count * sizeof(e)) || indexFile.read((uint8_t *)&end, 4) != 4 ||
      indexFile.size() < end) return VOICE_BAD_FILE;
  return VOICE_READY;
}

static bool findClip(const String &key, VoiceClip &clip) {
  if (!key.length()) return false;
  uint32_t h = speechHash(key);
  int block = std::upper_bound(firstHash.begin(), firstHash.end(), h) - firstHash.begin() - 1;
  if (block < 0) return false;
  static PackEntry e[INDEX_STEP];
  uint32_t first = block * INDEX_STEP;
  int n = min(pack.count - first, (uint32_t)INDEX_STEP);
  if (!indexFile.seek(sizeof(pack) + first * sizeof(PackEntry)) ||
      indexFile.read((uint8_t *)e, n * sizeof(PackEntry)) != n * sizeof(PackEntry)) { failed = true; return false; }
  for (int i = 0; i < n; i++)
    if (e[i].hash == h) {
      clip = {e[i].offset, e[i].samplesPause & 0xFFFFFF, (uint16_t)((e[i].samplesPause >> 24) * 10)};
      return true;
    }
  return false;
}

static bool findFor(const String &text, const String &who, VoiceClip &clip) {
  String key = speechKey(text);
  if (findClip(key, clip)) return true;
  if (!who.length()) return false;
  String k = " " + key + " ", w = " " + who + " ";
  int at = k.indexOf(w.c_str());
  if (at < 0) return false;
  k = k.substring(0, at) + " seeker " + k.substring(at + w.length());
  k.trim();
  return findClip(k, clip);
}

// ---------------------------------------------------------------------------
// Interface
// ---------------------------------------------------------------------------
void voiceBegin() {
  if (!queue) {
    restPins();
    Preferences p;
    p.begin("voice", true);
    enabled = p.getBool("on", true);
    volume = constrain(p.getInt("vol", 7), 1, VOICE_VOLUME_MAX);
    p.end();
    voiceSetVolume(volume);
    sdSpi.begin(SD_SCK, SD_MISO, SD_MOSI, SD_CS);
    queue = xQueueCreate(32, sizeof(VoiceClip));
    if (!queue || xTaskCreatePinnedToCore(audioTask, "voice", 4096, nullptr, 5, nullptr, 1) != pdPASS) {
      state = VOICE_UNSUPPORTED;
      return;
    }
  }
  if (state == VOICE_UNSUPPORTED) return;
  voiceStop();
  state = openPack();
  failed = false;
}

VoiceState voiceState() {
  if (failed && state == VOICE_READY) state = VOICE_NO_CARD;   // pulled out while in use
  return state;
}
String voiceName() { return state == VOICE_READY ? String(pack.voice) : String(""); }
bool voiceOn() { return enabled && voiceState() == VOICE_READY; }
bool voiceEnabled() { return enabled; }
void voiceEnable(bool on) { enabled = on; if (!on) voiceStop(); }
int voiceVolume() { return volume; }
void voiceSetVolume(int v) {
  volume = constrain(v, 1, VOICE_VOLUME_MAX);
  gain = VOICE_MAX_GAIN * powf(10, (volume - VOICE_VOLUME_MAX) * 3 / 20.0f);   // 3 dB a step
}
void voiceSaveSettings() {
  Preferences p;
  p.begin("voice", false);
  p.putBool("on", enabled);
  p.putInt("vol", volume);
  p.end();
}

uint32_t voiceSay(const String &sentence, const char *who) {
  if (!voiceOn()) return 0;
  String name = speechKey(who);
  std::vector<VoiceClip> clips;
  VoiceClip c;
  if (findFor(sentence, name, c)) clips.push_back(c);
  else {
    std::vector<String> parts;
    splitParts(sentence, parts);
    if (parts.size() > 1)
      for (const String &p : parts) if (findFor(p, name, c)) clips.push_back(c);
  }
  uint32_t ms = 0;
  for (const VoiceClip &v : clips) {
    queued++;
    if (xQueueSend(queue, &v, 0) != pdTRUE) { queued--; break; }
    ms += v.samples * 1000ULL / pack.rate + v.pauseMs;
  }
  return ms;
}

void voiceSayAll(const String &text, const char *who) {
  if (!voiceOn()) return;
  std::vector<Sentence> s;
  splitSentences(text, s);
  for (const Sentence &x : s) voiceSay(text.substring(x.from, x.to), who);
}

bool voiceBusy() { return queued != finished; }
void voiceStop() {
  if (!queue || !voiceBusy()) return;
  stopReq = true;
  while (stopReq) delay(1);
}
float voiceLevel() { return level; }
#endif
