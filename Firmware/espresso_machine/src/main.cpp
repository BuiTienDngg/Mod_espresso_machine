#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <stdio.h>
#include <math.h>
#include <string.h>
#include "c88_pins.h"

// Common I2C backpack address; change to 0x3F if required by the module.
LiquidCrystal_I2C lcd(0x27, 16, 2);
constexpr unsigned long displayIntervalMs = 100;
constexpr unsigned long pwmStepMs = 20;
constexpr uint8_t adcSamples = 8;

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

  pinMode(C88::I1, INPUT);
  pinMode(C88::I2, INPUT);
  analogWrite(C88::P0, 0);
  analogWrite(C88::P1, 0);
  lcd.init();
  lcd.backlight();
}

void loop() {
  static unsigned long lastUpdate = 0;
  static unsigned long pwmChanged = 0;
  static uint8_t duty = 0;
  static bool firstUpdate = true;
  const unsigned long now = millis();
  if (now - pwmChanged >= pwmStepMs) {
    pwmChanged = now;
    duty = duty == 255 ? 0 : duty + 1;
    analogWrite(C88::P0, duty);
    analogWrite(C88::P1, duty);
  }
  if (!firstUpdate && now - lastUpdate < displayIntervalMs) return;
  firstUpdate = false;
  lastUpdate = now;

  const int adc0 = readFilteredAdc(C88::ANALOG_A6);
  const int adc1 = readFilteredAdc(C88::ANALOG_A7);
  const int input1 = digitalRead(C88::I1);
  const int input2 = digitalRead(C88::I2);
  char line[17];

  snprintf(line, sizeof(line), "A0:%4d N:%4d", adc0, adc1);
  lcd.setCursor(0, 0);
  lcd.print(line);
  if (adc1 <= 1 || adc1 >= 1022) {
    snprintf(line, sizeof(line), "NTC ERR I:%d%d   ", input1, input2);
  } else {
    // Measured 9.66k pull-up to 5V, 50k NTC to GND; Beta 3950 at 25 C.
    const float resistance = 9660.0f * adc1 / (1023.0f - adc1);
    const float temperature = 1.0f / (1.0f / 298.15f + log(resistance / 50000.0f) / 3950.0f) - 273.15f;
    const int tenths = (int)(temperature * 10.0f + (temperature >= 0 ? 0.5f : -0.5f));
    const unsigned int magnitude = tenths < 0 ? -tenths : tenths;
    snprintf(line, sizeof(line), "T:%s%u.%uC I:%d%d ",
             tenths < 0 ? "-" : "", magnitude / 10, magnitude % 10, input1, input2);
  }
  lcd.setCursor(0, 1);
  lcd.print(line);
  for (size_t i = strlen(line); i < 16; ++i) lcd.print(' ');
}
