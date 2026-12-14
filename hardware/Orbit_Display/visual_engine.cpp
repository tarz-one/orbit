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
 {{0xff4028,0xffa22c,0xffe4b6},{0x6465ff,0xf84acb,0xe3d8ff},{0x13d7d2,0x2589ff,0xc8fff4}},
 {{0x43cdd5,0xb778ff,0xe8f6ff},{0xee7c45,0xe93885,0xffd8b3},{0x92e7c1,0x1e9bdb,0xeaffed}},
 {{0xd7b46e,0x967bd9,0xfff1cc},{0x38c7e6,0x356be9,0xd4faff},{0xf37d9b,0x984dca,0xffdee7}},
 {{0x36c3c3,0x8684ff,0xd8fff4},{0xff8b37,0xf03944,0xffe5ae},{0x825aee,0xdf5daf,0xf7e2ff}},
 {{0x37c897,0x45a8de,0xc6ffe3},{0xeaa045,0xdf4b59,0xffedc3},{0x9e6bed,0x5abbdd,0xf5ddff}},
 {{0xeda342,0xe85330,0xffe4af},{0x5aa8f2,0xa97cef,0xe4f5ff},{0x44d6a3,0x309bc1,0xd8fff0}}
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
    float kick=260+420*expf(-distance/125);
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
  if(mode_==Nucleus) {
    for(int layer=7;layer>0;layer--) d.disc(center,12+layer*5+e*12,ink.main,7+layer);
    for(int band=0;band<3;band++) {
      Point prev={0,0};
      for(int i=0;i<=72;i++) {
        float a=t*(.27f+band*.08f)+tau*i/72;
        float r=94+band*31+12*sinf(3*a+t*.6f)+e*28;
        float x=r*cosf(a), y=r*sinf(a)*(.5f+.15f*band+touch*touchY*.25f);
        float rot=band*1.04f+t*.08f+touch*touchX*(band+1)*.6f+e*.3f*(band-1);
        Point p={center.x+x*cosf(rot)-y*sinf(rot),center.y+x*sinf(rot)+y*cosf(rot)};
        int opa=int(80+105*(.5f+.5f*sinf(a)));
        if(i) d.line(prev,p,mix(ink.main,ink.second,float(band)/3),1,opa);
        if(i%6==0) d.glow(p,1.7f+(i%3),ink.second,opa+50);
        prev=p;
      }
    }
    d.glow(center,8+2*sinf(t*1.4f)+e*10,ink.light);
    if(e>.01f) {
      float radius=18+pulseAge*145;
      d.ring(center,radius,ink.light,int(230*e*e),0,1,56);
      for(int i=0;i<14;i++) {
        float a=tau*i/14+t*.12f;
        d.line(polar(center.x,center.y,radius*.72f,a),polar(center.x,center.y,radius,a),ink.second,2,int(210*e*e));
      }
    }
  } else if(mode_==Liquid) {
    for(int layer=0;layer<10;layer++) {
      Point prev={0,0};
      for(int i=0;i<=64;i++) {
        float a=tau*i/64, base=43+layer*14;
        float wave=11*sinf(3*a+t*.58f+layer*.24f)+8*sinf(5*a-t*.37f+layer*.1f);
        float ripple=0;
        if(e>.001f) {
          float px=center.x+base*cosf(a),py=center.y+base*sinf(a);
          float distance=hypotf(px-pulseX_,py-pulseY_);
          ripple=e*30*sinf(distance*.085f-pulseAge*15)*expf(-fabsf(distance-pulseAge*175)/95);
        }
        float r=base+wave+ripple;
        Point p={center.x+r*cosf(a)+12*sinf(t*.31f+layer*.35f),center.y+r*sinf(a)*.88f};
        if(touch>.005f) {
          float dx=p.x-touchX_,dy=p.y-touchY_,localDistance=hypotf(dx,dy);
          float swirl=touch*.8f*expf(-localDistance/130)*sinf(t*2.5f-localDistance*.018f);
          p={touchX_+dx*cosf(swirl)-dy*sinf(swirl),touchY_+dx*sinf(swirl)+dy*cosf(swirl)};
        }
        float lit=.5f+.5f*sinf(a*2-t*.35f+layer*.28f);
        uint32_t color=mix(ink.main,ink.second,lit);
        if(i) d.line(prev,p,mix(color,ink.light,lit*.45f),lit>.75f?2:1,int(85+150*lit));
        prev=p;
      }
    }
    if(e>.01f) for(int i=0;i<2;i++) {
      float r=pulseAge*185-i*24;
      if(r>2) d.ring({pulseX_,pulseY_},r,ink.light,int(130*e*e),0,1,48);
    }
  } else if(mode_==Sigil) {
    d.ring(center,178,ink.main,90); d.ring(center,170,ink.main,45);
    d.ring(center,63+4*sinf(t*.5f),ink.second,170);
    for(int i=0;i<48;i++) {
      float a=tau*i/48+t*.035f+sigilAngle_*.3f;
      d.line(polar(center.x,center.y,183,a),polar(center.x,center.y,i%4==0?193:188,a),ink.light,1,i%4==0?190:75);
    }
    for(int layer=0;layer<3;layer++) {
      int n=layer==1?5:3; float r=146-layer*29+e*30;
      float rot=t*(layer%2?-.11f:.075f)+layer*.6f+sigilAngle_*(layer%2?-1:1);
      for(int i=0;i<n;i++) {
        Point a=polar(center.x,center.y,r,rot+tau*i/n);
        Point b=polar(center.x,center.y,r,rot+tau*(i+(layer==1?2:1))/n);
        d.line(a,b,layer==1?ink.second:ink.main,1,210); d.glow(a,2,ink.light,220);
      }
    }
    d.glow(center,3+e*6,ink.light);
    if(e>.01f) for(int i=0;i<8;i++) {
      float a=tau*i/8+sigilAngle_;
      d.line(polar(center.x,center.y,36+e*28,a),polar(center.x,center.y,150+e*30,a),ink.light,2,int(150*e*e));
    }
  } else if(mode_==Entity) {
    float gazeWeight=fmaxf(touch,e);
    float lookX=touch>e?touchX_:pulseX_,lookY=touch>e?touchY_:pulseY_;
    float gazeX=(tiltX_*22+9*sinf(t*.33f))*(1-gazeWeight)+(lookX-233)*.20f*gazeWeight;
    float gazeY=(tiltY_*22+5*cosf(t*.27f))*(1-gazeWeight)+(lookY-233)*.16f*gazeWeight;
    Point iris={233+gazeX,233+gazeY};
    float phase=fmodf(t,6.7f), blink=1;
    if(phase<.24f) blink=fabsf(phase-.12f)/.12f;
    if(e>.01f && pulseAge<.22f) blink=fabsf(pulseAge-.11f)/.11f;
    blink=fmaxf(.025f,blink);
    for(int i=0;i<112;i++) {
      float a=tau*i/112+t*.025f;
      float outer=102+8*sinf(a*7+t*.3f)+e*18;
      float inner=38+3*sinf(a*5+t)-e*22;
      Point p={iris.x+inner*cosf(a),iris.y+inner*sinf(a)*blink};
      Point q={iris.x+outer*cosf(a),iris.y+outer*sinf(a)*blink};
      d.line(p,q,mix(ink.main,ink.second,.5f+.5f*sinf(i*1.8f)),i%3?1:2,130+i%100);
    }
    d.ring(iris,107+e*18,ink.main,int(130+e*110),0,blink);
    // The pupil is opaque black: the AMOLED's unlit pixels do the work.
    if(blink>.5f) {
      d.disc(iris,35-e*22,0x000000);
      d.glow({iris.x-24,iris.y-31*blink},4,ink.light,200);
      d.disc({iris.x+18,iris.y+27*blink},2,ink.light,100);
    }
    for(int side=-1;side<=1;side+=2) {
      Point prev={0,0};
      for(int i=0;i<=40;i++) {
        float x=-175+i*8.75f;
        Point p={233+x,233+side*78*sinf(pi*i/40)*blink};
        if(i) d.line(prev,p,ink.second,1,95); prev=p;
      }
    }
  } else if(mode_==Organism) {
    for(int arm=0;arm<9;arm++) {
      float base=tau*arm/9+t*.025f; Point prev=center;
      for(int i=1;i<=16;i++) {
        float r=i*10.4f*(1+e*.12f), a=base+.16f*sinf(i*.36f-t*.55f)+e*.22f*sinf(i*.3f);
        Point p=polar(center.x,center.y,r,a);
        float bend=touch*.22f*(i/16.f)*(i/16.f);
        p.x+=(touchX_-p.x)*bend;p.y+=(touchY_-p.y)*bend;
        d.line(prev,p,mix(mix(ink.main,ink.second,float(i)/18),ink.light,e*.35f),i<6?2:1,240-i*6);
        if(i%2==0) for(int side=-1;side<=1;side+=2) {
          Point q=polar(p.x,p.y,(15+i*.9f)*(1+e*.8f),a+side*(.7f+.2f*sinf(t*.4f+i)+e*.4f));
          d.line(p,q,ink.second,1,140); d.glow(q,1.7f,ink.main,180);
        }
        if(i==16) d.glow(p,2.5f+e*5,ink.light,220);
        prev=p;
      }
    }
    d.glow(center,7+2*sinf(t*1.3f)+e*8,ink.light);
  } else {
    const float glow = (settings_.intensity - .25f) / 1.25f;
    // Put all halos behind the balls, including their neighbours in a pile.
    if (glow > 0) {
      for (int i = 0; i < kGravityBalls; ++i) {
        const auto& ball = particles_[i];
        const float spread = 2 + glow * (7 + .45f * ball.radius);
        const uint32_t color = mix(ink.main, ink.second, float(i % 11) / 10);
        d.add(Halo, {233 + ball.x, 233 + ball.y}, {floorf(ball.radius), 0},
              int(lroundf(ball.radius + spread)), color, int(lroundf(210 * glow)));
      }
    }
    if(e>.01f) {
      d.ring({pulseX_,pulseY_},8+pulseAge*245,ink.light,int(200*e*e),0,1,64);
    }
    if(touch>.05f) d.ring({touchX_,touchY_},28+4*sinf(t*6),ink.second,int(95*touch),0,1,32);
    for(int i=0;i<kGravityBalls;i++) {
      const auto& p=particles_[i]; Point a={233+p.x,233+p.y};
      Point b={a.x-p.vx*.035f,a.y-p.vy*.035f};
      uint32_t c=mix(ink.main,ink.second,float(i%11)/10);
      if(p.vx*p.vx+p.vy*p.vy>70*70) d.line(b,a,c,3,60);
      d.disc(a,p.radius,mix(c,0x000000,.35f));
      d.disc({a.x-p.radius*.16f,a.y-p.radius*.20f},p.radius*.79f,c,235);
      d.disc({a.x-p.radius*.29f,a.y-p.radius*.32f},p.radius*.40f,mix(c,ink.light,.55f),190);
      d.disc({a.x-p.radius*.34f,a.y-p.radius*.38f},p.radius*.14f,ink.light,245);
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
