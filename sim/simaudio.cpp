#include "Arduino.h"
#include "SD.h"
#include "simaudio.h"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

SDClass SD;
extern std::atomic<double> nowMs;
static std::atomic<bool> open_{false};
static std::atomic<double> audioMs{0};       // sound has been written up to this moment
static double bufferMs = 0, usPerFrame = 0;
static FILE *wav = nullptr;
static double wavMs = 0;
static uint32_t wavRate = 22050;

struct SimQueue { std::mutex m; std::deque<std::vector<uint8_t>> q; size_t max, size; };
QueueHandle_t xQueueCreate(int n, size_t size) { auto q = new SimQueue; q->max = n; q->size = size; return q; }
int xQueueSend(QueueHandle_t q, const void *p, uint32_t) {
  std::lock_guard<std::mutex> l(q->m);
  if (q->q.size() >= q->max) return 0;
  q->q.emplace_back((const uint8_t *)p, (const uint8_t *)p + q->size);
  return pdTRUE;
}
int xQueueReceive(QueueHandle_t q, void *p, uint32_t wait) {
  if (wait) std::this_thread::sleep_for(std::chrono::microseconds(20));
  std::lock_guard<std::mutex> l(q->m);
  if (q->q.empty()) return 0;
  memcpy(p, q->q.front().data(), q->size);
  q->q.pop_front();
  return pdTRUE;
}
void xQueueReset(QueueHandle_t q) { std::lock_guard<std::mutex> l(q->m); q->q.clear(); }
int xTaskCreatePinnedToCore(void (*f)(void *), const char *, int, void *a, int, void *, int) {
  std::thread(f, a).detach();
  return pdPASS;
}

static void put(int16_t s) { fwrite(&s, 2, 1, wav); wavMs += 1000.0 / wavRate; }
int i2s_driver_install(int, const i2s_config_t *c, int, void *) {
  usPerFrame = 1e6 / c->sample_rate;
  bufferMs = c->dma_buf_count * c->dma_buf_len * usPerFrame / 1000;
  audioMs = nowMs.load();
  if (!wav && getenv("SIM_WAV")) {
    wav = fopen(getenv("SIM_WAV"), "wb");
    uint32_t h[11] = {0x46464952, 0x7FFFFFFF, 0x45564157, 0x20746D66, 16, 0x00010001, wavRate, wavRate * 2, 0x00100002,
                      0x61746164, 0x7FFFFFFF};
    fwrite(h, 4, 11, wav);
    wavMs = nowMs;
  }
  if (wav) while (wavMs < nowMs) put(0);
  open_ = true;
  return ESP_OK;
}
void i2s_driver_uninstall(int) { open_ = false; }
void i2s_write(int, const void *p, size_t bytes, size_t *done, uint32_t) {
  const uint16_t *s = (const uint16_t *)p;
  int frames = bytes / 4, os = (int)(1e6 / usPerFrame / wavRate + 0.5);
  while (audioMs > nowMs + bufferMs) std::this_thread::yield();
  if (wav) for (int i = 0; i + os <= frames; i += os) {
    int sum = 0;
    for (int k = 0; k < os; k++) sum += s[(i + k) * 2] >> 8;
    put(sum * 1200 / os - 48 * 1200);        // DAC codes around the resting level
  }
  audioMs = audioMs + frames * usPerFrame / 1000;
  *done = bytes;
}
// Holds the simulated clock until the audio task has caught up with it.
void simAudioWait() { while (open_ && audioMs < nowMs + bufferMs / 2) std::this_thread::yield(); }
