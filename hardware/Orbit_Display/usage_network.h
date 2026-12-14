#pragma once
#include <stdint.h>
#include <stddef.h>
#include "display_alert.h"
#include "alert_timing.h"

// The Wi-Fi bridge and USB diagnostics report the same firmware revision.
#define ORBIT_FIRMWARE_VERSION "12"

struct UsageReading {
  int remaining=-1;
  int resetIn=-1;
  int age=-1;
  char window[20]={};
  char reset[48]="Not connected";
};
struct OrbitControls {
  int mode=1,palette=0;
  int gifScale=100,gifSpeed=100;
  bool paused=false,solo=false;
  float speed=1,scale=1,intensity=1,ballSize=1,gravity=1,bounce=.78f;
  float detail=.5f,form=.5f,motion=.5f;
  uint32_t accent=0,revision=0,pulse=0;
  char asset[33]={},assetHash[65]={};
  uint32_t assetBytes=0;
};
struct OrbitGif {
  uint8_t* data=nullptr;
  uint32_t bytes=0;
  uint16_t width=0,height=0,frames=0,fps=12;
  char id[33]={};
};
struct UsageSnapshot {
  OrbitControls controls;
  DisplayAlert alert;
  UsageReading readings[2];
  uint32_t receivedMillis=0;
  bool setup=false;
  bool connected=false;
  char message[56]="Connecting...";
  char setupName[32]={};
  char setupPassword[24]={};
};
void usage_network_prepare();
void usage_network_begin();
void usage_network_loop();
bool usage_network_read(UsageSnapshot& snapshot);
void usage_network_request_setup();
void orbit_open_setup();
bool orbit_setup_active();
bool orbit_usb_submit(const char* digest,char* source,size_t size);

bool usage_network_take_gif(OrbitGif& gif);
void usage_network_ack(uint32_t revision, const char* asset);
void usage_network_present(int face,uint32_t revision,const char* asset);
void usage_network_presentation(char (&text)[96]);
void usage_network_alert_shown(uint32_t id);
void usage_network_alert_finished(uint32_t id, AlertFrameTiming timing);

// The network task hands over one complete RGB565LE frame at a time.
// Only the display task frees a frame once it has been accepted.
constexpr unsigned orbitStreamBytes = 192u * 192u * 2u;
bool orbit_take_frame(uint8_t*& pixels);

// Only an active sketch on the paired computer receives display gestures.
void orbit_sketch_input(int x,int y,bool down,int tiltX,int tiltY,uint16_t taps);
