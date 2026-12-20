#include "player.h"
#include "pins.h"
#include <Audio.h>
#include <SD.h>

static Audio audio;
static PlayerState st;
static SemaphoreHandle_t stMutex;
static QueueHandle_t cmdQueue;
static volatile bool eofFlag = false;

enum CmdType : uint8_t { CMD_FILE, CMD_URL, CMD_STOP, CMD_PAUSE, CMD_VOLUME, CMD_SEEK };
struct Cmd {
  CmdType type;
  int32_t value;
  char str[256];
  char name[96];
};

static void lock() { xSemaphoreTake(stMutex, portMAX_DELAY); }
static void unlock() { xSemaphoreGive(stMutex); }

static void copyStr(char *dst, size_t n, const char *src) {
  strncpy(dst, src ? src : "", n - 1);
  dst[n - 1] = 0;
}

// ---------------------------------------------------------------- audio library events
static void onAudioInfo(Audio::msg_t m) {
  const char *msg = m.msg ? m.msg : "";
  switch (m.e) {
    case Audio::evt_id3data: {
      // "Title: xxx", "Artist: xxx", "Album: xxx", "Band: xxx"
      Serial.printf("id3: %s\n", msg);
      lock();
      if (!strncmp(msg, "Title: ", 7)) copyStr(st.title, sizeof st.title, msg + 7);
      else if (!strncmp(msg, "Artist: ", 8)) copyStr(st.artist, sizeof st.artist, msg + 8);
      else if (!strncmp(msg, "Band: ", 6) && !st.artist[0]) copyStr(st.artist, sizeof st.artist, msg + 6);
      else if (!strncmp(msg, "Album: ", 7)) copyStr(st.album, sizeof st.album, msg + 7);
      st.version++;
      unlock();
      break;
    }
    case Audio::evt_eof:
      Serial.printf("eof: %s\n", msg);
      lock();
      if (st.mode == PlayMode::File) eofFlag = true;
      else if (st.mode == PlayMode::Radio) copyStr(st.error, sizeof st.error, "Stream ended");
      st.running = false;
      st.version++;
      unlock();
      break;
    case Audio::evt_name:
      lock();
      if (!st.station[0]) copyStr(st.station, sizeof st.station, msg);
      st.version++;
      unlock();
      break;
    case Audio::evt_streamtitle:
      Serial.printf("title: %s\n", msg);
      lock();
      copyStr(st.streamTitle, sizeof st.streamTitle, msg);
      st.version++;
      unlock();
      break;
    case Audio::evt_bitrate:
      lock();
      st.bitrate = atoi(msg);
      unlock();
      break;
    case Audio::evt_spectrum:
      lock();
      for (int i = 0; i < 16 && i < (int)m.vec1.size(); i++) st.spectrum[i] = m.vec1[i];
      for (int i = 0; i < 16 && i < (int)m.vec2.size(); i++) st.peaks[i] = m.vec2[i];
      unlock();
      break;
    case Audio::evt_vu:
    case Audio::evt_image:
      break;
    default:
      Serial.printf("%s: %s\n", m.s ? m.s : "audio", msg);
      break;
  }
}

// ---------------------------------------------------------------- commands
static void resetTrackInfo() {
  st.title[0] = st.artist[0] = st.album[0] = st.station[0] = st.streamTitle[0] = st.codec[0] = 0;
  st.error[0] = 0;
  st.bitrate = st.sampleRate = st.pos = st.dur = 0;
  memset(st.spectrum, 0, sizeof st.spectrum);
  memset(st.peaks, 0, sizeof st.peaks);
  st.paused = false;
}

