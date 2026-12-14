#pragma once
#include <stdint.h>
#include <algorithm>

namespace orbit_gif {
constexpr int minScale = 25;
constexpr int maxScale = 300;
constexpr int sourceSize = 192;

// Offset is measured on the destination grid. Sample pixel centres so that
// opposites crop symmetrically at zero offset, even at fractional zoom.
inline void mapAxis(int16_t* indices, int destinationSize, int sourcePixels, int percent, int offset = 0) {
  const int extent = destinationSize * percent;
  for (int x = 0; x < destinationSize; ++x) {
    const int coordinate = extent + (2 * (x - offset) + 1 - destinationSize) * 100;
    indices[x] = coordinate < 0 || coordinate >= 2 * extent
        ? -1 : int16_t(coordinate * sourcePixels / (2 * extent));
  }
}

template<bool byteSwap>
inline void drawRow(uint16_t* destination, int count, const int16_t* xMap, int sourceY,
                    const uint8_t* frame) {
  if (sourceY < 0) {
    std::fill_n(destination, count, uint16_t(0));
    return;
  }
  const uint8_t* row = frame + 2 * sourceSize * sourceY;
  for (int x = 0; x < count; ++x) {
    uint16_t color = 0;
    if (xMap[x] >= 0) {
      const uint8_t* pixel = row + 2 * xMap[x];
      color = uint16_t(pixel[0]) | (uint16_t(pixel[1]) << 8);
      if (byteSwap) color = uint16_t((color << 8) | (color >> 8));
    }
    destination[x] = color;
  }
}
}
