#pragma once
#include <stdint.h>
#include <stddef.h>

namespace visual {
constexpr int kSize = 466;
constexpr int kModeCount = 6;
constexpr int kMaxCommands = 1024;
constexpr int kGravityBalls = 20;
enum Mode { Nucleus, Liquid, Sigil, Entity, Organism, Gravity };
enum Shape : uint8_t { Line, Disc, Halo };
struct Command {
  Shape shape;
  uint8_t opacity;
  // For a halo, x2 is the solid ball's radius and width is the outer radius.
  int16_t x1, y1, x2, y2, width;
  uint32_t color;
};
struct Frame {
  Command commands[kMaxCommands];
  size_t count = 0;
  bool overflow = false;
};
struct Input {
  float tiltX = 0, tiltY = 0;
  float touchX = 233, touchY = 233;
  bool touching = false;
};

struct Settings {
  float speed=1, scale=1, intensity=1, ballSize=1, gravity=1, bounce=.78f;
  uint32_t accent=0;
  float detail=.5f,form=.5f,motion=.5f;
};
// Simulation and drawing are independent of LVGL, so later character and clock
// modes can share the same input/controller without changing the display driver.
class Engine {
 public:
  Engine();
  void setMode(int mode);
  void setPalette(int palette);
  void setPaused(bool value) { paused_=value; }
  void configure(const Settings& settings);
  void nextMode(int direction);
  void nextPalette(int direction);
  void togglePause() { paused_ = !paused_; }
  void pulse(float x = 233, float y = 233);
  void step(float seconds, const Input& input);
  void render(Frame& frame) const;
  int mode() const { return mode_; }
  int palette() const { return palette_; }
  bool paused() const { return paused_; }
  const char* name() const;
  bool healthy() const;
 private:
  struct Particle { float x,y,vx,vy,radius,inverseMass; } particles_[kGravityBalls];
  int mode_ = 0, palette_ = 0;
  float time_ = 0, energy_ = 0, tiltX_ = 0, tiltY_ = 0;
  float touchStrength_ = 0, touchX_ = 233, touchY_ = 233;
  float pulseX_ = 233, pulseY_ = 233;
  float sigilAngle_ = 0, sigilVelocity_ = 0;
  Input input_;
  Settings settings_;
  bool paused_ = false;
  void resetParticles();
};
}