static void handle(const Cmd &c) {
  switch (c.type) {
    case CMD_FILE: {
      audio.stopSong();
      lock();
      resetTrackInfo();
      st.mode = PlayMode::File;
      st.connecting = true;
      copyStr(st.source, sizeof st.source, c.str);
      // until ID3 tags arrive, show the file name without extension
      const char *slash = strrchr(c.str, '/');
      copyStr(st.title, sizeof st.title, slash ? slash + 1 : c.str);
      char *dot = strrchr(st.title, '.');
      if (dot) *dot = 0;
      st.version++;
      unlock();
      eofFlag = false;
      bool ok = audio.connecttoFS(SD, c.str);
      lock();
      st.connecting = false;
      st.running = ok;
      if (!ok) copyStr(st.error, sizeof st.error, "Can't play this file");
      st.version++;
      unlock();
      if (!ok) eofFlag = true;   // move on to the next file
      break;
    }
    case CMD_URL: {
      audio.stopSong();
      lock();
      resetTrackInfo();
      st.mode = PlayMode::Radio;
      st.connecting = true;
      copyStr(st.source, sizeof st.source, c.str);
      copyStr(st.station, sizeof st.station, c.name);
      st.version++;
      unlock();
      bool ok = audio.connecttohost(c.str);
      lock();
      st.connecting = false;
      st.running = ok;
      if (!ok) copyStr(st.error, sizeof st.error, "Can't connect to station");
      st.version++;
      unlock();
      break;
    }
    case CMD_STOP:
      audio.stopSong();
      lock();
      resetTrackInfo();
      st.mode = PlayMode::Idle;
      st.running = false;
      st.source[0] = 0;
      st.version++;
      unlock();
      break;
    case CMD_PAUSE:
      if (audio.isRunning() || st.paused) {
        audio.pauseResume();
        lock();
        st.paused = !st.paused;
        st.version++;
        unlock();
      }
      break;
    case CMD_VOLUME:
      audio.setVolume(c.value);
      lock();
      st.volume = c.value;
      unlock();
      break;
    case CMD_SEEK:
      if (st.mode == PlayMode::File && audio.isRunning()) {
        audio.setTimeOffset(c.value);   // relative jump in seconds
      }
      break;
  }
}

static void playerTask(void *) {
  uint32_t infoAt = 0;
  for (;;) {
    Cmd c;
    while (xQueueReceive(cmdQueue, &c, 0) == pdTRUE) handle(c);
    audio.loop();
    if (millis() - infoAt > 250) {
      infoAt = millis();
      lock();
      st.running = audio.isRunning() || st.paused;
      if (st.running) {
        st.pos = audio.getAudioCurrentTime();
        st.dur = audio.getAudioFileDuration();
        st.sampleRate = audio.getSampleRate();
        if (!st.bitrate) st.bitrate = audio.getBitRate();
        copyStr(st.codec, sizeof st.codec, audio.getCodecname());
      }
      unlock();
    }
    vTaskDelay(1);
  }
}

// ---------------------------------------------------------------- API
void playerBegin(uint8_t volume) {
  stMutex = xSemaphoreCreateMutex();
  cmdQueue = xQueueCreate(6, sizeof(Cmd));
  Audio::audio_info_callback = onAudioInfo;
  audio.setPinout(PIN_I2S_BCK, PIN_I2S_LRCK, PIN_I2S_DIN);
  audio.setVolumeSteps(21);
  audio.setVolume(volume);
  audio.setConnectionTimeout(5000, 10000);
  audio.settings.SPECTRUM = true;   // 16-band analyzer for the now playing screen
  st.volume = volume;
  // core 1 next to the UI; the library's own decode task runs on core 0
  xTaskCreatePinnedToCore(playerTask, "player", 8192, nullptr, 3, nullptr, 1);
}

static void send(CmdType t, int32_t v = 0, const char *s = nullptr, const char *name = nullptr) {
  Cmd c{};
  c.type = t;
  c.value = v;
  if (s) copyStr(c.str, sizeof c.str, s);
  if (name) copyStr(c.name, sizeof c.name, name);
  xQueueSend(cmdQueue, &c, pdMS_TO_TICKS(200));
}

void playerPlayFile(const char *path) { send(CMD_FILE, 0, path); }
void playerPlayUrl(const char *url, const char *name) { send(CMD_URL, 0, url, name); }
void playerStop() { send(CMD_STOP); }
void playerPauseResume() { send(CMD_PAUSE); }
void playerSetVolume(uint8_t v) { send(CMD_VOLUME, v); }
void playerSeek(int s) { send(CMD_SEEK, s); }

PlayerState playerGet() {
  lock();
  PlayerState s = st;
  unlock();
  return s;
}

bool playerTakeEof() {
  if (!eofFlag) return false;
  eofFlag = false;
  return true;
}
