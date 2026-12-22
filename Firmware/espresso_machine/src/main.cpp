#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <stdio.h>
#include <math.h>
#include <string.h>
#include <util/atomic.h>
#include "c88_pins.h"

// Common I2C backpack address; change to 0x3F if required by the module.
LiquidCrystal_I2C lcd(0x27, 16, 2);
constexpr unsigned long displayIntervalMs = 100;
constexpr uint8_t adcSamples = 8;
// Keep disabled until programming and protection are verified with loads disconnected.
constexpr bool enableLoadTest = true;
constexpr unsigned long zeroTimeoutUs = 40000;
constexpr unsigned long sensorTimeoutUs = 300000;
constexpr unsigned long testDurationMs = 30000;
volatile unsigned long lastCrossUs = 0;
volatile unsigned long lastSensorUs = 0;
volatile uint8_t halfCycle = 0;
volatile uint8_t validCrosses = 0;
volatile bool haveCross = false;
volatile bool sensorValid = false;
volatile bool heatDemand = false;
volatile bool faultLatched = false;

void stopOutputs() {
  digitalWrite(C88::P0, LOW);
  digitalWrite(C88::P1, LOW);
}

// I0 is PD5 / PCINT21. The measured zero-cross pulse is high near zero.
ISR(PCINT2_vect) {
  if (!(PIND & _BV(PD5))) return;
  const unsigned long nowUs = micros();
  if (haveCross) {
    const unsigned long interval = nowUs - lastCrossUs;
    if (interval < 5000UL) return;
    if (interval < 8000UL || interval > 12000UL) {
      faultLatched = true;
      stopOutputs();
    } else if (validCrosses < 4) {
      ++validCrosses;
    }
  }
  lastCrossUs = nowUs;
  haveCross = true;
  if (!enableLoadTest || faultLatched || !sensorValid ||
      nowUs - lastSensorUs > sensorTimeoutUs || validCrosses < 4) {
    stopOutputs();
    return;
  }
  // Whole-cycle burst control: one full cycle on, four off (20%).
  const bool on = heatDemand && halfCycle < 2;
  digitalWrite(C88::P0, on ? HIGH : LOW);
  digitalWrite(C88::P1, on ? HIGH : LOW);
  halfCycle = (halfCycle + 1) % 10;
}

int readFilteredAdc(uint8_t pin) {
  // Discard the first conversion after switching ADC channels.
  analogRead(pin);
  uint16_t sum = 0;
  int minimum = 1023;
  int maximum = 0;
  for (uint8_t i = 0; i < adcSamples; ++i) {
    const int sample = analogRead(pin);
    sum += sample;
    if (sample < minimum) minimum = sample;
    if (sample > maximum) maximum = sample;
  }
  // Reject one high and one low sample, then average the remainder.
  return (sum - minimum - maximum + (adcSamples - 2) / 2) / (adcSamples - 2);
}

void setup() {
  // Keep relay outputs off; verify polarity with loads disconnected.
  constexpr uint8_t relayPins[] = {
      C88::R0, C88::R1, C88::R2, C88::R3, C88::R4, C88::R5
  };
  for (uint8_t pin : relayPins) {
    digitalWrite(pin, LOW);
    pinMode(pin, OUTPUT);
  }

  pinMode(C88::I0, INPUT);
  pinMode(C88::I2, INPUT);
  // Assumes LOW disables the SSR inputs; verify with loads disconnected.
  digitalWrite(C88::P0, LOW);
  digitalWrite(C88::P1, LOW);
  pinMode(C88::P0, OUTPUT);
  pinMode(C88::P1, OUTPUT);
  lcd.init();
  lcd.backlight();
  lastCrossUs = micros();
  PCIFR = _BV(PCIF2);
  PCMSK2 |= _BV(PCINT21);
  PCICR |= _BV(PCIE2);
}

void loop() {
  static unsigned long lastUpdate = 0;
  static unsigned long startedAt = 0;
  static bool firstUpdate = true;
  const unsigned long now = millis();
  if (firstUpdate) startedAt = now;
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
    if (haveCross && micros() - lastCrossUs > zeroTimeoutUs) {
      haveCross = false;
      halfCycle = 0;
      validCrosses = 0;
      faultLatched = true;
      stopOutputs();
    }
    if (now - startedAt >= testDurationMs) {
      faultLatched = true;
      stopOutputs();
    }
  }
  if (!firstUpdate && now - lastUpdate < displayIntervalMs) return;
  firstUpdate = false;
  lastUpdate = now;

  const int adc0 = readFilteredAdc(C88::ANALOG_A6);
  const int adc1 = readFilteredAdc(C88::ANALOG_A7);
  const int input0 = digitalRead(C88::I0);
  const int input2 = digitalRead(C88::I2);
  char line[17];

  float temperature = NAN;
  if (adc1 > 1 && adc1 < 1022) {
    const float resistance = 9660.0f * adc1 / (1023.0f - adc1);
    temperature = 1.0f / (1.0f / 291.35f + log(resistance / 123900.0f) / 3950.0f) - 273.15f;
  }
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
    if (!isfinite(temperature)) {
      sensorValid = false;
      faultLatched = true;
      stopOutputs();
    } else if (temperature > 35.0f) {
      sensorValid = true;
      faultLatched = true;
      stopOutputs();
    } else {
      sensorValid = true;
      lastSensorUs = micros();
      if (temperature >= 30.0f) heatDemand = false;
      else if (temperature <= 29.0f) heatDemand = true;
    }
  }
  bool fault;
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { fault = faultLatched; }

  snprintf(line, sizeof(line), "A0:%4d N:%4d", adc0, adc1);
  lcd.setCursor(0, 0);
  lcd.print(line);
  if (!isfinite(temperature)) {
    snprintf(line, sizeof(line), "NTC ERR 0:%d 2:%d", input0, input2);
  } else {
    // One-point calibration: 123.9k at 18.2 C; Beta 3950 is assumed.
    const int tenths = (int)(temperature * 10.0f + (temperature >= 0 ? 0.5f : -0.5f));
    const unsigned int magnitude = tenths < 0 ? -tenths : tenths;
    if (fault) {
      snprintf(line, sizeof(line), "T:%s%u.%u FAULT",
               tenths < 0 ? "-" : "", magnitude / 10, magnitude % 10);
    } else {
      snprintf(line, sizeof(line), "T:%s%u.%u 0:%d 2:%d",
               tenths < 0 ? "-" : "", magnitude / 10, magnitude % 10, input0, input2);
    }
  }
  lcd.setCursor(0, 1);
  lcd.print(line);
  for (size_t i = strlen(line); i < 16; ++i) lcd.print(' ');
}
