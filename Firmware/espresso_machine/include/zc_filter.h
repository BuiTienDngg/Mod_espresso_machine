#pragma once
#include <stdint.h>

// Frequency diagnostics only. A burst of edges counts as one candidate.
struct ZcFilter {
  uint32_t raw = 0, accepted = 0, lastRaw = 0, lastCandidate = 0;
  uint32_t sum = 0, periods[20] = {};
  unsigned count = 0, index = 0;
  bool started = false;

  __attribute__((always_inline)) void resetWindow() { sum = count = index = 0; }

  __attribute__((always_inline)) void edge(uint32_t now) {
    ++raw;
    const uint32_t quiet = now - lastRaw;
    lastRaw = now;
    const uint32_t dt = now - lastCandidate;
    // Require quiet before each burst so continuous kHz noise cannot alias.
    if (started && (quiet < 2000 || dt < 5000)) return;
    lastCandidate = now;
    if (!started || dt < 8000 || dt > 12000) {
      started = true;
      resetWindow();
      return;
    }
    ++accepted;
    if (count == 20) sum -= periods[index];
    else ++count;
    periods[index] = dt;
    sum += dt;
    if (++index == 20) index = 0;
  }

  unsigned hz(uint32_t now) {
    if (started && now - lastCandidate >= 40000) {
      resetWindow();
      if (now - lastRaw >= 40000) started = false;
    }
    return count < 5 ? 0 : (1000000UL * count + sum / 2) / sum;
  }
};
