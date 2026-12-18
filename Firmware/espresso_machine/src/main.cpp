#include <Arduino.h>
#include "c88_pins.h"

constexpr uint8_t relayPins[] = {
    C88::R0, C88::R1, C88::R2, C88::R3, C88::R4, C88::R5
};

// Verify polarity with loads disconnected before testing.
constexpr uint8_t relayOn = HIGH;
constexpr uint8_t relayOff = relayOn == HIGH ? LOW : HIGH;
constexpr unsigned long onMs = 500;
constexpr unsigned long gapMs = 100;
constexpr unsigned long pwmStepMs = 20;

void setup() {
  for (uint8_t pin : relayPins) {
    digitalWrite(pin, relayOff);
    pinMode(pin, OUTPUT);
  }
  analogWrite(C88::P0, 0);
  analogWrite(C88::P1, 0);
  digitalWrite(relayPins[0], relayOn);
}

void loop() {
  static unsigned long relayChanged = 0;
  static unsigned long pwmChanged = 0;
  static uint8_t indexRelay = 0;
  static bool active = true;
  static uint8_t duty = 0;
  const unsigned long now = millis();

  if (now - relayChanged >= (active ? onMs : gapMs)) {
    relayChanged = now;
    if (active) {
      digitalWrite(relayPins[indexRelay], relayOff);
    } else {
      indexRelay = (indexRelay + 1) % (sizeof(relayPins) / sizeof(relayPins[0]));
      digitalWrite(relayPins[indexRelay], relayOn);
    }
    active = !active;
  }

  if (now - pwmChanged >= pwmStepMs) {
    pwmChanged = now;
    duty = duty == 255 ? 0 : duty + 1;
    analogWrite(C88::P0, duty);
    analogWrite(C88::P1, duty);
  }
}
