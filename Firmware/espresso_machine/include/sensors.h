#pragma once
#include <Arduino.h>
#include <Wire.h>
#include <math.h>
#include "zc_filter.h"

namespace inputs {
constexpr uint8_t zc = 34, dt = 27, irq = 16;
constexpr uint8_t switches[] = {36, 39, 35};
constexpr uint8_t address = 0x48;
constexpr float vcc = 3.30f, pullup = 100000, shunt = 100;
// NTC R25 = 120 kOhm. Retain the previous beta estimate until confirmed.
constexpr float beta = 3950, referenceR = 120000, referenceC = 25.0f;

// PT-506: 4–20 mA maps to 0–25 bar. Allow a small zero offset.
inline float pressureBar(float mA) {
  if (!isfinite(mA) || mA < 3.8f || mA > 20.5f) return NAN;
  return fmaxf(0.f, (mA - 4.f) * 25.f / 16.f);
}

struct Sample {
  bool online = false;
  float volts[3] = {};
  float temperature = NAN, rawTemp = NAN, current = NAN, pressure = NAN;
  unsigned pulses = 0, rawHz = 0, validHz = 0;
  int sw[3] = {}, dtLevel = 0, touch = 0;
};

static ZcFilter filter;
static uint32_t zcBreaks = 0;
static unsigned stable50 = 0;
static portMUX_TYPE zcMux = portMUX_INITIALIZER_UNLOCKED;
static void IRAM_ATTR rising() {
  portENTER_CRITICAL_ISR(&zcMux);
  const uint32_t now = micros(), prev = filter.lastCandidate;
  filter.edge(now);
  if (filter.lastCandidate != prev) {
    const uint32_t dt = now-prev;
    if (!filter.count || dt<9500 || dt>10500) {
      ++zcBreaks;
      stable50 = 0;
    } else if (stable50<30) ++stable50;
  }
  portEXIT_CRITICAL_ISR(&zcMux);
}

inline void begin() {
  pinMode(zc, INPUT);
  pinMode(dt, INPUT);
  pinMode(irq, INPUT_PULLUP);
  for (auto pin : switches) pinMode(pin, INPUT);
  attachInterrupt(digitalPinToInterrupt(zc), rising, RISING);
  Wire.begin(21, 22, 100000);
  Wire.setTimeOut(15);
}

inline bool readRegister(uint8_t reg, uint16_t &value) {
  Wire.beginTransmission(address);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0 ||
      Wire.requestFrom(address, size_t(2), true) != 2) return false;
  const uint16_t hi = Wire.read();
  value = (hi << 8) | Wire.read();
  return true;
}

// ADS1115: single-ended, +/-4.096 V, single shot, 128 SPS, comparator off.
inline bool convert(uint8_t channel, float &volts) {
  const uint16_t cfg = 0xC383 | (uint16_t(channel) << 12);
  Wire.beginTransmission(address);
  Wire.write(1);
  Wire.write(uint8_t(cfg >> 8));
  Wire.write(uint8_t(cfg));
  if (Wire.endTransmission() != 0) return false;
  const uint32_t started = millis();
  uint16_t reg;
  do {
    delay(2);
    if (!readRegister(1, reg)) return false;
    if (reg & 0x8000) {
      if (reg != cfg || !readRegister(0, reg)) return false;
      volts = int16_t(reg) * 0.000125f;
      return true;
    }
  } while (millis() - started < 18);
  return false;
}

inline float ntc(float v) {
  if (v <= 0.01f || v >= vcc - 0.01f) return NAN;
  const float r = pullup * v / (vcc - v);
  return 1.f / (1.f / (273.15f + referenceC) + logf(r / referenceR) / beta) - 273.15f;
}

inline Sample read() {
  static uint32_t last = millis(), baseline = 0, good = 0;
  static unsigned rawHz = 0, validHz = 0;
  static float filtered[3];
  static bool valid = false;
  Sample s;
  portENTER_CRITICAL(&zcMux);
  s.pulses = filter.hz(micros());
  const uint32_t count = filter.raw, accepted = filter.accepted;
  portEXIT_CRITICAL(&zcMux);
  const uint32_t now = millis(), elapsed = now - last;
  if (elapsed >= 1000) {
    rawHz = ((count - baseline) * 1000ULL + elapsed / 2) / elapsed;
    validHz = ((accepted - good) * 1000ULL + elapsed / 2) / elapsed;
    good = accepted;
    baseline = count;
    last = now;
  }
  s.rawHz = rawHz;
  s.validHz = validHz;
  for (int i = 0; i < 3; ++i) s.sw[i] = digitalRead(switches[i]);
  s.dtLevel = digitalRead(dt);
  s.touch = digitalRead(irq);
  for (int i = 0; i < 3; ++i) {
    if (!convert(i, s.volts[i])) {
      valid = false;
      return s;
    }
  }
  s.online = true;
  s.rawTemp = ntc(s.volts[1]);
  for (int i = 0; i < 3; ++i) {
    float &v = s.volts[i];
    // Bypass smoothing for open/short or abrupt changes.
    if (valid && fabsf(filtered[i] - v) < 0.05f &&
        v > 0.01f && v < vcc - 0.01f)
      v = 0.75f * filtered[i] + 0.25f * v;
    filtered[i] = v;
  }
  valid = true;
  s.temperature = ntc(s.volts[1]);
  s.current = 1000.f * s.volts[0] / shunt;
  s.pressure = pressureBar(s.current);
  return s;
}
} // namespace inputs
