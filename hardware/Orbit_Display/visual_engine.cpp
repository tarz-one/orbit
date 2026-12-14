#include "visual_engine.h"
#include <math.h>

namespace visual {
namespace {
constexpr float pi = 3.14159265358979323846f;
constexpr float tau = 2*pi;
constexpr float arenaRadius = 218;
float clamp(float x, float lo, float hi) { return fminf(hi, fmaxf(lo,x)); }
struct Point { float x, y; };
Point polar(float x, float y, float r, float a) { return {x+r*cosf(a),y+r*sinf(a)}; }
uint32_t mix(uint32_t a, uint32_t b, float t) {
  t=clamp(t,0,1); uint32_t c=0;
  for(int s=0;s<=16;s+=8) c|=uint32_t(((a>>s)&255)*(1-t)+((b>>s)&255)*t)<<s;
  return c;
}
struct Ink { uint32_t main, second, light; };
const Ink inks[6][3] = {
 {{0xff3824,0xff9424,0xffedb0},{0x6465ff,0xf84acb,0xe3d8ff},{0x13d7d2,0x2589ff,0xc8fff4}},
 {{0x00e9ff,0xa436ff,0xffc7fd},{0xee7c45,0xe93885,0xffd8b3},{0x92e7c1,0x1e9bdb,0xeaffed}},
 {{0xffb842,0xf54c91,0xfff1b7},{0x38c7e6,0x356be9,0xd4faff},{0xf37d9b,0x984dca,0xffdee7}},
 {{0x20ffe6,0x4c56ff,0xdeffff},{0xff8b37,0xf03944,0xffe5ae},{0x825aee,0xdf5daf,0xf7e2ff}},
 {{0x48ffab,0x0076ff,0xf9ff9b},{0xeaa045,0xdf4b59,0xffedc3},{0x9e6bed,0x5abbdd,0xf5ddff}},
 {{0xfd569c,0x47cfff,0xffedf9},{0x5aa8f2,0xa97cef,0xe4f5ff},{0x44d6a3,0x309bc1,0xd8fff0}}
};
struct Painter {
  Frame& f;
  void add(Shape s, Point a, Point b, int width, uint32_t color, int opa) {
    if(f.count==kMaxCommands) { f.overflow=true; return; }
    Command& c=f.commands[f.count++];
    c={s,uint8_t(clamp(float(opa),0,255)),int16_t(lroundf(a.x)),int16_t(lroundf(a.y)),
       int16_t(lroundf(b.x)),int16_t(lroundf(b.y)),int16_t(width),color};
  }
  void line(Point a,Point b,uint32_t color,int width=1,int opa=255) {add(Line,a,b,width,color,opa);}
  void disc(Point p,float radius,uint32_t color,int opa=255) {add(Disc,p,{0,0},int(fmaxf(1,radius)),color,opa);}
  void glow(Point p,float r,uint32_t c,int opa=255) {
    disc(p,r*2.4f,c,opa/9); disc(p,r*1.55f,c,opa/4); disc(p,r,c,opa);
  }
  void ring(Point p,float r,uint32_t c,int opa=255,float rotation=0,float sy=1,int segments=64) {
    Point prev={p.x+r*cosf(rotation),p.y+sy*r*sinf(rotation)};
    for(int i=1;i<=segments;i++) {
      float a=rotation+tau*i/segments;
      Point q={p.x+r*cosf(a),p.y+sy*r*sinf(a)};
      line(prev,q,c,1,opa); prev=q;
    }
  }
};
}
Engine::Engine() { resetParticles(); }
const char* Engine::name() const {
  static const char* names[]={"NUCLEUS","LIQUID","SIGIL","ENTITY","ORGANISM","GRAVITY"};
  return names[mode_];
}
void Engine::resetParticles() {
  for(int i=0;i<kGravityBalls;i++) {
    float a=i*2.39996323f, r=sqrtf((i+.5f)/kGravityBalls)*155;
    float radius=(10+2*(i%4))*settings_.ballSize, speed=65+15*(i%3);
    particles_[i]={r*cosf(a),r*sinf(a),-speed*sinf(a),speed*cosf(a),radius,1/(radius*radius)};
  }
}
void Engine::setMode(int mode) {
  mode=mode<0?0:mode>=kModeCount?kModeCount-1:mode;
  if(mode_==mode) return;
  mode_=mode;energy_=0;touchStrength_=0;
  if(mode_==Gravity) resetParticles();
}
void Engine::setPalette(int palette) { palette_=palette<0?0:palette>2?2:palette; }
void Engine::configure(const Settings& settings) {
  Settings next=settings;
  next.speed=clamp(next.speed,.25f,2);next.scale=clamp(next.scale,.6f,1.2f);
  next.intensity=clamp(next.intensity,.25f,1.5f);next.ballSize=clamp(next.ballSize,.7f,1.6f);
  next.gravity=clamp(next.gravity,.25f,2);next.bounce=clamp(next.bounce,0,.98f);
  next.detail=clamp(next.detail,0,1);next.form=clamp(next.form,0,1);next.motion=clamp(next.motion,0,1);
  const bool resize=fabsf(next.ballSize-settings_.ballSize)>.001f;
  settings_=next;if(resize) resetParticles();
}
void Engine::nextMode(int direction) {
  mode_=(mode_+(direction>=0?1:kModeCount-1))%kModeCount;
  energy_=0;
  touchStrength_=0;
  if(mode_==Gravity) resetParticles();
}
void Engine::nextPalette(int direction) {palette_=(palette_+(direction>=0?1:2))%3;}
void Engine::pulse(float x,float y) {
  if(paused_) return;
  energy_=1;
  pulseX_=clamp(x,0,kSize-1); pulseY_=clamp(y,0,kSize-1);
  if(mode_==Sigil) sigilVelocity_+=pulseX_<233?-7.f:7.f;
  if(mode_==Gravity) for(auto& p:particles_) {
    float dx=p.x-(pulseX_-233), dy=p.y-(pulseY_-233);
    float distance=sqrtf(dx*dx+dy*dy);
    if(distance<.01f) {dx=1;dy=0;distance=1;}
    float kick=(.4f+1.2f*settings_.detail)*(260+420*expf(-distance/125));
    p.vx+=kick*dx/distance; p.vy+=kick*dy/distance;
  }
}
void Engine::step(float seconds,const Input& input) {
  if(paused_) return;
  const float dt=clamp(seconds*settings_.speed,0,.08f);
  input_=input;
  float tiltResponse=mode_==Gravity?20:7;
  tiltX_+=(clamp(input.tiltX,-1,1)-tiltX_)*(1-expf(-dt*tiltResponse));
  tiltY_+=(clamp(input.tiltY,-1,1)-tiltY_)*(1-expf(-dt*tiltResponse));
  touchStrength_+=((input.touching?1.f:0.f)-touchStrength_)*(1-expf(-dt*12));
  if(input.touching) {
    touchX_=clamp(input.touchX,0,kSize-1); touchY_=clamp(input.touchY,0,kSize-1);
  }
  if(mode_==Sigil) {
    if(input.touching) {
      float angle=atan2f(touchY_-233,touchX_-233);
      float error=atan2f(sinf(angle-sigilAngle_),cosf(angle-sigilAngle_));
      sigilVelocity_+=error*dt*22;
    }
    sigilVelocity_*=expf(-dt*(input.touching?4.5f:1.8f));
    sigilAngle_=remainderf(sigilAngle_+sigilVelocity_*dt,tau);
  }
  time_+=dt; energy_=fmaxf(0,energy_-dt*.65f);
  if(mode_!=Gravity) return;
  // At the speed limit a substep travels less than half the smallest radius.
  // This prevents balls from passing through each other after a slow frame.
  int steps=int(ceilf(dt*180)); if(steps<1) steps=1;
  float h=dt/steps;
  const float damping=expf(-h*.22f);
  for(int step=0;step<steps;step++) {
    for(auto& p:particles_) {
      float ax=tiltX_*1300*settings_.gravity, ay=tiltY_*1300*settings_.gravity;
      // A controllable vortex keeps the glass beads moving even on a flat table.
      float swirl=settings_.form*settings_.form*8;
      ax-=swirl*p.y; ay+=swirl*p.x;
      if(input.touching) {
        float dx=p.x-(touchX_-233), dy=p.y-(touchY_-233);
        float distance=sqrtf(dx*dx+dy*dy);
        if(distance<.01f) {dx=1;dy=0;distance=1;}
        float push=3200*fmaxf(0,1-distance/95);
        ax+=push*dx/distance; ay+=push*dy/distance;
      }
      p.vx=(p.vx+ax*h)*damping; p.vy=(p.vy+ay*h)*damping;
      float speed2=p.vx*p.vx+p.vy*p.vy;
      if(speed2>850*850) {float scale=850/sqrtf(speed2);p.vx*=scale;p.vy*=scale;}
      p.x+=p.vx*h; p.y+=p.vy*h;
    }
    // Mass follows area: larger balls shove smaller ones. Iterative separation
    // also supports settled piles without overlapping centers or sticky clumps.
    for(int iteration=0;iteration<6;iteration++) {
      for(int i=0;i<kGravityBalls;i++) for(int j=i+1;j<kGravityBalls;j++) {
        auto& a=particles_[i]; auto& b=particles_[j];
        float dx=b.x-a.x,dy=b.y-a.y,limit=a.radius+b.radius;
        float distance2=dx*dx+dy*dy;
        if(distance2>=limit*limit) continue;
        float distance=sqrtf(distance2);
        float nx=distance>.0001f?dx/distance:1, ny=distance>.0001f?dy/distance:0;
        float inverseMass=a.inverseMass+b.inverseMass;
        float correction=fmaxf(0,limit-distance-.01f)/inverseMass;
        a.x-=nx*correction*a.inverseMass; a.y-=ny*correction*a.inverseMass;
        b.x+=nx*correction*b.inverseMass; b.y+=ny*correction*b.inverseMass;
        float approach=(b.vx-a.vx)*nx+(b.vy-a.vy)*ny;
        if(approach<0) {
          float restitution=approach < -45 ? settings_.bounce : 0;
          float impulse=-(1+restitution)*approach/inverseMass;
          a.vx-=impulse*nx*a.inverseMass; a.vy-=impulse*ny*a.inverseMass;
          b.vx+=impulse*nx*b.inverseMass; b.vy+=impulse*ny*b.inverseMass;
        }
      }
      for(auto& p:particles_) {
        float limit=arenaRadius-p.radius, distance2=p.x*p.x+p.y*p.y;
        if(distance2>limit*limit) {
          float distance=sqrtf(distance2),nx=p.x/distance,ny=p.y/distance;
          p.x=nx*limit;p.y=ny*limit;
          float outward=p.vx*nx+p.vy*ny;
          if(outward>0) {
            float restitution=outward>45?settings_.bounce*.87f:0;
            p.vx-=(1+restitution)*outward*nx;p.vy-=(1+restitution)*outward*ny;
          }
        }
      }
    }
  }
}
bool Engine::healthy() const {
  if(!isfinite(time_)||!isfinite(tiltX_)||!isfinite(tiltY_)) return false;
  for(const auto& p:particles_) if(!isfinite(p.x)||!isfinite(p.y)||!isfinite(p.vx)||!isfinite(p.vy)||p.x*p.x+p.y*p.y>(arenaRadius-p.radius+.1f)*(arenaRadius-p.radius+.1f)) return false;
  return true;
}
void Engine::render(Frame& frame) const {
  frame.count=0; frame.overflow=false; Painter d{frame};
  Ink ink=inks[mode_][palette_];
  if(settings_.accent) {ink.main=settings_.accent;ink.second=mix(settings_.accent,ink.second,.4f);ink.light=mix(settings_.accent,0xffffff,.8f);} const float t=time_, e=energy_;
  Point center={233+tiltX_*14,233+tiltY_*14};
  const float touchX=(touchX_-233)/233, touchY=(touchY_-233)/233;
  const float touch=touchStrength_, pulseAge=(1-e)/.65f;
  const float detail=settings_.detail, form=settings_.form, motion=settings_.motion;
  // Halos use the same bounded, squared radial falloff on the panel and on desktop.
  auto halo=[&](Point p,int core,int radius,uint32_t color,int alpha){
    d.add(Halo,p,{float(core),0},radius,color,alpha);
  };
  auto spark=[&](Point p,float radius,uint32_t c,int a){
    halo(p,0,int(radius*3+3),c,a/2);d.disc(p,radius,c,a);
  };
  if(mode_==Nucleus) {
    // An eclipse with a banked, differentially rotating belt, behind and in front.
    float tilt=.38f+.2f*sinf(t*.31f)+touch*touchX*.88f+tiltX_*.24f;
    float cs=cosf(tilt),sn=sinf(tilt),hole=38+form*57+e*13;
    int lanes=6+int(detail*8);
    for(int i=0;i<80;i++){
      float a=i*2.39996f+t*.019f;
      Point p=polar(center.x,center.y,97+(i*71)%131,a);
      d.disc(p,i%17?1:2,ink.light,int(65+56*sinf(i*7+t*1.8f)));
    }
    halo(center,0,178,ink.main,83);
    for(int pass=0;pass<2;pass++) {
      if(pass){
        halo(center,int(hole)-2,int(hole)+47,ink.second,190);
        d.disc(center,hole+4,ink.light);
        d.disc(center,hole+1,ink.main);
        d.disc(center,hole-2,0x08030e);
        halo(center,0,int(hole),ink.second,24);
      }
      for(int j=lanes-1;j>=0;j--) {
        float u=float(j)/(lanes-1),r=hole+10+(194-hole)*u;
        float spin=t*(1.4f-.92f*u)*(.36f+1.4f*motion)+u*3.6f;
        Point prev{};
        for(int i=0;i<=27;i++){
          float a=pi*(pass+i/27.f),s=sinf(a),x=r*cosf(a);
          float y=r*s*(.16f+motion*.18f+touch*touchY*.17f);
          if(!pass)y-=s*hole*.98f*(1-u);
          y+=s*(7*sinf(3*a+spin+u*5)+e*32);
          Point p={center.x+cs*x+sn*y,center.y+cs*y-sn*x};
          float heat=.5f+.5f*cosf(a*3+spin*2+j*.24f);
          float edge=powf(heat,4);
          uint32_t color=mix(ink.main,ink.second,heat);
          if(i) d.line(prev,p,mix(color,ink.light,edge*.88f),j%4?3:6,int(45+182*heat));
          if(i==1+int(fmodf(spin*11+9*j,25.f))) spark(p,1.4f+2.4f*heat,ink.light,240);
          prev=p;
        }
      }
    }
    if(e>.01f) d.ring(center,hole+pulseAge*130,ink.light,int(245*e),0,1,58);
  } else if(mode_==Liquid) {
    // Fold a continuous field of filaments into a rippling, off-centre funnel.
    int layers=11+int(8*detail);
    int lobes=2+int(4*form);
    halo(center,0,178,ink.second,56);
    for(int j=0;j<layers;j++){
      float u=j/float(layers-1), phase=t*.68f-u*(2+motion*5);
      Point prev{};
      for(int i=0;i<=48;i++){
        float a=tau*i/48, wave=sinf(lobes*a+phase);
        float rad=23+u*166+(10+15*u)*wave+8*sinf(2*a-t*.9f+u*3);
        float angle=a+.42f*sinf(phase+a)+u*.7f;
        Point p=polar(center.x+36*cosf(phase)*(1-u),center.y+24*sinf(phase)*(1-u),rad,angle);
        if(e>.01f || touch>.01f){
          float dx=p.x-(touch>.1f?touchX_:pulseX_),dy=p.y-(touch>.1f?touchY_:pulseY_);
          float length=hypotf(dx,dy), k=touch*.84f*expf(-length/100);
          float ripple=e*.33f*sinf(length*.068f-pulseAge*12)*expf(-fabsf(length-pulseAge*125)/85);
          p.x+=dx*ripple-dy*k;p.y+=dy*ripple+dx*k;
        }
        float hue=.5f+.5f*cosf(a+phase+2*u);
        float shine=.5f+.5f*sinf(lobes*a+phase+u*2.9f);
        float light=shine*shine*shine;
        auto c=mix(mix(ink.main,ink.second,hue),ink.light,light*.83f);
        if(i)d.line(prev,p,c,2+int(5*shine),int(76+170*shine));
        prev=p;
      }
    }
  } else if(mode_==Sigil) {
    // Two interlocking rosettes with a dial of individually illuminated ticks.
    int petals=5+int(detail*7);
    float turn=sigilAngle_+t*.11f;
    halo(center,0,166,ink.second,53);
    d.ring(center,196,ink.main,145,0,1,80);
    d.ring(center,188,ink.light,100,0,1,80);
    for(int i=0;i<72;i++){
      float a=tau*i/72-turn*.25f;
      d.line(polar(center.x,center.y,200,a),polar(center.x,center.y,i%6?205:214,a),ink.light,i%6?1:3,i%6?112:225);
    }
    for(int layer=0;layer<2;layer++){
      float rot=layer?turn:pi/petals-turn*(.2f+motion*.7f);
      for(int i=0;i<petals;i++) {
        float a=rot+tau*i/petals;
        float reach=(layer?131:163)+10*sinf(t+layer*pi)+e*16;
        Point prev{};
        for(int k=0;k<=24;k++) {
          float f=tau*k/24, u=.5f-.5f*cosf(f);
          float theta=a+(.45f+form*1.25f)*pi/petals*sinf(f)+motion*.22f*sinf(2*f+t*.47f);
          Point p=polar(center.x,center.y,26+reach*u,theta);
          auto base=layer?ink.main:ink.second;
          if(k)d.line(prev,p,mix(base,ink.light,u*u*.93f),layer?3:2,int(138+110*u));
          if(k==12)spark(p,3,ink.light,230);
          prev=p;
        }
      }
    }
    d.disc(center,26,0x100b1b);d.ring(center,25,ink.main,230,0,1,40);
    spark(center,6+e*8,ink.light,255);
  } else if(mode_==Entity) {
    float focus=fmaxf(touch,e),x=touch>e?touchX_:pulseX_,y=touch>e?touchY_:pulseY_;
    float gaze=(.55f+motion)*.24f;
    Point iris={center.x+(x-233)*gaze*focus+14*sinf(t*.47f)*(1-focus),
                center.y+(y-233)*gaze*focus+8*sinf(t*.65f)*(1-focus)};
    float phase=fmodf(t+1.8f,5.6f);
    float blink=phase<.28f?fabsf(phase-.14f)/.14f:1;
    if(e>.001f && pulseAge<.24f)blink=fabsf(pulseAge-.12f)/.12f;
    blink=fmaxf(.035f,blink);
    iris.y=233+(iris.y-233)*blink;
    float pupil=34+48*form+6*sinf(t*1.35f)-e*18;
    int fibres=128+int(112*detail);
    for(int i=0;i<fibres;i++){
      float a=tau*i/fibres+t*.043f, u=.5f+.5f*sinf(i*137.5f);
      float w=.5f+.5f*cosf(a*7+t+sin(i*2.f));
      float radius=151+13*sinf(a*5+t*.5f)+10*u;
      auto at=[&](float r,float twist){return Point{iris.x+r*cosf(a+twist),iris.y+blink*r*sinf(a+twist)};};
      auto c=mix(ink.main,ink.second,w);
      Point mid=at(94+26*u,.11f*sinf(t*.67f+3*a));
      d.line(at(pupil,0),mid,c,4,int(128+120*u));
      d.line(mid,at(radius,0),mix(c,0x080838,.37f),3,int(60+180*u));
      d.line(at(pupil-3,0),at(pupil+11+u*34,.022f),mix(c,ink.light,u),2,int(135+110*w));
      if(i%4==0)d.disc(at(radius+6,0),2,ink.main,175);
    }
    d.ring(iris,pupil,ink.light,205,0,blink,56);
    if(blink>.45f){
      Point light={iris.x-pupil*.50f,iris.y-pupil*.55f*blink};
      spark(light,10*blink,ink.light,245);d.disc({light.x+19,light.y-8},4,0xffffff);
    }
  } else if(mode_==Organism) {
    // Phyllotaxis: seeds follow the golden angle and open into a breathing flower.
    int seeds=96+int(144*detail);
    float breathe=.5f+.5f*sinf(t*(.8f+motion));
    halo(center,0,158,ink.main,65);
    for(int i=seeds-1;i>=0;i--) {
      float u=sqrtf((i+.5f)/seeds), a=i*2.399963f+t*.14f;
      float wave=sinf(a*5-u*5+t), r=u*(174+17*wave+e*29+11*breathe);
      float bend=motion*.64f*sinf(u*6-t*.86f)+e*.38f;
      Point p=polar(center.x,center.y,r,a+bend);
      float pull=touch*u*u*.44f;
      p.x+=(touchX_-p.x)*pull;p.y+=(touchY_-p.y)*pull;
      float l=6+u*(13+18*form)+7*breathe;
      Point q=polar(p.x,p.y,l,a+bend+2.43f+.45f*wave);
      float light=.5f+.5f*cosf(a*3+u*4-t*.8f);
      uint32_t c=mix(ink.main,ink.second,.5f+.5f*sinf(a+u*5-t*.65f));
      float radius=(2.4f+4.6f*light+2*form)*(.58f+u*.64f);
      d.line(q,p,c,int(radius+1),80+int(100*light));
      halo(p,0,int(radius*2.3f),c,145);
      d.disc(p,radius,mix(c,ink.light,light*.75f),224);
      d.disc({p.x-1,p.y-2},radius*.38f,ink.light,235);
    }
    spark(center,5+e*7,ink.light,230);
  } else {
    // Draw the trails behind the complete pile, then shade each glass marble.
    for(int i=0;i<kGravityBalls;i++) {
      const auto& p=particles_[i];Point a={233+p.x,233+p.y};
      uint32_t c=mix(ink.main,ink.second,float(i%7)/6);
      for(int j=5;j>=1;j--){
        float lag=motion*j*.043f;
        if(lag>0 && p.vx*p.vx+p.vy*p.vy>2800)
          d.disc({a.x-p.vx*lag,a.y-p.vy*lag},p.radius*(1-j*.12f),c,68-10*j);
      }
      halo(a,int(p.radius),int(p.radius*(1.1f+settings_.intensity)),c,int(123*settings_.intensity));
    }
    if(e>.01f)d.ring({pulseX_,pulseY_},8+pulseAge*245,ink.light,int(215*e),0,1,56);
    for(int i=0;i<kGravityBalls;i++){
      const auto& p=particles_[i];Point a={233+p.x,233+p.y};float r=p.radius;
      auto c=mix(ink.main,ink.second,float(i%7)/6);
      d.disc(a,r,mix(c,ink.light,.38f));
      d.disc(a,r-1,mix(c,0x04081f,.65f));
      halo({a.x+r*.18f,a.y+r*.18f},0,int(r*.8f),c,240);
      d.disc({a.x-r*.34f,a.y-r*.41f},r*.24f,ink.light,240);
      d.disc({a.x+r*.21f,a.y+r*.69f},r*.12f,ink.light,205);
    }
  }
  for(size_t i=0;i<frame.count;i++) {
    auto& c=frame.commands[i];
    c.x1=int16_t(lroundf(233+(c.x1-233)*settings_.scale));
    c.y1=int16_t(lroundf(233+(c.y1-233)*settings_.scale));
    if(c.shape==Line) {
      c.x2=int16_t(lroundf(233+(c.x2-233)*settings_.scale));
      c.y2=int16_t(lroundf(233+(c.y2-233)*settings_.scale));
    } else if (c.shape == Halo) {
      c.x2 = int16_t(lroundf(c.x2 * settings_.scale));
    }
    c.width=int16_t(fmaxf(1,lroundf(c.width*settings_.scale)));
    if (mode_ != Gravity) c.opacity=uint8_t(clamp(c.opacity*settings_.intensity,0,255));
  }

}
}
