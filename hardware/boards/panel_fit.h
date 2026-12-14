#pragma once
#include <stdint.h>

// Porting aid for a custom driver with an upright, full square RGB565 source.
// Apply the panel's own rotation and byte order in the driver, exactly once.
// Matching nearest-neighbour mapping for drawing and already oriented touch.
namespace orbit {
template<unsigned Width, unsigned Height, unsigned Source = 466>
struct PanelFit {
    static_assert(Width >= 64 && Height >= 64 && Width <= 4096 && Height <= 4096, "panel dimensions");
    static_assert(Source >= 2 && Source <= 4096, "source dimensions");
    static constexpr unsigned diameter = Width < Height ? Width : Height;
    static constexpr unsigned left = (Width - diameter) / 2;
    static constexpr unsigned top = (Height - diameter) / 2;

    static bool touch(int x, int y, unsigned &sx, unsigned &sy) {
        const unsigned u = unsigned(x) - left, v = unsigned(y) - top;
        if (u >= diameter || v >= diameter) return false;
        const int dx = 2 * int(u) + 1 - int(diameter);
        const int dy = 2 * int(v) + 1 - int(diameter);
        if (unsigned(dx * dx + dy * dy) > diameter * diameter) return false;
        sx = (u * (Source - 1) + (diameter - 1) / 2) / (diameter - 1);
        sy = (v * (Source - 1) + (diameter - 1) / 2) / (diameter - 1);
        return true;
    }

    // Caller provides a scanline. The sampler can read an existing framebuffer.
    template<class Sample>
    static void row(unsigned y, uint16_t (&output)[Width], Sample sample) {
        for (unsigned x = 0; x < Width; ++x) {
            unsigned sx, sy;
            output[x] = y < Height && touch(int(x), int(y), sx, sy) ? sample(sx, sy) : 0;
        }
    }
};
}
