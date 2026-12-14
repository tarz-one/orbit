#pragma once
#include "visual_engine.h"
#include <cmath>

namespace orbit_canvas {
constexpr int Period = 4600;
constexpr int MaxGap = 255;
struct Point { float x,y; };

// Both panels sample the same world. Each panel clips its own 466-pixel circle.
inline Point comet(float t, int gap, bool nearby, int side) {
  constexpr float tau=6.283185307f;
  if(nearby) return {233.f+(466+gap)*(.5f-.5f*std::cos(tau*t)),233.f-68.f*std::sin(2*tau*t)};
  return {233.f+side*(466+gap)+104.f*std::cos(tau*t+side*2.1f),233.f+57.f*std::sin(tau*t+side*2.1f)};
}
inline void draw(visual::Frame& frame,int side,int gap,bool nearby,uint32_t phase,float angle=0,int rightShift=0) {
  frame.count=0; frame.overflow=false;
  const int origin=side*(466+gap);
  const float c=std::cos(angle),s=std::sin(angle);
  auto add=[&](visual::Shape shape,float x,float y,int core,int radius,uint32_t color,int opacity) {
    x-=origin;
    if(nearby && side)y+=rightShift;
    if(angle!=0) {
      const float dx=x-232.5f,dy=y-232.5f;
      x=232.5f+c*dx-s*dy;y=232.5f+s*dx+c*dy;
    }
    if(x+radius<0 || x-radius>465 || y+radius<0 || y-radius>465) return;
    frame.commands[frame.count++]={shape,uint8_t(opacity),int16_t(std::lround(x)),int16_t(std::lround(y)),
                                    int16_t(core),0,int16_t(radius),color};
  };
  // A few fixed stars give the moving trail a scale on dark glass.
  for(int i=0;i<44;++i) {
    const int x=(i*179+i*i*7+side*83+9)%466, y=(i*83+i*i*11+side*59+27)%466;
    add(visual::Disc,x+origin,y,0,i%13==0?2:1,0x779acc,55+i%4*29);
  }
  const float t=float(phase%Period)/Period;
  for(int i=105;i>=0;--i) {
    const auto p=comet(float(i)/106.f,gap,nearby,side);
    add(visual::Disc,p.x,p.y,0,1,0x627db9,84);
  }
  for(int i=22;i>0;--i) {
    const float fraction=1.f-float(i)/23.f;
    const auto p=comet(t-i*.0028f,gap,nearby,side);
    add(visual::Disc,p.x,p.y,0,2+int(7*fraction),i>12?0x5155f1:0x4b98ff,24+int(190*fraction*fraction));
  }
  const auto p=comet(t,gap,nearby,side);
  add(visual::Halo,p.x,p.y,7,36,0x4596ff,200);
  add(visual::Disc,p.x,p.y,0,10,0x89d4ff,255);
  add(visual::Disc,p.x-1,p.y-1,0,6,0xf6fbff,255);
}

struct Range {
  float rssi=0;
  uint32_t last=0;
  bool seen=false, near=false;
  int streak=0;
  bool fresh(uint32_t now) const {return seen && uint32_t(now-last)<1800;}
  void sample(int dbm,uint32_t now) {
    if(!fresh(now)) {rssi=float(dbm);near=false;streak=0;}
    else rssi+=.25f*(dbm-rssi);
    seen=true;last=now;
    const bool crossing=near?rssi<=-65:rssi>=-55;
    streak=crossing?streak+1:0;
    if(streak>=(near?5:3)) {near=!near;streak=0;}
  }
};
}
