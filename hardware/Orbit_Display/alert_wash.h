#pragma once
#include "display_alert.h"
#include "round_span.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#ifdef __XTENSA__
#pragma GCC push_options
#pragma GCC optimize("O3")
#endif

namespace orbit_wash {
constexpr int Width = 466;

// A toroidal void-and-cluster pattern. Anchoring it to the glass avoids shimmer.
constexpr uint8_t thresholds[256] = {
     2,  5, 11,  8,  1,  2,  8,  0, 11,  4, 13,  9, 14,  7, 11, 15,
     4, 14,  0, 15,  5, 12, 15,  9,  6,  2,  8,  3,  6,  2,  5,  8,
     9, 12,  6,  4, 10,  7,  4,  1, 12, 15, 10,  1, 14, 11, 13,  1,
    13,  2,  8, 13,  1, 14,  2, 11,  8,  3,  7, 12,  4,  8,  3,  7,
     5,  0, 11,  3, 10,  6,  8, 14,  5,  0, 13,  9,  6,  0, 14, 10,
    15,  9,  6, 14,  9,  0, 12,  1, 10, 14,  4,  1, 15, 12,  6,  2,
     4, 12,  1,  5,  2, 15,  4,  6,  3,  8, 11,  7,  2, 10,  3,  8,
     0, 10,  7, 14, 12,  7, 10, 13, 12,  0,  6, 13,  9,  5, 11, 13,
    14,  5,  2,  9,  0,  6,  2,  8,  4, 15, 10,  4,  0, 15,  2,  7,
     9,  3, 11, 13,  4, 11, 15,  1,  9,  5,  2, 14,  6, 12,  8,  1,
    10, 15,  6,  7,  3, 12,  8,  3, 13, 12,  7, 11,  2,  9,  4, 13,
     2,  4,  0, 10, 14,  1,  5, 10,  7,  0,  4,  9,  5, 15,  3,  6,
     8, 11, 13,  2,  8,  6, 12, 15,  3, 11, 14,  1, 12,  0, 11, 14,
     1,  9,  5, 10, 13,  0,  7,  1,  9,  5,  8,  6, 13,  7,  9,  5,
    12, 15,  1,  7,  4, 15,  4, 10, 13,  1, 15,  3, 10,  3, 14,  3,
    10,  7,  3, 13,  9, 11,  5, 14,  3,  7, 11,  0,  5, 12,  0,  6,
};

struct CachedRow {
  uint16_t shade[Width], base[Width];
  uint32_t occupied;
};

template<bool Swap> class Wash {
 public:
  void begin(AlertKind kind) {
    const uint8_t edge[][3] = {{0,0,0}, {33,79,174}, {8,83,118}, {8,81,51}};
    const uint8_t core[][3] = {{0,0,0}, {85,162,255}, {47,213,208}, {74,214,128}};
    const int k = int(kind);
    constexpr int bend = 12;
    for (int i=0; i<Width; ++i) {
      const int dx=i-253;
      drop[i]=uint8_t(dx*dx*bend/(253*253));
      rowDepth[i]=uint8_t(bend + i*(Stops-1-bend)/(Width-1));
      inset[i]=int16_t(round_display_inset(Width,i));
    }
    for (int y=0; y<Stops; ++y) {
      const float t = float(y)/(Stops-1);
      const float smooth = t*t*(3.f-2.f*t);
      // A visible veil reaches the top pole. The brighter bloom still rises
      // from the lower edge and uses the original alert colors.
      const float shape = .72f + .28f*smooth;
      const float mix = .36f + .64f*smooth;
      for (int c=0; c<3; ++c) {
        const float component = edge[k][c] + (core[k][c]-edge[k][c])*mix;
        profile[y][c] = uint16_t(std::lround(shape*component*(c==1?63.f:31.f)*16.f/255.f));
      }
    }
    previous = -1;
  }

  void setLevel(uint16_t level) {
    if (level==previous) return;
    previous=level;
    for (int y=0; y<Stops; ++y) {
      const unsigned r=(profile[y][0]*unsigned(level)+2048)>>12;
      const unsigned g=(profile[y][1]*unsigned(level)+2048)>>12;
      const unsigned b=(profile[y][2]*unsigned(level)+2048)>>12;
      glow[y]=(r<<19)|(g<<9)|b;
      for (unsigned rank=0; rank<16; ++rank) black[y*16+rank]=wire(quantize(glow[y]+bias(rank)));
    }
    baseTable(baseRed,level,profile[Stops-1][0],19);
    baseTable(baseGreen,level,profile[Stops-1][1],9);
    baseTable(baseBlue,level,profile[Stops-1][2],0);
  }

  void paint(uint16_t* buffer, int originX, int originY, int stride,
             int x1, int y1, int x2, int y2) const {
    if (previous<=0) return;
    y1=std::max(y1,0); y2=std::min(y2,Width-1);
    for (int y=y1; y<=y2; ++y) {
      const int a=std::max<int>(x1,inset[y]), b=std::min<int>(x2,Width-1-inset[y]);
      if (a>b) continue;
      auto* dst=buffer+(y-originY)*stride+(a-originX);
      const uint8_t* noise=thresholds+(y&15)*16;
      for (int x=a; x<=b; ++x,++dst) {
        const unsigned shade=(rowDepth[y]-drop[x])*16+noise[x&15];
        *dst=tint(*dst,shade);
      }
    }
  }

  // Geometry and the Usage face stay put during a pulse. Store the shade at
  // each position once, and flag the groups that actually contain artwork.
  void capture(CachedRow& row, const uint16_t* source, int y) const {
    std::memcpy(row.base,source,sizeof(row.base));
    const auto* noise=thresholds+(y&15)*16;
    uint32_t occupied=0;
    for(int x=0;x<Width;++x) {
      row.shade[x]=(rowDepth[y]-drop[x])*16+noise[x&15];
      if(source[x]) occupied|=uint32_t(1)<<(x/16);
    }
    row.occupied=occupied;
  }

  void paintCached(uint16_t* out, const CachedRow& row, int y, int x1, int x2) const {
    if(previous<=0) {
      std::memcpy(out,row.base+x1,(x2-x1+1)*sizeof(*out));
      return;
    }
    const int a=std::max<int>(inset[y],x1), b=std::min<int>(Width-1-inset[y],x2);
    if(a>b) {std::memcpy(out,row.base+x1,(x2-x1+1)*sizeof(*out));return;}
    if(a>x1) std::memcpy(out,row.base+x1,(a-x1)*sizeof(*out));
    int x=a;
    while(x<=b) {
      const int group=x/16, end=std::min(b+1,(group+1)*16);
      auto* dest=out+(x-x1);
      if(row.occupied&(uint32_t(1)<<group)) {
        for(;x<end;++x) *dest++=tint(row.base[x],row.shade[x]);
      } else {
        // The dark areas need just a sequential read and one palette lookup.
        for(;x<end;++x) *dest++=black[row.shade[x]];
      }
    }
    if(b<x2) std::memcpy(out+(b+1-x1),row.base+b+1,(x2-b)*sizeof(*out));
  }
 private:
  static constexpr int Stops=160;
  // Carry four fractional bits per channel until the final RGB565 rounding.
  static uint32_t bias(unsigned rank) {return rank*((1u<<19)+(1u<<9)+1);}
  static uint16_t quantize(uint32_t v) {return uint16_t(((v>>12)&0xf800)|((v>>8)&0x07e0)|((v>>4)&31));}
  static uint16_t wire(uint16_t c) {return Swap?__builtin_bswap16(c):c;}
  uint16_t tint(uint16_t pixel,unsigned shade) const {
    if(!pixel) return black[shade];
    const uint16_t color=wire(pixel);
    return wire(quantize(glow[shade>>4]+baseRed[color>>11]+baseGreen[(color>>5)&63]
                         +baseBlue[color&31]+bias(shade&15)));
  }
  template<size_t N>
  static void baseTable(uint32_t (&table)[N], unsigned level, unsigned peak, unsigned shift) {
    constexpr unsigned max16=(N-1)*16;
    const unsigned bright=(peak*level+2048)>>12;
    // A small tint on whites keeps the pulse visible over bright GIFs too.
    const unsigned whiteTint=((max16-peak)*level+8192)>>14;
    const unsigned transmit=max16-bright-whiteTint;
    for (unsigned i=0; i<N; ++i) table[i]=((i*transmit+(N-1)/2)/(N-1))<<shift;
  }
  int previous = -1;
  uint8_t drop[Width], rowDepth[Width];
  int16_t inset[Width];
  uint16_t profile[Stops][3], black[Stops*16];
  uint32_t glow[Stops], baseRed[32], baseGreen[64], baseBlue[32];
};
}
#ifdef __XTENSA__
#pragma GCC pop_options
#endif
