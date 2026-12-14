#pragma once
#include <stdint.h>

namespace orbit_canvas {
enum Artwork : uint8_t { Comet, Murmuration, Resonance, Totality, ArtworkCount };
constexpr unsigned ArtPeriod=18400, PulseLife=3600;
struct Pulse {
  uint16_t age=PulseLife;
  uint8_t side=0,x=128,y=128;
};
// Rotations follow the hardware identities. The height correction follows the
// physical right-hand position when the pair trades places.
struct Alignment {
  int16_t rotation[2]={0,0};  // tenths of a degree clockwise
  int16_t shift=0;            // right picture moves down, in display pixels
  bool valid() const {
    return rotation[0]>=-1800&&rotation[0]<=1800&&rotation[1]>=-1800&&rotation[1]<=1800&&shift>=-260&&shift<=260;
  }
  float trimAngle(int hardwareSide) const {return rotation[hardwareSide]*.001745329252f;}
};
struct AlignmentGuide {
  Alignment correction{};
  uint8_t gap=32,visible=0;
  bool valid() const {return correction.valid() && visible<=1;}
};
static_assert(sizeof(AlignmentGuide)==8,"Alignment radio data");
}
