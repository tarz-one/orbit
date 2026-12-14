#pragma once
#include "visual_engine.h"

namespace visual {
// A clipped view of LVGL's existing transfer buffer. No framebuffer allocation.
struct Surface {
  uint16_t* pixels;
  int originX, originY, stride, rows;
  int clipX1, clipY1, clipX2, clipY2;
  bool byteSwap;
};
void rasterize(const Frame& frame, const Surface& surface);
}
