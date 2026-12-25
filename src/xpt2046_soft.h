// XPT2046 touch controller on plain GPIOs. The ESP32 has two free SPI ports: the screen
// uses one and the SD card needs the other. Readings match PaulStoffregen's
// XPT2046_Touchscreen library at rotation 1, so saved calibrations stay valid.
#pragma once
#include <Arduino.h>

class SoftTouch {
  const int clk, miso, mosi, cs, irq;
  int16_t px = 0, py = 0, pz = 0;
  uint32_t readAt = 0;

  uint16_t xfer(uint16_t out, int bits) {
    uint16_t in = 0;
    for (int i = bits - 1; i >= 0; i--) {
      digitalWrite(mosi, (out >> i) & 1);
      delayMicroseconds(1);
      digitalWrite(clk, HIGH);
      in = in << 1 | digitalRead(miso);
      delayMicroseconds(1);
      digitalWrite(clk, LOW);
    }
    return in;
  }
  // Sends a command while reading the answer to the one before.
  int16_t next(uint8_t cmd) { return xfer(cmd, 16) >> 3; }

  static int16_t closestTwo(int16_t a, int16_t b, int16_t c) {
    int ab = abs(a - b), ac = abs(a - c), bc = abs(b - c);
    if (ab <= ac && ab <= bc) return (a + b) >> 1;
    return (ac <= ab && ac <= bc) ? (a + c) >> 1 : (b + c) >> 1;
  }

 public:
  SoftTouch(int clk, int miso, int mosi, int cs, int irq) : clk(clk), miso(miso), mosi(mosi), cs(cs), irq(irq) {}

  void begin() {
    pinMode(cs, OUTPUT); digitalWrite(cs, HIGH);
    pinMode(clk, OUTPUT); digitalWrite(clk, LOW);
    pinMode(mosi, OUTPUT); pinMode(miso, INPUT); pinMode(irq, INPUT);
    digitalWrite(cs, LOW);
    xfer(0xD0, 8); next(0);                    // power down with the touch interrupt on
    digitalWrite(cs, HIGH);
  }

  // Raw position; false when nothing presses the screen.
  bool read(int &x, int &y, int &z) {
    if (millis() - readAt >= 3) {
      readAt = millis();
      if (pz == 0 && digitalRead(irq) == HIGH) return false;
      digitalWrite(cs, LOW);
      xfer(0xB1, 8);
      int force = next(0xC1) + 4095;
      force -= next(0x91);
      int16_t d[6] = {0};
      if (force >= 400) {
        next(0x91);                            // the first X reading is noisy
        d[0] = next(0xD1); d[1] = next(0x91); d[2] = next(0xD1); d[3] = next(0x91);
      }
      d[4] = next(0xD0); d[5] = next(0);
      digitalWrite(cs, HIGH);
      pz = force >= 400 ? force : 0;
      if (pz) { px = closestTwo(d[0], d[2], d[4]); py = closestTwo(d[1], d[3], d[5]); }
    }
    x = px; y = py; z = pz;
    return pz > 0;
  }
};
