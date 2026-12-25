#pragma once
#include "SPI.h"
struct TS_Point { int16_t x, y, z; };
bool simTouched();
TS_Point simPoint();
class XPT2046_Touchscreen {
 public:
  XPT2046_Touchscreen(int, int) {}
  bool begin(SPIClass &) { return true; }
  void setRotation(int) {}
  bool touched() { return simTouched(); }
  TS_Point getPoint() { return simPoint(); }
};
