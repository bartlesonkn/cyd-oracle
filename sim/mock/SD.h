// SD card stand-in: files come from the folder named by the SIM_SD environment variable.
#pragma once
#include "Arduino.h"
#include <memory>
class SPIClass;
class File {
  std::shared_ptr<FILE> f;
 public:
  File() {}
  File(FILE *p) { if (p) f = std::shared_ptr<FILE>(p, fclose); }
  explicit operator bool() const { return (bool)f; }
  bool operator!() const { return !f; }
  void close() { f.reset(); }
  bool seek(uint32_t p) { return f && fseek(f.get(), p, SEEK_SET) == 0; }
  size_t read(uint8_t *b, size_t n) { return f ? fread(b, 1, n, f.get()) : 0; }
  size_t size() { if (!f) return 0; long at = ftell(f.get()); fseek(f.get(), 0, SEEK_END); long n = ftell(f.get()); fseek(f.get(), at, SEEK_SET); return n; }
};
struct SDClass {
  bool begin(int, SPIClass &, uint32_t) { return getenv("SIM_SD") != nullptr; }
  void end() {}
  File open(const char *p) { return File(fopen((std::string(getenv("SIM_SD")) + p).c_str(), "rb")); }
};
extern SDClass SD;
