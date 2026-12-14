#include "visual_app.h"
#include "usage_network.h"
#include "standalone.h"
#include "visual_engine.h"
#include "gif_scaling.h"
#include "alert_wash.h"
#include "canvas_art.h"
#include "canvas_link.h"
#include "visual_raster.h"
#include "lcd_bsp.h"
#include "lvgl.h"
#include "driver/i2c.h"
#include "esp_heap_caps.h"
#include <Arduino.h>
#include <math.h>
#include <new>
#include <atomic>
#include <stdio.h>

extern "C" const lv_font_t usage_font_18;
extern "C" const lv_font_t usage_font_48;
namespace {
lv_obj_t *screen,*rings[2],*names[2],*values[2],*resets[2],*caption,*setupLabel,*modeTitle,*canvasHint;
lv_obj_t *alertLayer,*alertTitle,*alertDetail;
orbit_wash::Wash<LV_COLOR_16_SWAP!=0> wash;
// The Usage rings and glyphs are expensive to rasterize. Capture their clean
// pixels before painting the wash. Moving faces continue to render normally.
struct UsageBackdrop {
  orbit_wash::CachedRow* rows=nullptr;
  bool enabled=false, ready=false;
  int capturedRows=0;
  void prepare(bool wanted) {
    if(wanted!=enabled) {
      enabled=wanted;
      ready=false;
      if(wanted) rows=static_cast<orbit_wash::CachedRow*>(heap_caps_malloc(visual::kSize*sizeof(*rows),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
      else {heap_caps_free(rows);rows=nullptr;}
    }
    capturedRows=0;
  }
} backdrop;
AlertFrameTiming finishedTiming = {};
uint32_t closingAlert = 0;
int lastLabelAlpha = -1;
DisplayAlert activeAlert;
uint32_t alertSince = 0, lastAlert = 0;
bool alertPainted = false;
UsageSnapshot current;
visual::Engine engine;
visual::Frame* frame=nullptr;
visual::Input input;
orbit_motion::Orientation orientation;
OrbitGif gif;
uint8_t* livePixels = nullptr;
uint16_t liveTaps = 0;
uint8_t* localPixels=nullptr;
bool installing=false, awaitingApproval=false, confirmingTouch=false;
lv_obj_t* installLabel=nullptr;
uint32_t liveAt = 0;
int16_t gifAxis[visual::kSize];
int mappedGifScale = 0;
uint32_t activeRevision=0,lastPulse=0,lastFrame=0,lastMotionSample=0,lastImuTry=0,modeSince=0;
uint64_t gifElapsed100=0;
uint32_t gifFrameNumber() {return gif.frames?uint32_t((gifElapsed100*gif.fps/100000)%gif.frames):0;}
uint32_t pressSince=0;
int activeMode=1;
bool showingCanvas=false;
bool held=true,pressEntering=true,imuReady=false;
std::atomic<uint32_t> touchCount{0};
bool aligning=false,alignedHint=false;
uint32_t alignedAt=0;
uint8_t imuAddress=0x6b,imuFailures=0;
lv_point_t pressPoint={0,0};
float maxTravel=0;
constexpr uint32_t colors[]={0x62acff,0xf1a369};
lv_obj_t* text(const char* value,int y,const lv_font_t* font,uint32_t color) {
  lv_obj_t* label=lv_label_create(screen);lv_label_set_text(label,value);
  lv_obj_set_style_text_font(label,font,0);lv_obj_set_style_text_color(label,lv_color_hex(color),0);
  lv_obj_set_style_text_align(label,LV_TEXT_ALIGN_CENTER,0);
  lv_obj_set_width(label,320);lv_obj_align(label,LV_ALIGN_TOP_MID,0,y);
  lv_obj_clear_flag(label,LV_OBJ_FLAG_CLICKABLE);return label;
}
void show(lv_obj_t* object,bool visible) {
  if (lv_obj_has_flag(object,LV_OBJ_FLAG_HIDDEN)==!visible) return;
  backdrop.ready=false;
  if(visible)lv_obj_clear_flag(object,LV_OBJ_FLAG_HIDDEN);else lv_obj_add_flag(object,LV_OBJ_FLAG_HIDDEN);
}
void setText(lv_obj_t* label,const char* value) {
  if(strcmp(lv_label_get_text(label),value)) {backdrop.ready=false;lv_label_set_text(label,value);}
}
esp_err_t readRegister(uint8_t reg,uint8_t* out,size_t count) {
  return i2c_master_write_read_device(I2C_NUM_0,imuAddress,&reg,1,out,count,pdMS_TO_TICKS(10));
}
bool writeRegister(uint8_t reg,uint8_t value) {
  uint8_t bytes[]={reg,value};
  return i2c_master_write_to_device(I2C_NUM_0,imuAddress,bytes,2,pdMS_TO_TICKS(10))==ESP_OK;
}
bool initMotion() {
  // Waveshare QMI8658 configuration, +/-4 g and +/-512 degrees per second.
  // Reuse the touch driver's I2C bus. All accesses run on the LVGL task.
  const uint8_t addresses[]={0x6b,0x6a};
  for(uint8_t address : addresses) {
    imuAddress=address; uint8_t id=0;
    if(readRegister(0,&id,1)!=ESP_OK || id!=0x05) continue;
    if(writeRegister(8,0) && writeRegister(2,0x60) && writeRegister(3,0x16) && writeRegister(4,0x56)
        && writeRegister(6,0) && writeRegister(9,0xc0) && writeRegister(8,3)) {
      imuFailures=0; return true;
    }
  }
  return false;
}
void sampleMotion(uint32_t now) {
  if(!imuReady) {
    input.tiltX=0; input.tiltY=0;
    if(uint32_t(now-lastImuTry)>5000) {lastImuTry=now; imuReady=initMotion();}
    return;
  }
  uint8_t raw[12]={};
  if(readRegister(53,raw,sizeof(raw))!=ESP_OK) {
    if(++imuFailures>=3) {imuReady=false;lastImuTry=now;orientation.lost();canvas_motion(orientation.reading());}
    return;
  }
  imuFailures=0;
  auto axis=[&](int n){return int16_t(uint16_t(raw[n])|(uint16_t(raw[n+1])<<8));};
  orbit_motion::Vec accel{axis(0)/8192.f,axis(2)/8192.f,axis(4)/8192.f};
  orbit_motion::Vec gyro{axis(6)/64.f,axis(8)/64.f,axis(10)/64.f};
  orientation.sample(micros(),accel,gyro);canvas_motion(orientation.reading());
  input.tiltX=-accel.y;input.tiltY=accel.x;
}

void announce() {
  const char* name=activeMode==0?"USAGE":activeMode==7?"GIF":engine.name();
  lv_label_set_text(modeTitle,name);modeSince=lv_tick_get();
}
void render(lv_event_t* event) {
  if(current.setup || installing)return;
  lv_draw_ctx_t* ctx=lv_event_get_draw_ctx(event);
  const lv_area_t& area=*ctx->buf_area;const lv_area_t& clip=*ctx->clip_area;
  auto* raster=livePixels?livePixels:localPixels;
  if(!raster && (showingCanvas||(activeMode>=1&&activeMode<=6))&&frame) {
    visual::Surface surface{(uint16_t*)ctx->buf,area.x1,area.y1,area.x2-area.x1+1,area.y2-area.y1+1,clip.x1,clip.y1,clip.x2,clip.y2,LV_COLOR_16_SWAP!=0};
    visual::rasterize(*frame,surface);
  } else if(raster || (activeMode==7 && gif.data && !strcmp(gif.id,current.controls.asset))) {
    const uint8_t* pixels = raster ? raster : gif.data+12+gifFrameNumber()*gif.width*gif.height*2;
    const int scale = raster ? 100 : current.controls.gifScale;
    if (mappedGifScale != scale) {
      mappedGifScale = scale;
      orbit_gif::mapAxis(gifAxis, visual::kSize, orbit_gif::sourceSize, mappedGifScale);
    }
    const int left = std::max<int>(clip.x1, 0);
    const int right = std::min<int>(clip.x2, visual::kSize - 1);
    if (left > right) return;
    const int stride = area.x2 - area.x1 + 1;
    for (int y = std::max<int>(clip.y1, 0); y <= std::min<int>(clip.y2, visual::kSize - 1); ++y) {
      auto* row = static_cast<uint16_t*>(ctx->buf) + (y - area.y1) * stride + left - area.x1;
      orbit_gif::drawRow<LV_COLOR_16_SWAP != 0>(row, right - left + 1, gifAxis + left, gifAxis[y], pixels);
    }
  }
}
void touch(lv_event_t* event) {
  auto code=lv_event_get_code(event);lv_indev_t* dev=lv_indev_get_act();if(!dev)return;
  lv_point_t point;lv_indev_get_point(dev,&point);
  if(code==LV_EVENT_PRESSED){++touchCount;confirmingTouch=installing;}
  if(confirmingTouch) {
    if(code==LV_EVENT_RELEASED && awaitingApproval && point.x>95 && point.x<371 && point.y>140 && point.y<330)
      standalone::approve();
    return;
  }
  if(code==LV_EVENT_PRESSED && (livePixels || localPixels) && !current.setup) ++liveTaps;
  if(code==LV_EVENT_PRESSED){pressSince=millis();pressPoint=point;maxTravel=0;held=false;aligning=false;pressEntering=!current.setup;input.touching=!current.setup;}
  if(code==LV_EVENT_PRESSED||code==LV_EVENT_PRESSING) {
    input.touchX=point.x;input.touchY=point.y;
    maxTravel=fmaxf(maxTravel,hypotf(point.x-pressPoint.x,point.y-pressPoint.y));
    if(!held && localPixels && !livePixels && !current.setup && maxTravel<20 && uint32_t(millis()-pressSince)>=3000){
      held=true;input.touching=false;standalone::leave();
    }
    if(showingCanvas && !held && maxTravel<20 && uint32_t(millis()-pressSince)>=900)aligning=true;
    if(!held&&maxTravel<20&&uint32_t(millis()-pressSince)>=(pressEntering?6000u:3000u)) {
      held=true;aligning=false;input.touching=false;usage_network_request_setup();
    }
  }
  if(code==LV_EVENT_RELEASED||code==LV_EVENT_PRESS_LOST) {
    input.touching=false;
    const bool alignGesture=aligning;aligning=false;
    if(code==LV_EVENT_PRESS_LOST||held||current.setup||livePixels||localPixels)return;
    uint32_t elapsed=millis()-pressSince;int dx=point.x-pressPoint.x,dy=point.y-pressPoint.y;
    const bool sideways=elapsed<1000&&abs(dx)>65&&abs(dx)>abs(dy)*1.3f;
    if(showingCanvas) {
      const auto view=canvas_view();
      const float trim=view.alignment.correction.trimAngle(view.side);
      if(alignGesture && std::hypot(float(dx),float(dy))>65 && imuReady) {
        orientation.align(std::atan2(float(dy),float(dx))-trim);canvas_motion(orientation.reading());
        canvas_save_heading(orientation.reading().angle);
        alignedHint=true;alignedAt=millis();
      } else if(elapsed<1000 && !view.alignment.visible) {
        const float angle=orientation.angle()+trim,c=std::cos(angle),s=std::sin(angle);
        const float along=c*dx+s*dy,across=-s*dx+c*dy;
        int from=orbit_motion::swipeSide(dx,dy,angle);
        if(from>=0)canvas_swipe(from);
        else if(std::abs(across)>65 && std::abs(across)>1.3f*std::abs(along))canvas_step_work(across<0?1:-1);
        else if(elapsed<600&&maxTravel<24){
          float x=point.x-232.5f,y=point.y-232.5f;
          canvas_tap(orbit_canvas::touchByte(232.5f+c*x+s*y),orbit_canvas::touchByte(232.5f-s*x+c*y));
        }
      }
      return;
    }
    if(sideways) {
      activeMode=(activeMode+(dx<0?1:7))%8;
      if(activeMode==0||(activeMode==7&&!gif.data))activeMode=dx<0?1:(gif.data?7:6);
      if(activeMode>=1&&activeMode<=6)engine.setMode(activeMode-1);
      announce();usage_network_ack(0,gif.id);
    } else if(elapsed<1000&&abs(dy)>65&&abs(dy)>abs(dx)*1.3f&&activeMode>=1&&activeMode<=6) {
      engine.nextPalette(dy<0?1:-1);usage_network_ack(0,gif.id);
    } else if(elapsed<500&&maxTravel<20&&activeMode>=1&&activeMode<=6)engine.pulse(point.x,point.y);
  }
}
void updateUsage() {
  uint32_t elapsed=current.receivedMillis?uint32_t(millis()-current.receivedMillis)/1000:0;
  bool lastKnown=!current.connected||elapsed>45;
  for(int i=0;i<2;i++) {
    const auto& reading=current.readings[i];
    bool expired=reading.resetIn>=0&&elapsed>=uint32_t(reading.resetIn);
    bool valid=reading.remaining>=0&&!expired;
    bool stale=lastKnown||(reading.age>=0&&uint32_t(reading.age)+elapsed>300);
    if(valid&&stale)lastKnown=true;
    char label[40];snprintf(label,sizeof(label),"%s%s%s",i==0?"CODEX":"CLAUDE",reading.window[0]?"  /  ":"",reading.window);
    setText(names[i],label);
    char percent[12];if(valid)snprintf(percent,sizeof(percent),"%d%%",reading.remaining);else snprintf(percent,sizeof(percent),"--");
    setText(values[i],percent);
    setText(resets[i],expired?"Waiting for new reading":reading.reset);
    if(lv_arc_get_value(rings[i])!=(valid?reading.remaining:0)) {
      backdrop.ready=false;
      lv_arc_set_value(rings[i],valid?reading.remaining:0);
    }
    if(lv_obj_get_style_arc_opa(rings[i],LV_PART_INDICATOR)!=(stale?100:255)) {
      backdrop.ready=false;
      lv_obj_set_style_arc_opa(rings[i],stale?100:255,LV_PART_INDICATOR);
    }
  }
  show(caption,!activeAlert.id && (lastKnown||!current.receivedMillis));
  setText(caption,!current.receivedMillis?current.message:lastKnown?"LAST KNOWN / HOLD FOR WI-FI":"");
}
void drawWash(lv_event_t* event) {
  auto* ctx=lv_event_get_draw_ctx(event);
  const auto& buf=*ctx->buf_area;
  const auto& clip=*ctx->clip_area;
  auto* pixels=reinterpret_cast<uint16_t*>(ctx->buf);
  const int stride=buf.x2-buf.x1+1;
  if(backdrop.ready) {
    for(int y=clip.y1;y<=clip.y2;++y) {
      auto* row=pixels+(y-buf.y1)*stride+(clip.x1-buf.x1);
      wash.paintCached(row,backdrop.rows[y],y,clip.x1,clip.x2);
    }
    return;
  }
  if(backdrop.rows && clip.x1==0 && clip.x2==visual::kSize-1 && clip.y1==backdrop.capturedRows) {
    for(int y=clip.y1;y<=clip.y2;++y)
      wash.capture(backdrop.rows[y],pixels+(y-buf.y1)*stride,y);
    backdrop.capturedRows=clip.y2+1;
  }
  wash.paint(pixels,buf.x1,buf.y1,stride,clip.x1,clip.y1,clip.x2,clip.y2);
}
void washCover(lv_event_t* event) {
  if(backdrop.ready) static_cast<lv_cover_check_info_t*>(lv_event_get_param(event))->res=LV_COVER_RES_COVER;
}
void buildAlertLayer() {
  alertLayer = lv_obj_create(screen);
  lv_obj_remove_style_all(alertLayer);
  static_assert(visual::kSize==orbit_wash::Width,"Alert geometry must match this display");
  lv_obj_set_size(alertLayer, visual::kSize,visual::kSize);
  lv_obj_center(alertLayer);
  lv_obj_clear_flag(alertLayer, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(alertLayer,drawWash,LV_EVENT_DRAW_MAIN,nullptr);
  lv_obj_add_event_cb(alertLayer,washCover,LV_EVENT_COVER_CHECK,nullptr);
  alertTitle = lv_label_create(alertLayer);
  alertDetail = lv_label_create(alertLayer);
  for (auto label : {alertTitle, alertDetail}) {
    lv_obj_clear_flag(label, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
  }
  lv_obj_set_style_text_font(alertTitle, &lv_font_montserrat_14, 0);
  lv_obj_set_style_text_letter_space(alertTitle, 2, 0);
  lv_obj_set_style_text_font(alertDetail, &usage_font_18, 0);
  lv_obj_align(alertTitle, LV_ALIGN_TOP_MID, 0, 368);
  lv_obj_align(alertDetail, LV_ALIGN_TOP_MID, 0, 390);
  show(alertLayer, false);
}

bool updateAlert(uint32_t now) {
  if (activeAlert.id && (current.setup || uint32_t(now-alertSince) >= alertDuration(activeAlert.kind))) {
    lastAlert = activeAlert.id;
    closingAlert = lastAlert;
    finishedTiming = lcd_finish_alert_timing();
    activeAlert = {};
    show(alertLayer, false);
    if (!current.setup && !showingCanvas && activeMode==0) updateUsage();
  }
  if (current.setup) return false;
  if (!activeAlert.id && current.alert.id && current.alert.id != lastAlert) {
    activeAlert = current.alert;
    alertSince = now;
    alertPainted = false;
    const bool done = activeAlert.kind == AlertKind::Complete;
    const bool approval = activeAlert.kind == AlertKind::Approval;
    wash.begin(activeAlert.kind);
    lastLabelAlpha=-1;
    if(!showingCanvas && activeMode==0) show(caption,false);
    lv_label_set_text(alertTitle, activeAlert.source == AlertSource::Codex ? "CODEX" : "CLAUDE");
    lv_label_set_text(alertDetail, done ? "Task complete" : approval ? "Approval needed" : "Needs your input");
    show(alertLayer, true);
    lcd_start_alert_timing();
  }
  if (!activeAlert.id) return false;
  const auto light = alertLight(activeAlert.kind, uint32_t(now-alertSince));
  wash.setLevel(light.wash);
  lv_obj_invalidate(alertLayer);
  if(light.label!=lastLabelAlpha) {
    lv_obj_set_style_text_opa(alertTitle, light.label*4/5, 0);
    lv_obj_set_style_text_opa(alertDetail, light.label, 0);
    lastLabelAlpha=light.label;
  }
  return !alertPainted && light.label >= 150;
}
void tick(lv_timer_t* timer) {
  static struct {uint32_t fence,revision;int face;char asset[33];bool waiting;} presented{};
  auto confirmFrame=[&]{
    if(presented.waiting && int32_t(lcd_completed_frame_count()-presented.fence)>=0){
      usage_network_present(presented.face,presented.revision,presented.asset);
      presented.waiting=false;
    }
  };
  confirmFrame();
  uint32_t now=lv_tick_get();uint32_t elapsed=now-lastFrame;float dt=elapsed*.001f;lastFrame=now;
  if(activeMode==7&&!current.controls.paused)gifElapsed100+=uint64_t(elapsed)*current.controls.gifSpeed;
  UsageSnapshot incoming;
  const bool newSnapshot=usage_network_read(incoming);
  if(newSnapshot)current=incoming;
  uint8_t* nextPixels = nullptr;
  bool newVideo = orbit_take_frame(nextPixels);
  if (newVideo) {
    heap_caps_free(livePixels);
    livePixels = nextPixels;
    liveAt = now;
  }
  // A normal control reply, lost stream or entry into Wi-Fi setup restores
  // the previous face. Streaming never replaces the stored loop or scene.
  if (livePixels && (current.setup || (newSnapshot && !newVideo) || uint32_t(now-liveAt)>1250)) {
    heap_caps_free(livePixels);
    livePixels = nullptr;
  }
  OrbitGif loaded;
  const bool newGif=usage_network_take_gif(loaded);
  if(newGif){if(gif.data)heap_caps_free(gif.data);gif=loaded;gifElapsed100=0;usage_network_ack(activeRevision,gif.id);}
  // Only the render task owns this buffer. Release the previous clip before
  // receiving its replacement; two six-second clips exceed the board's PSRAM.
  if(gif.data&&current.controls.mode==7&&strcmp(gif.id,current.controls.asset)) {
    heap_caps_free(gif.data);gif=OrbitGif{};usage_network_ack(activeRevision,"");
  }
  const bool revised=current.controls.revision!=activeRevision;
  if(revised) {
    const auto& c=current.controls;
    const bool modeChanged = activeMode != c.mode;
    activeRevision=c.revision;activeMode=c.mode==0?1:c.mode;
    if(activeMode>=1&&activeMode<=6)engine.setMode(activeMode-1);
    engine.setPalette(c.palette);engine.setPaused(c.paused);
    visual::Settings settings{c.speed,c.scale,c.intensity,c.ballSize,c.gravity,c.bounce,c.accent,c.detail,c.form,c.motion};engine.configure(settings);
    if(c.pulse!=lastPulse){lastPulse=c.pulse;engine.pulse();}
    if (modeChanged) announce();
    usage_network_ack(activeRevision,gif.id);
  }
  const auto canvas=canvas_view();
  const int16_t resumeHeading=canvas_take_heading();
  if(std::abs(int(resumeHeading))<=1800){
    orientation.align(resumeHeading*.001745329252f);canvas_motion(orientation.reading());
  }
  char approval[7];
  // Rendering the default scene can starve the lower-priority JS worker.
  // Keep the overlay up through the first frame, including on boot.
  awaitingApproval=!current.setup && standalone::prompt(approval);
  const bool starting=!current.setup && standalone::starting();
  if(starting)awaitingApproval=false;
  installing=awaitingApproval || starting;
  uint8_t* fresh=nullptr;
  const bool newLocal=standalone::take(fresh);
  if(newLocal){heap_caps_free(localPixels);localPixels=fresh;}
  if(localPixels && !standalone::playing()){heap_caps_free(localPixels);localPixels=nullptr;}
  showingCanvas=!livePixels && !localPixels && !installing && canvas.assigned && (canvas.alignment.visible||(canvas.mode&&!current.controls.solo)) && !current.setup;
  if((livePixels || localPixels || canvas.assigned || (activeMode>=1 && activeMode<=6)) && uint32_t(now-lastMotionSample)>=20) {
    sampleMotion(now);lastMotionSample=now;
  }
  if(localPixels && !installing && !current.setup)
    standalone::input(input.touchX,input.touchY,input.tiltX,input.tiltY,input.touching && !livePixels,liveTaps);
  const int face=installing?13:livePixels?11:localPixels?12:showingCanvas?8:activeMode;
  show(setupLabel,current.setup);
  show(installLabel,installing);
  for(int i=0;i<2;i++)for(auto object:{rings[i],names[i],values[i],resets[i]})show(object,!current.setup&&face==0);
  show(modeTitle,!livePixels&&!localPixels&&!installing&&!showingCanvas&&!current.setup&&activeMode!=0&&uint32_t(now-modeSince)<1800);
  if(alignedHint && uint32_t(millis()-alignedAt)>=1400)alignedHint=false;
  show(canvasHint,showingCanvas && (aligning||alignedHint));
  if(showingCanvas && (aligning||alignedHint))setText(canvasHint,aligning?"Swipe to your right":"Aligned");
  static int lastMode=-1;
  static bool lastSetup=false;
  static uint32_t usageAt=0, lastGifFrame=UINT32_MAX;
  const bool sceneChanged=lastMode!=face||lastSetup!=current.setup;
  lastMode=face;lastSetup=current.setup;
  bool redrawScene=sceneChanged;
  if(current.setup||face!=0) show(caption,face==7&&!current.setup&&(!gif.data||strcmp(gif.id,current.controls.asset)));
  if(current.setup) {
    char message[250];snprintf(message,sizeof(message),"WI-FI SETUP\n\nJoin %s\n\nPassword\n%s\n\nOpen 192.168.4.1\n\nHold 3 seconds to return",current.setupName,current.setupPassword);
    setText(setupLabel,message);
  } else if(starting) {
    setText(installLabel,"\n\nSTARTING SKETCH...");
  } else if(awaitingApproval) {
    char message[160];
    snprintf(message,sizeof(message),"INSTALL SKETCH?\n\n%s\n\nTap center if this matches\nOrbit on your computer.",approval);
    setText(installLabel,message);
  } else if(livePixels) {
    orbit_sketch_input(int(input.touchX),int(input.touchY),input.touching,
                       int(input.tiltX*100),int(input.tiltY*100),liveTaps);
    redrawScene |= newVideo;
  } else if(localPixels) {
    redrawScene |= newLocal;
  } else if(showingCanvas) {
    const uint32_t since=millis()-canvas.sampledAt;
    const uint32_t phase=(canvas.phase+since%orbit_canvas::Period)%orbit_canvas::Period;
    auto pulse=canvas.pulse;pulse.age=std::min<uint32_t>(orbit_canvas::PulseLife,pulse.age+std::min<uint32_t>(since,orbit_canvas::PulseLife));
    const auto& guide=canvas.alignment;
    const float angle=orientation.angle()+guide.correction.trimAngle(canvas.side);
    if(frame){
      if(guide.visible)orbit_canvas::drawAlignment(*frame,canvas.screenSide(),guide.gap,angle,guide.correction.shift);
      else orbit_canvas::drawArt(*frame,canvas.screenSide(),canvas.gap,canvas.joined,phase,angle,
                                 canvas.work,canvas.tuning,canvas.artClock+since%orbit_canvas::ArtPeriod,pulse,guide.correction.shift);
    }
    redrawScene=true;
  } else if(activeMode==0) {
    if(newSnapshot||sceneChanged||uint32_t(now-usageAt)>=1000) { updateUsage();usageAt=now; }
  }
  else if(activeMode>=1&&activeMode<=6) {
    engine.step(dt,input);if(frame)engine.render(*frame);
    redrawScene=true;
  } else if(activeMode==7&&(!gif.data||strcmp(gif.id,current.controls.asset))) {
    setText(caption,!strncmp(current.message,"Receiving GIF",13)?current.message:"Receiving your GIF...");
    if(revised)redrawScene=true;
  } else if(activeMode==7) {
    const uint32_t gifFrame=gifFrameNumber();
    redrawScene|=newGif||revised||gifFrame!=lastGifFrame;
    lastGifFrame=gifFrame;
  }
  const bool acknowledgeAlert = updateAlert(now);
  backdrop.prepare(activeAlert.id && face==0 && !current.setup);
  redrawScene|=revised||newGif;
  if(redrawScene)lv_obj_invalidate(screen);
  const auto before=lcd_submitted_frame_count();
  lv_refr_now(lv_disp_get_default());
  const auto submitted=lcd_submitted_frame_count();
  confirmFrame();
  if(redrawScene && submitted!=before){
    const bool ready=face==7 && gif.data && !strcmp(gif.id,current.controls.asset);
    presented.fence=submitted;presented.revision=activeRevision;
    presented.face=current.setup?10:face==7&&!ready?9:face;
    strlcpy(presented.asset,ready?gif.id:"",sizeof(presented.asset));presented.waiting=true;
  }
  if(backdrop.capturedRows==visual::kSize) backdrop.ready=true;
  lv_timer_set_period(timer,activeAlert.id?16:25);
  lv_timer_resume(timer);
  if(closingAlert){usage_network_alert_finished(closingAlert,finishedTiming);closingAlert=0;}
  if (acknowledgeAlert) {
    usage_network_alert_shown(activeAlert.id);
    alertPainted = true;
  }
}
}
extern "C" uint32_t orbit_touch_count(){return touchCount.load();}
extern "C" void visual_app_init() {
  screen=lv_scr_act();lv_obj_remove_style_all(screen);lv_obj_set_style_bg_color(screen,lv_color_black(),0);lv_obj_set_style_bg_opa(screen,255,0);
  lv_obj_clear_flag(screen,LV_OBJ_FLAG_SCROLLABLE);lv_obj_add_flag(screen,LV_OBJ_FLAG_CLICKABLE);
  void* storage=heap_caps_malloc(sizeof(visual::Frame),MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
  if(!storage)storage=heap_caps_malloc(sizeof(visual::Frame),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
  if(storage)frame=new(storage) visual::Frame;
  lv_obj_add_event_cb(screen,render,LV_EVENT_DRAW_MAIN,nullptr);
  for(auto code:{LV_EVENT_PRESSED,LV_EVENT_PRESSING,LV_EVENT_RELEASED,LV_EVENT_PRESS_LOST})lv_obj_add_event_cb(screen,touch,code,nullptr);
  for(int i=0;i<2;i++) {
    rings[i]=lv_arc_create(screen);lv_obj_remove_style_all(rings[i]);
    int size=i==0?390:430;lv_obj_set_size(rings[i],size,size);lv_obj_center(rings[i]);
    lv_arc_set_rotation(rings[i],270);lv_arc_set_bg_angles(rings[i],0,360);lv_arc_set_range(rings[i],0,100);lv_arc_set_value(rings[i],0);
    lv_obj_set_style_arc_width(rings[i],8,LV_PART_MAIN);lv_obj_set_style_arc_width(rings[i],8,LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(rings[i],lv_color_hex(i==0?0x152a40:0x382619),LV_PART_MAIN);
    lv_obj_set_style_arc_color(rings[i],lv_color_hex(colors[i]),LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(rings[i],true,LV_PART_INDICATOR);
    lv_obj_remove_style(rings[i],nullptr,LV_PART_KNOB);lv_obj_clear_flag(rings[i],LV_OBJ_FLAG_CLICKABLE);
    names[i]=text(i==0?"CODEX":"CLAUDE",i==0?105:248,&usage_font_18,colors[i]);
    values[i]=text("--",i==0?132:275,&usage_font_48,0xe8eef1);
    resets[i]=text("Not connected",i==0?193:336,&lv_font_montserrat_14,0xb7c4cd);
  }

  caption=text("Connecting...",386,&lv_font_montserrat_14,0x6e7b85);
  setupLabel=text("Starting...",100,&lv_font_montserrat_14,0xe8eef1);
  installLabel=text("",164,&usage_font_18,0xe8eef1);
  show(installLabel,false);
  modeTitle=text("USAGE",55,&lv_font_montserrat_14,0xa6abb7);
  canvasHint=text("",72,&usage_font_18,0xc6e5ff);
  show(setupLabel,false);show(modeTitle,false);show(canvasHint,false);
  buildAlertLayer();
  imuReady=initMotion();lastFrame=lastImuTry=lv_tick_get();
  const int16_t savedHeading=canvas_view().homeHeading;
  if(std::abs(int(savedHeading))<=1800)orientation.align(savedHeading*.001745329252f);
  if(frame)engine.render(*frame);
  lv_timer_t* refresh=_lv_disp_get_refr_timer(lv_disp_get_default());
  lv_timer_set_cb(refresh,tick);lv_timer_set_period(refresh,25);lv_timer_ready(refresh);lv_timer_resume(refresh);
}
