#include "visual_raster.h"
#include <math.h>
#include <algorithm>

namespace visual {
namespace {
uint16_t swapped(uint16_t v) { return uint16_t((v<<8)|(v>>8)); }
uint16_t rgb565(uint32_t color) {
  return uint16_t(((color>>8)&0xf800)|((color>>5)&0x07e0)|((color>>3)&0x001f));
}
int floor16(int32_t x) { return x>=0?x/65536:(x-65535)/65536; }
struct Raster {
  const Surface& s;
  int left,top,right,bottom;
  void pixel(int x,int y,uint16_t color,unsigned opacity) const {
    if(opacity==0 || x<left || x>right || y<top || y>bottom) return;
    uint16_t* p=s.pixels+(y-s.originY)*s.stride+(x-s.originX);
    if(opacity>=255) {*p=s.byteSwap?swapped(color):color; return;}
    uint16_t old=s.byteSwap?swapped(*p):*p;
    unsigned a=opacity+(opacity>>7), b=256-a;
    // Separate red and blue by eight more bits before 8-bit interpolation.
    // Interpolating packed F81F directly leaks red's fractional bits into blue.
    uint32_t sourceRB=(uint32_t(color&0xf800)<<8)|(color&0x001f);
    uint32_t oldRB=(uint32_t(old&0xf800)<<8)|(old&0x001f);
    uint32_t blendedRB=(sourceRB*a+oldRB*b)>>8;
    uint32_t rb=((blendedRB>>8)&0xf800)|(blendedRB&0x001f);
    uint32_t g=(((color&0x07e0)*a+(old&0x07e0)*b)>>8)&0x07e0;
    uint16_t result=uint16_t(rb|g);
    *p=s.byteSwap?swapped(result):result;
  }
  void line(const Command& c,uint16_t color) const {
    int x0=c.x1,y0=c.y1,x1=c.x2,y1=c.y2;
    const bool steep=abs(y1-y0)>abs(x1-x0);
    if(steep) {std::swap(x0,y0); std::swap(x1,y1);}
    if(x0>x1) {std::swap(x0,x1); std::swap(y0,y1);}
    if(x0==x1) {pixel(c.x1,c.y1,color,c.opacity);return;}
    const int begin=std::max(x0,steep?top:left),end=std::min(x1,steep?bottom:right);
    if(begin>end) return;
    const int32_t gradient=int32_t((int64_t(y1-y0)*65536)/(x1-x0));
    const float slope=float(y1-y0)/(x1-x0);
    const int32_t half=int32_t(c.width*32768.f*sqrtf(1+slope*slope));
    int32_t center=int32_t(y0)*65536+int32_t(int64_t(gradient)*(begin-x0));
    for(int x=begin;x<=end;x++,center+=gradient) {
      const int32_t lo=center-half,hi=center+half;
      int first=std::max(floor16(lo+32768),steep?left:top);
      int last=std::min(floor16(hi+32767),steep?right:bottom);
      for(int y=first;y<=last;y++) {
        const int32_t coverage=std::min(hi,int32_t(y)*65536+32768)-std::max(lo,int32_t(y)*65536-32768);
        const unsigned a=unsigned((int64_t(c.opacity)*coverage+32768)/65536);
        if(steep) pixel(y,x,color,a); else pixel(x,y,color,a);
      }
    }
  }
  void disc(const Command& c,uint16_t color) const {
    float radius=c.width+.5f;
    int y0=std::max(top,int(c.y1)-c.width),y1=std::min(bottom,int(c.y1)+c.width);
    for(int y=y0;y<=y1;y++) {
      float dy=float(y-c.y1);
      float half=sqrtf(std::max(0.f,radius*radius-dy*dy));
      int x0=std::max(left,int(floorf(c.x1-half))),x1=std::min(right,int(ceilf(c.x1+half)));
      for(int x=x0;x<=x1;x++) {
        float coverage=std::min(1.f,std::max(0.f,half+.5f-fabsf(float(x-c.x1))));
        pixel(x,y,color,unsigned(c.opacity*coverage+.5f));
      }
    }
  }
  void halo(const Command& c, uint16_t color) const {
    const int outer = c.width;
    const int inner = c.x2;
    if (outer <= inner) return;
    const int outerSquared = outer * outer;
    const int innerSquared = inner * inner;
    const unsigned falloff = (1u << 20) / (outerSquared - innerSquared);
    const int firstY = std::max(top, c.y1 - outer);
    const int lastY = std::min(bottom, c.y1 + outer);
    for (int y = firstY; y <= lastY; ++y) {
      const int dy = y - c.y1;
      const int edge = outerSquared - dy * dy;
      const int extent = int(sqrtf(float(edge)));
      const int hole = innerSquared - dy * dy;
      const int first = hole > 0 ? int(ceilf(sqrtf(float(hole)))) : 0;
      // Only shade the annulus. The opaque sphere covers its centre.
      for (int dx = first; dx <= extent; ++dx) {
        const unsigned weight = std::min(256u, (unsigned(edge - dx * dx) * falloff) >> 12);
        const unsigned alpha = (c.opacity * weight * weight + 32768) >> 16;
        pixel(c.x1 + dx, y, color, alpha);
        if (dx) pixel(c.x1 - dx, y, color, alpha);
      }
    }
  }
};
}
void rasterize(const Frame& frame,const Surface& s) {
  if(!s.pixels || s.stride<=0 || s.rows<=0) return;
  Raster r{s,std::max(s.originX,s.clipX1),std::max(s.originY,s.clipY1),
             std::min(s.originX+s.stride-1,s.clipX2),std::min(s.originY+s.rows-1,s.clipY2)};
  if(r.left>r.right || r.top>r.bottom) return;
  for(size_t i=0;i<frame.count;i++) {
    const auto& c=frame.commands[i];
    if(c.opacity==0 || c.width<=0) continue;
    int padding=c.shape==Line?c.width+2:c.width+1;
    int x2=c.shape==Line?c.x2:c.x1,y2=c.shape==Line?c.y2:c.y1;
    if(std::max(int(c.x1),x2)+padding<r.left || std::min(int(c.x1),x2)-padding>r.right ||
       std::max(int(c.y1),y2)+padding<r.top || std::min(int(c.y1),y2)-padding>r.bottom) continue;
    uint16_t color=rgb565(c.color);
    switch (c.shape) {
      case Line: r.line(c, color); break;
      case Disc: r.disc(c, color); break;
      case Halo: r.halo(c, color); break;
    }
  }
}
}
