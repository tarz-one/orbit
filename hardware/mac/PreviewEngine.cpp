#include "visual_engine.h"
#include "gif_scaling.h"
#include "canvas_art.h"
#include <cstring>
#include <algorithm>
struct Preview { visual::Engine engine; visual::Frame frame; };
extern "C" void* orbit_preview_create() { return new Preview; }
extern "C" void orbit_preview_destroy(void* p) { delete static_cast<Preview*>(p); }

static int packFrame(const visual::Frame& frame,unsigned char* out,int capacity) {
  static_assert(sizeof(visual::Command)==16,"Preview packet layout");
  int count=int(frame.count),size=2+count*16;
  if(!out||size>capacity||frame.overflow)return 0;
  out[0]=count&255;out[1]=count>>8;std::memcpy(out+2,frame.commands,count*16);return size;
}
extern "C" int orbit_canvas_art_frame(unsigned phase,int gap,int nearby,int work,int tuning,
    unsigned clock,int age,int from,int x,int y,unsigned char* out,int capacity) {
  using namespace orbit_canvas;
  if(!out||phase>=Period||gap<0||gap>MaxGap||(nearby!=0&&nearby!=1)||
     work<0||work>=ArtworkCount||tuning<0||tuning>100||clock>=ArtPeriod||age<0||
     unsigned(age)>PulseLife||from<0||from>1||x<0||x>255||y<0||y>255)return 0;
  Pulse pulse{uint16_t(age),uint8_t(from),uint8_t(x),uint8_t(y)};
  visual::Frame frame;int used=0;
  for(int side=0;side<2;++side) {
    drawArt(frame,side,gap,nearby!=0,phase,0,work,tuning,clock,pulse);
    int size=packFrame(frame,out+used,capacity-used);if(!size)return 0;used+=size;
  }
  return used;
}
extern "C" int orbit_canvas_frame(unsigned phase,int gap,int nearby,unsigned char* out,int capacity) {
  return orbit_canvas_art_frame(phase%orbit_canvas::Period,gap,nearby!=0,orbit_canvas::Comet,50,
                                0,orbit_canvas::PulseLife,0,128,128,out,capacity);
}

// Prepare a placement that an existing display can play at its native scale.
extern "C" int orbit_place_gif(const uint8_t* packed, size_t bytes, int percent,
                               int xOffset, int yOffset, uint16_t* output, size_t outputPixels) {
  constexpr int side = orbit_gif::sourceSize;
  constexpr size_t framePixels = side * side;
  if (!packed || !output || bytes < 12 || std::memcmp(packed, "ORBG", 4) != 0 ||
      percent < orbit_gif::minScale || percent > orbit_gif::maxScale ||
      xOffset < -288 || xOffset > 288 || yOffset < -288 || yOffset > 288) return 0;
  auto field = [packed](int offset) { return packed[offset] | (int(packed[offset + 1]) << 8); };
  const int count = field(8);
  if (field(4) != side || field(6) != side || field(10) != 12 || count < 1 || count > 72 ||
      bytes != 12 + count * framePixels * 2 || outputPixels != count * framePixels) return 0;

  int16_t xMap[side], yMap[side];
  orbit_gif::mapAxis(xMap, side, side, percent, xOffset);
  orbit_gif::mapAxis(yMap, side, side, percent, yOffset);
  for (int i = 0; i < count; ++i) {
    const auto* frame = packed + 12 + i * framePixels * 2;
    for (int y = 0; y < side; ++y) {
      orbit_gif::drawRow<false>(output + i * framePixels + y * side, side, xMap, yMap[y], frame);
    }
  }
  return 1;
}
extern "C" int orbit_scale_gif(const uint8_t* packed, size_t bytes, int percent,
                               uint16_t* output, size_t outputPixels) {
  return orbit_place_gif(packed, bytes, percent, 0, 0, output, outputPixels);
}
extern "C" int orbit_preview_frame(void* pointer,int mode,int palette,int paused,const float* values,unsigned accent,float dt,float tx,float ty,int touching,float gx,float gy,int pulse,unsigned char* out,int capacity) {
  auto& p=*static_cast<Preview*>(pointer);
  visual::Settings settings{values[0],values[1],values[2],values[3],values[4],values[5],accent,values[6],values[7],values[8]};
  p.engine.configure(settings);p.engine.setMode(mode);p.engine.setPalette(palette);p.engine.setPaused(paused!=0);
  if(pulse) p.engine.pulse(tx,ty);
  visual::Input input{gx,gy,tx,ty,touching!=0};p.engine.step(dt,input);p.engine.render(p.frame);
  return p.engine.healthy()?packFrame(p.frame,out,capacity):0;
}
