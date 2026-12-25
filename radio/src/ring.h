// Byte ring buffer for one writer task and one reader task.
#pragma once
#include <atomic>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

class Ring {
  uint8_t *buf = nullptr;
  size_t cap = 0;
  std::atomic<size_t> wr{0}, rd{0};   // free-running counters
 public:
  bool begin(size_t n) { buf = (uint8_t *)malloc(n); cap = buf ? n : 0; return buf; }   // n: power of two
  size_t size() const { return cap; }
  size_t used() const { return wr.load(std::memory_order_acquire) - rd.load(std::memory_order_acquire); }
  size_t space() const { return cap - used(); }
  // Reader only: throws away everything buffered.
  void clear() { rd.store(wr.load(std::memory_order_acquire), std::memory_order_release); }
  size_t write(const uint8_t *d, size_t n) {
    size_t s = space(), w = wr.load(std::memory_order_relaxed);
    if (n > s) n = s;
    size_t at = w % (cap ? cap : 1), first = n < cap - at ? n : cap - at;
    memcpy(buf + at, d, first);
    memcpy(buf, d + first, n - first);
    wr.store(w + n, std::memory_order_release);
    return n;
  }
  size_t read(uint8_t *d, size_t n) {
    size_t u = used(), r = rd.load(std::memory_order_relaxed);
    if (n > u) n = u;
    size_t at = r % (cap ? cap : 1), first = n < cap - at ? n : cap - at;
    memcpy(d, buf + at, first);
    memcpy(d + first, buf, n - first);
    rd.store(r + n, std::memory_order_release);
    return n;
  }
};
