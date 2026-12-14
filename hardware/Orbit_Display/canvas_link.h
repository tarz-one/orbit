#pragma once
#include <stdint.h>
#include "canvas_motion.h"
#include "canvas_work.h"

struct CanvasView {
  bool assigned=false, fresh=false, nearby=false, joined=false;
  bool swapped=false, peerLayout=false, peerSwapped=false;
  uint8_t side=0, gap=32, mode=0, channel=0, peer[6]={};
  int8_t rssi=0;
  uint32_t phase=0, sampledAt=0, received=0, launches=0;
  uint32_t layoutId=0;
  orbit_motion::Reading motion{},peerMotion{};
  uint8_t work=0,tuning=50;
  int8_t peerWork=-1,peerTuning=-1;
  uint32_t artRevision=0,artClock=0;
  orbit_canvas::Pulse pulse{};
  orbit_canvas::AlignmentGuide alignment{};
  bool peerAlignment=false,peerGuide=false,peerAligned=false,peerRelay=false,peerHome=false;
  int16_t clockError=0,homeHeading=3000;
  uint32_t alignmentId=0;
  uint8_t screenSide() const { return side ^ uint8_t(swapped); }
};
void canvas_prepare();
void canvas_start();
CanvasView canvas_view();
bool canvas_take_enrollment();
void canvas_tap(uint8_t x=128,uint8_t y=128);
void canvas_swipe(uint8_t from);
void canvas_step_work(int direction);
void canvas_artwork(int work,int tuning,uint32_t revision);
void canvas_motion(orbit_motion::Reading reading);
void canvas_settings(int mode,int gap);
void canvas_layout(uint32_t request,bool swapped);
void canvas_alignment(const orbit_canvas::AlignmentGuide& guide,uint32_t revision);
void canvas_save_heading(int16_t angle);
int16_t canvas_take_heading();
bool canvas_delivery_secret(char (&out)[65]);
void canvas_relay_ready(bool ready);
void canvas_home_ready(bool ready);
bool canvas_verify_home(const char* message,const char* proof);
