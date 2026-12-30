#pragma once
#include <driver/rmt.h>
#include "sensors.h"

namespace heat {
constexpr auto channel = RMT_CHANNEL_0;
constexpr auto pin = GPIO_NUM_26;
static bool available = false, running = false, armed = false, qualifying = false, paused = false;
static uint32_t startedAt, lastPulse, epoch, lastSample, firstEdge, quietSince, rawCount;
static unsigned sent = 0, good = 0;
// Leave a margin for thermal lag below the requested 60 C cutoff.
constexpr float targetC = 59.5f, resumeC = 59.f, tripC = 60.f;
constexpr uint32_t sessionMs = 600000;
static float baseline;
static unsigned baselinePulse;
static bool demand = false;
static const char *fault = nullptr;
static const char *message = "WAIT ZC OFF";

inline void begin() {
  // 80 MHz APB / 80 = 1 us. No continuous mode, no queued future bursts.
  rmt_config_t cfg = RMT_DEFAULT_CONFIG_TX(pin, channel);
  available = rmt_config(&cfg)==ESP_OK;
  if (!available) message = "RMT ERROR";
}

inline void stop(const char *reason) {
  if (running && available) rmt_tx_stop(channel);
  running = armed = qualifying = false;
  demand = false;
  quietSince = millis();
  good = 0;
  message = fault ? fault : reason;
}

// Sensor and hardware faults require an explicit acknowledgement after inspection.
inline void trip(const char *reason) {
  fault = reason;
  stop(reason);
}

struct Crossing { uint32_t at, faults, raw; unsigned stable; };
inline Crossing crossing() {
  portENTER_CRITICAL(&inputs::zcMux);
  Crossing c{inputs::filter.lastCandidate, inputs::zcBreaks, inputs::filter.raw, inputs::stable50};
  portEXIT_CRITICAL(&inputs::zcMux);
  return c;
}

inline bool synchronized(Crossing c) {
  return c.stable >= 30 && micros()-c.at < 12000;
}

inline bool validTemp(const inputs::Sample &s) {
  return s.online && s.rawTemp>=5 && s.rawTemp<tripC &&
         s.temperature>=5 && s.temperature<tripC &&
         fabsf(s.rawTemp-s.temperature)<2;
}

// A deliberate pause persists until the operator re-enables automatic tests.
// Re-enabling never bypasses the quiet interval or the cooldown.
inline void togglePause() {
  if (fault) {
    fault = nullptr;
    paused = true;
    return stop("PAUSED");
  }
  paused = !paused;
  stop(paused ? "PAUSED" : "WAIT ZC OFF");
}

inline void update(const inputs::Sample &s) {
  const uint32_t now = millis();
  const bool stale = now-lastSample>250;
  lastSample = now;
  if (fault) return;
  if (!available || paused) {
    message = available ? "PAUSED" : "RMT ERROR";
    return;
  }
  const Crossing c = crossing();
  const bool changed = rawCount != c.raw;
  rawCount = c.raw;
  if (changed || stale) quietSince = now;
  if (stale || !validTemp(s)) {
    if (running || armed) {
      if (stale) return trip("DATA STALE");
      if (s.rawTemp>=tripC || s.temperature>=tripC) return trip("OVER TEMP");
      return trip("NTC FAULT");
    }
    return stop("NTC / LIMIT");
  }
  if (good<10) ++good;

  if (!running) {
    if (!armed) {
      // Do not count a reboot, a screen change or a short ZC dropout as a start.
      if (good<10 || changed || now-quietSince<2000) return;
      if (sent && now-lastPulse<60000) return stop("COOLDOWN");
      armed = true;
      message = "60 C READY";
      return;
    }
    if (!qualifying) {
      if (!changed) return;
      qualifying = true;
      firstEdge = now;
      message = "CHECK ZC";
    }
    if (now-firstEdge>1500 || !changed) return stop("ZC LOST");
    if (!synchronized(c)) return;
    armed = qualifying = false;
    running = true;
    startedAt = now;
    epoch = c.faults;
    sent = 0;
    demand = false;
  }
  if (!synchronized(c) || c.faults!=epoch) return stop("ZC LOST");
  if (now-startedAt>=sessionMs-40) return stop("TIME LIMIT");
  const float temp = fmaxf(s.rawTemp, s.temperature);
  if (temp >= targetC) demand = false;
  if (!demand && temp <= resumeC) {
    demand = true;
    baseline = s.temperature;
    baselinePulse = sent;
  }
  if (!demand) {
    message = "HOLD 59.5 C";
    return;
  }
  // Count 20 ms mains cycles, including both cycles of a 40 ms burst.
  const bool boost = temp < 50.f && sent-baselinePulse != 19;
  const uint32_t interval = boost ? 100 : temp < 55.f ? 200 :
                            temp < 58.f ? 500 : temp < 59.f ? 1000 : 2000;
  message = boost ? "60 C / 40%" : interval == 200 ? "60 C / 10%" :
            interval == 500 ? "60 C / 4%" : interval == 1000 ? "60 C / 2%" : "60 C / 1%";
  if (sent && now-lastPulse<interval) return;
  // Let residual heat reach the probe without sending a 21st cycle.
  if (sent-baselinePulse >= 20) {
    if (s.temperature < baseline+0.2f) {
      if (now-lastPulse < 10000) {
        message = "WAIT RISE / OFF";
        return;
      }
      return trip("NO TEMP RISE");
    }
    baseline = s.temperature;
    baselinePulse = sent;
  }

  // Split 40 ms across two HIGH fields. The next zero item ends TX at idle LOW.
  rmt_item32_t items[2] = {};
  items[0].level0 = 1;
  items[0].duration0 = 20000;
  items[0].level1 = boost ? 1 : 0;
  items[0].duration1 = boost ? 20000 : 10;
  if (rmt_fill_tx_items(channel,items,2,0)!=ESP_OK) return trip("RMT ERROR");
  const uint32_t waitStart = micros();
  while (micros()-waitStart<12000) {
    const Crossing next = crossing();
    if (next.faults!=epoch) return stop("ZC LOST");
    if (next.at!=c.at) {
      if (!synchronized(next) || micros()-next.at>400 ||
          millis()-startedAt>=sessionMs-40 || millis()-lastSample>25)
        return stop("TIMING");
      if (rmt_tx_start(channel,true)!=ESP_OK) return trip("RMT ERROR");
      lastPulse = millis();
      sent += boost ? 2 : 1;
      Serial.printf("HEAT cycle %u, %.2f C, target %.1f C\n",sent,s.temperature,targetC);
      return;
    }
    delayMicroseconds(40);
  }
  stop("ZC LOST");
}
} // namespace heat
