#pragma once
#include <math.h>

// Keep a two-pixel guard outside the nominal glass and preserve the panel's
// even-coordinate transfer alignment. The opposite edge is its mirror image.
static inline int round_display_inset(int size, int y) {
  const float center = (size - 1) * .5f;
  const float radius = size * .5f + 2.f;
  const float dy = y - center;
  const int edge = (int)floorf(center - sqrtf(radius * radius - dy * dy));
  return edge > 0 ? edge & ~1 : 0;
}
