#pragma once
#include <cmath>
#include <cstdint>

namespace orbit_motion {
constexpr float Pi=3.14159265359f, Rad=Pi/180.f;
enum Reference : uint8_t { Unavailable, FlatStart, Tracking, Gravity };
struct Reading {
  int16_t angle=0;  // Tenths of a degree, world right in local screen coordinates.
  uint8_t reference=Unavailable;
  int8_t accelZ=0;  // Sensor Z acceleration in hundredths of g.
  bool valid() const {return reference<=Gravity && angle>=-1800 && angle<=1800 && accelZ>=-100 && accelZ<=100;}
};
static_assert(sizeof(Reading)==4,"Radio motion reading");
struct Vec { float x=0,y=0,z=0; };
inline Vec add(Vec a,Vec b) {return {a.x+b.x,a.y+b.y,a.z+b.z};}
inline Vec scale(Vec v,float s) {return {v.x*s,v.y*s,v.z*s};}
inline Vec cross(Vec a,Vec b) {return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
inline float norm(Vec v) {return std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z);}
inline Vec unit(Vec v) {return scale(v,1.f/norm(v));}
inline float wrap(float a) {return std::remainder(a,2*Pi);}

// Keep world-right as a 3-D vector in the chip's coordinates. Between gravity
// references it rotates opposite the housing, including through compound tilts.
class Orientation {
  // The QMI sits on the back of the display. Its +Z points into the glass
  // coordinate plane. Screen x increases right and screen y increases down.
  static constexpr float outward=-1.f;
  Vec right{0,-outward,0}, bias{}, previousAccel{};
  float angle_=0,levelOffset=0,quietFor=0,levelFor=0;
  uint32_t last=0;
  bool sampled=false,biased=false,level=false,referenced=false;
  Reading reading_{};
  void setAngle(float a) {angle_=wrap(a);right={-std::sin(a),-outward*std::cos(a),0};}
  static float horizon(Vec a) {return std::atan2(-outward*a.y,a.x);}
  void updateReading() {
    reading_.angle=int16_t(std::lround(angle_/Rad*10));
    reading_.reference=level?Gravity:(referenced?Tracking:FlatStart);
  }
public:
  float angle() const {return angle_;}
  Reading reading() const {return reading_;}
  void lost() {sampled=false;level=false;levelFor=quietFor=0;reading_.reference=Unavailable;}
  void align(float rightwardSwipe) {
    if(level) levelOffset=wrap(rightwardSwipe-horizon(previousAccel));
    setAngle(rightwardSwipe);referenced=true;
    if(sampled)updateReading();
  }
  void sample(uint32_t microsNow,Vec accel,Vec rate) {
    const uint32_t us=microsNow-last;last=microsNow;
    const float dt=sampled && us<=180000?float(us)*.000001f:0;
    if(!dt){levelFor=quietFor=0;level=false;}
    const float g=norm(accel);
    const bool gravityValid=g>.89f && g<1.11f;
    Vec corrected=add(rate,scale(bias,-1));
    const bool quiet=dt>0 && gravityValid && norm(corrected)<(biased?.50f:2.f) &&
                     norm(add(accel,scale(previousAccel,-1)))<.015f;
    quietFor=quiet?quietFor+dt:0;
    if(quietFor>.8f) {
      bias=biased?add(bias,scale(corrected,std::fmin(1.f,dt*.5f))):rate;
      biased=true;corrected={};
    }
    if(dt>0 && norm(corrected)>.30f) {
      const Vec rotation=scale(corrected,-dt*Rad);
      const Vec first=cross(rotation,right);
      right=unit(add(right,add(first,scale(cross(rotation,first),.5f))));
    }
    const float projection=std::hypot(right.x,right.y);
    if(projection>.16f)angle_=std::atan2(-right.x,-outward*right.y);
    // A gravity projection becomes ambiguous on a tabletop. Use hysteresis and
    // reject strong linear acceleration before taking the horizon as a reference.
    const float slope=g>.1f?std::hypot(accel.x,accel.y)/g:0;
    if(gravityValid && slope>.78f)levelFor+=dt;else levelFor=0;
    if(slope<.62f)level=false;
    if(levelFor>.22f)level=true;
    if(level && gravityValid) {
      const float measured=wrap(horizon(accel)+levelOffset);
      if(!referenced)setAngle(measured);
      else setAngle(angle_+wrap(measured-angle_)*(-std::expm1(-dt*5.f)));
      referenced=true;
    }
    sampled=true;previousAccel=accel;
    reading_.accelZ=int8_t(std::lround(100*std::fmax(-1.f,std::fmin(1.f,accel.z))));
    updateReading();
  }
};

inline int swipeSide(float dx,float dy,float angle) {
  const float c=std::cos(angle),s=std::sin(angle);
  const float worldX=c*dx+s*dy, worldY=-s*dx+c*dy;
  return std::abs(worldX)>65 && std::abs(worldX)>1.3f*std::abs(worldY)?int(worldX<0):-1;
}
}
