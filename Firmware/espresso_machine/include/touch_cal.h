#pragma once
#include <stdint.h>
#include <math.h>

namespace touch {
struct Point { int x, y; };
constexpr Point targets[] = {{20,20},{299,20},{299,219},{20,219},{160,120}};

// Raw controller coordinates of the corners in display order, then center.
// Keeping the samples lets us validate the saved calibration again on boot.
struct Calibration {
  Point p[5];

  Point map(Point r) const {
    // Average opposite edges. Inverting these two vectors handles rotated,
    // swapped and mirrored touch panels without assuming a controller axis.
    const int ax = p[1].x+p[2].x-p[0].x-p[3].x;
    const int ay = p[1].y+p[2].y-p[0].y-p[3].y;
    const int bx = p[2].x+p[3].x-p[0].x-p[1].x;
    const int by = p[2].y+p[3].y-p[0].y-p[1].y;
    const int det = ax*by-ay*bx;
    if (abs(det) < 4000000) return {-999,-999};
    const int dx = 4*r.x-p[0].x-p[1].x-p[2].x-p[3].x;
    const int dy = 4*r.y-p[0].y-p[1].y-p[2].y-p[3].y;
    return {int(lroundf(159.5f + 139.5f*(dx*by-dy*bx)/det)),
            int(lroundf(119.5f + 99.5f*(dy*ax-dx*ay)/det))};
  }

  bool valid() const {
    for (auto r : p)
      if (r.x <= 0 || r.x >= 4095 || r.y <= 0 || r.y >= 4095) return false;
    for (int i=0; i<5; ++i) {
      Point q = map(p[i]);
      if (abs(q.x-targets[i].x)>14 || abs(q.y-targets[i].y)>14) return false;
    }
    return true;
  }
};
} // namespace touch
