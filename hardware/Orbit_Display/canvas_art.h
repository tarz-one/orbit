#pragma once
#include "canvas_scene.h"
#include "canvas_work.h"
#include <algorithm>

namespace orbit_canvas {
constexpr float Tau=6.28318530718f;
inline float limit(float x,float lo=0,float hi=1) {return std::max(lo,std::min(hi,x));}
inline float noise(unsigned n) {
  n^=n>>16;n*=0x7feb352du;n^=n>>15;n*=0x846ca68bu;n^=n>>16;
  return (n>>8)*(1.f/16777216.f);
}
inline uint32_t tint(uint32_t a,uint32_t b,float t) {
  const int w=int(limit(t)*256),u=256-w;
  return (((((a>>16)&255)*u+((b>>16)&255)*w)>>8)<<16) |
         (((((a>>8)&255)*u+((b>>8)&255)*w)>>8)<<8) | (((a&255)*u+(b&255)*w)>>8);
}
struct CanvasBrush {
  visual::Frame& f;
  int origin;
  float c,s;
  int shift=0;
  Point local(float x,float y) const {
    float dx=x-origin-232.5f,dy=y+shift-232.5f;
    return {232.5f+c*dx-s*dy,232.5f+s*dx+c*dy};
  }
  void add(visual::Shape shape,Point a,Point b,int width,uint32_t color,int alpha) {
    if(alpha<=0||width<=0)return;
    if(f.count==visual::kMaxCommands){f.overflow=true;return;}
    f.commands[f.count++]={shape,uint8_t(std::min(alpha,255)),int16_t(std::lround(a.x)),int16_t(std::lround(a.y)),
                           int16_t(std::lround(b.x)),int16_t(std::lround(b.y)),int16_t(width),color};
  }
  void line(Point a,Point b,int width,uint32_t color,int alpha=255) {
    a=local(a.x,a.y);b=local(b.x,b.y);
    if(std::max(a.x,b.x)<-width||std::min(a.x,b.x)>465+width||std::max(a.y,b.y)<-width||std::min(a.y,b.y)>465+width)return;
    add(visual::Line,a,b,width,color,alpha);
  }
  void spot(float x,float y,int radius,uint32_t color,int alpha=255,int core=-1) {
    auto p=local(x,y);
    if(p.x+radius<0||p.x-radius>465||p.y+radius<0||p.y-radius>465)return;
    add(core<0?visual::Disc:visual::Halo,p,{float(std::max(0,core)),0},radius,color,alpha);
  }
};
struct ArtScene {
  CanvasBrush brush;
  int side;
  bool joined;
  float width,time,knob;
  Pulse pulse;
  int rightShift=0;
  float sourceX() const {return (joined&&pulse.side?width-466.f:0)+pulse.x*(465.f/255.f);}
  float sourceY() const {return pulse.y*(465.f/255.f)-(joined&&pulse.side?rightShift:0);}
  bool active() const {return pulse.age<PulseLife && (joined||pulse.side==side);}
};
inline void murmuration(ArtScene& a) {
  auto& b=a.brush;
  const float w=a.width,t=a.time,stage=a.joined?0:a.side*1.7f;
  const float moon=w*(a.joined?.22f:.27f);
  b.spot(moon,130,29,0x28769a,94,14);b.spot(moon,130,15,0xa7e4d8);
  b.spot(moon+6,126,15,0x081625);
  // A low reed bed gives the silhouettes a stationary horizon.
  Point bank{0,375};
  for(unsigned i=0;i<56;i++) {
    float x=(i+noise(i+15))*(w/56),y=375+12*std::sin(x*.008f+stage);
    float h=6+noise(i+261)*24;
    b.line({x,y},{x+4*std::sin(t+x*.015f),y-h},1,0x387686,100);
    b.line(bank,{x,y},1,0x347080,132);bank={x,y};
  }
  const int birds=48+int(78*a.knob);
  for(int i=0;i<birds;i++) {
    float u=noise(i+311)-.5f,v=noise(i+627)-.5f,d=noise(i+59);
    float flow=t+stage+u*3.4f;
    float x=w*(.5f+.23f*std::sin(t+stage)+u*(.76f+.12f*std::cos(t)))+19*std::sin(2*flow+7*d);
    float y=222+64*std::sin(flow*1.f+t)+56*std::sin(t+u*5.4f+stage)+v*(73+63*(.5f+.5f*std::cos(flow)));
    float burst=0;
    if(a.active()) {
      const float dx=x-a.sourceX(),dy=y-a.sourceY(),dist=std::hypot(dx,dy);
      float p=limit((a.pulse.age-dist*1.40f)/1820.f);
      burst=std::sin(Tau*.5f*p);
      float k=burst*(68+72*d)/std::max(16.f,dist);
      x+=dx*k+(a.pulse.side?-1:1)*burst*39;
      y+=dy*k+burst*17*std::sin(i*2.4f);
    }
    float heading=.65f*std::sin(flow+t)+.33f*std::cos(t+u*5.4f);
    float wing=2.1f+3.8f*std::sin(13*t+i*2.21f),span=3.3f+6.1f*d;
    Point mid{x,y};
    uint32_t color=tint(0x358da6,0xd7ffe5,d*.85f+.15f*burst);
    Point left{x-span,y-wing-heading*span},right{x+span,y-wing+heading*span};
    if(d>.59f) {
      Point elbow{x-span*.54f,y-wing*.83f-heading*span*.5f-2};
      b.line(left,elbow,1,color,185);b.line(elbow,mid,3,color);
      elbow={x+span*.53f,y-wing*.83f+heading*span*.5f-2};
      b.line(mid,elbow,2,0xc1f5e4);b.line(elbow,right,1,color,220);
      b.line(mid,{x-2,y+3},2,tint(color,0xf6cf96,.48f));
    }else{
      b.line(left,mid,2,color,172+int(78*d));
      b.line(mid,right,1,tint(color,0x72c3fb,.38f),230);
    }
  }
}
inline void resonance(ArtScene& a) {
  auto& b=a.brush;const float w=a.width,t=a.time+(a.joined?0:a.side*.75f);
  const int steps=a.joined?56:32;
  constexpr int strings=13;
  float drift[57],bend[57],twist[57],spark[57],wave[57];
  const float at=a.pulse.age*.001f,src=a.sourceX(),targetY=a.sourceY();
  const float decay=limit(1-at/3.6f);
  for(int i=0;i<=steps;i++){
    const float u=float(i)/steps,x=u*w;
    drift[i]=233+58*std::sin(Tau*u+t)+32*std::sin(Tau*2*u-t);
    twist[i]=Tau*u*(1+.52f*a.knob)+t;
    bend[i]=std::sin(t+u*Tau);
    float move=0,light=0;
    if(a.active()) {
      float distance=std::abs(x-src),reflected=std::min(x+src,2*w-x-src);
      for(int pass=0;pass<2;pass++) {
        float delta=((pass?reflected:distance)-at*(325+190*a.knob))/(42+20*(1-a.knob));
        float envelope=1/(1+delta*delta);envelope*=envelope;
        move+=(pass?-.55f:1.f)*envelope*std::cos(1.8f*delta);
        light=std::max(light,envelope*(pass?.65f:1.f));
      }
    }
    wave[i]=move*decay;spark[i]=light*decay;
  }
  for(int j=0;j<strings;j++) {
    const float n=float(j)/(strings-1),offset=2*n-1;
    const uint32_t thread=n<.55f?tint(0x63c9ff,0x9566ff,n/.55f):tint(0xb16de4,0xffbd70,(n-.55f)/.45f);
    Point prev{};
    for(int i=0;i<=steps;i++) {
      float strand=twist[i]+1.95f*offset;
      float y=drift[i]+68*std::sin(strand)+offset*(30+20*bend[i]);
      float weight=.36f+.64f/(1+std::abs(targetY-y)*.018f);
      y+=wave[i]*(targetY<233?-95:95)*weight;
      Point p{w*float(i)/steps,y};float depth=.5f+.5f*std::cos(strand);
      if(i) {
        uint32_t c=tint(thread,0xfff6d9,spark[i]*.8f);
        if((j==1||j==5||j==10)&&depth>.42f)b.line(prev,p,7,c,60);
        b.line(prev,p,depth>.71f?3:depth>.22f?2:1,c,154+int(98*depth));
      }
      if(j%3==1 && i==int((.5f+.49f*std::sin(t+j*2.1f))*steps)){
        b.spot(p.x,p.y,8,thread,164,2);b.spot(p.x,p.y,2,0xfff4dd);
      }
      prev=p;
    }
  }
}
inline Point flarePoint(float x0,float x1,float y0,float y1,float p,float lift) {
  return {x0+(x1-x0)*p,y0+(y1-y0)*p-lift*std::sin(Tau*.5f*p)};
}
inline void totality(ArtScene& a) {
  auto& b=a.brush;const float w=a.width,t=a.time,age=a.pulse.age*.001f;
  const int count=a.joined?2:1;
  for(int i=0;i<count;i++) {
    const int which=a.joined?i:a.side;
    float x=a.joined&&i?w-233:233,y=233+10*std::sin(t+which*2.9f);
    if(a.joined && i!=a.side)continue; // Both stellar discs fit inside their own rim.
    float react=0;
    if(a.active()) {
      float arrival=which==a.pulse.side?0:1.55f;
      if(age>=arrival) {float beat=limit((age-arrival)/1.48f);react=std::sin(Tau*.5f*beat)*(1-.4f*beat);}
    }
    float r=78+9*std::sin(t+which*2.3f)+react*12;
    b.spot(x,y,int(r+32+29*a.knob+20*react),0xe95f24,190,int(r-3));
    for(int j=0;j<60;j++) {
      float theta=Tau*j/60+.032f*std::sin(t*2+j);
      float len=9+(13+32*a.knob+26*react)*noise(j+19)*(1+.48f*std::sin(3*theta+t));
      Point prev{x+r*std::cos(theta),y+r*std::sin(theta)};
      for(int k=1;k<=4;k++) {
        float u=k*.25f,rr=r+len*u,aa=theta+.12f*u*u*std::sin(t+theta*3);
        Point p{x+rr*std::cos(aa),y+rr*std::sin(aa)};
        b.line(prev,p,k==1?2:1,k<3?0xffaf53:0xff6e32,206-k*31);prev=p;
      }
    }
    for(int j=0;j<5;j++) {
      float start=j*1.38f+.18f*std::sin(t+j+which)+which*.55f;Point prev{};
      for(int k=0;k<=13;k++) {
        const float u=k/13.f,arch=std::sin(u*Tau*.5f);
        const float aa=start+u*(.32f+.18f*std::sin(j+2*t));
        float rr=r+(15+32*noise(j+8)+react*31)*arch;
        Point p{x+rr*std::cos(aa),y+rr*std::sin(aa)};
        if(k)b.line(prev,p,1,0xff7650,150+int(60*arch));prev=p;
      }
    }
    b.spot(x,y,int(r),0xffab43);b.spot(x,y,int(r-4),0xffe1a0);
    float coverX=x+(which?-1:1)*(9+15*std::sin(t)),coverY=y+9*std::cos(t+which);
    b.spot(coverX,coverY,int(r-2),0x07060d);
    float theta=std::atan2(y-coverY,x-coverX);
    float bx=x+r*std::cos(theta),by=y+r*std::sin(theta);
    b.spot(bx,by,18,0xffc370,190,3);b.spot(bx,by,4,0xfff6d5);
  }
  if(!a.active())return;
  float p=limit(age/1.68f);
  const bool reverse=a.pulse.side!=0;
  float x0=a.joined?(reverse?w-313:313):153,x1=a.joined?(reverse?313:w-313):313;
  float lift=55+(255-a.pulse.y)*.27f;
  for(int k=22;k>=0;k--) {
    float q=p-k*.009f;
    if(q<0||age>1.68f+k*.015f)continue;
    Point f=flarePoint(x0,x1,228,228,q,lift);
    float hot=1-k/24.f;
    f.y+=7*(1-hot)*std::sin(35*q+t);
    b.spot(f.x,f.y,2+int(5*hot),tint(0xfa5d32,0xffffc6,hot),65+int(186*hot));
    if(!k)b.spot(f.x,f.y,18,0xff923f,200,6);
  }
}
inline void drawArt(visual::Frame& frame,int side,int gap,bool joined,uint32_t phase,
                    float angle,int work,int tuning,unsigned clock,Pulse pulse,int rightShift=0) {
  if(work<=Comet||work>=ArtworkCount){draw(frame,side,gap,joined,phase,angle,rightShift);return;}
  frame.count=0;frame.overflow=false;
  ArtScene scene{{frame,joined?side*(466+gap):0,std::cos(angle),std::sin(angle),joined&&side?rightShift:0},side,joined,
                 float(joined?932+gap:466),Tau*(clock%ArtPeriod)/ArtPeriod,limit(tuning*.01f),pulse,rightShift};
  if(work==Murmuration)murmuration(scene);
  else if(work==Resonance)resonance(scene);
  else totality(scene);
}
inline void drawAlignment(visual::Frame& frame,int side,int gap,float angle,int rightShift) {
  frame.count=0;frame.overflow=false;
  CanvasBrush b{frame,side*(466+gap),std::cos(angle),std::sin(angle),side?rightShift:0};
  const float seam=(932+gap)*.5f;
  for(float y:{166.5f,298.5f})b.line({-300,y},{1232.f+gap,y},1,0x517385);
  b.line({-300,232.5f},{1232.f+gap,232.5f},3,0x74ffda);
  for(int direction:{-1,1}){
    const float dx=380,dy=direction*dx*.52f;
    b.line({seam-dx,232.5f-dy},{seam+dx,232.5f+dy},2,direction>0?0xffbd70:0xadacff);
  }
  for(int panel=0;panel<2;panel++){
    float x=232.5f+panel*(466+gap);
    b.line({x,205},{x,260},1,0xcde4ec);b.spot(x,232.5f,4,0xf3fff9);
  }
}
inline uint8_t touchByte(float v){return uint8_t(std::lround(limit(v,0,465)*255/465));}
}
