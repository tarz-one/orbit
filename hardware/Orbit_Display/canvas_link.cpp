#include "canvas_link.h"
#include "canvas_scene.h"
#include "lcd_bsp.h"
#include "usage_network.h"
#include "usb_sketch.h"
#include "standalone.h"
#include "visual_app.h"
#include <esp_heap_caps.h>
#include "peer_delivery.h"
#include <Arduino.h>
#include <HWCDC.h>
#include <WiFi.h>
#include <Preferences.h>
#include <atomic>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_mac.h>
#include <mbedtls/md.h>

namespace {
#if ARDUINO_USB_MODE && ARDUINO_USB_CDC_ON_BOOT
auto& console=HWCDCSerial;
#else
HWCDC console;
#endif
constexpr uint32_t signature=0x31434f52; // ROC1, shared canvas protocol 1
constexpr uint8_t broadcast[6]={255,255,255,255,255,255};
enum Flags { Heard=1, Near=2, Joined=4, Swapped=8, LayoutCapable=16, Swipe=32, SwipeSwapped=64, MotionCapable=128 };
struct Config {
  uint32_t magic; uint8_t key[16],side,mode,gap,swapped; uint32_t layoutId;
  uint32_t artRevision;uint8_t work=0,tuning=50,padding[2]={};
  orbit_canvas::Alignment correction{};
  int16_t homeHeading=3000;
  uint32_t alignmentId=0;
} cfg{};
static_assert(offsetof(Config,layoutId)==24,"Previous on-flash pair record");
static_assert(offsetof(Config,artRevision)==28,"Motion firmware pair record");
static_assert(offsetof(Config,correction)==36,"Gallery firmware pair record");
struct LayoutEdit { uint32_t id; bool swapped; };
struct ArtEdit { uint32_t revision;uint8_t work,tuning; };
struct Beacon {
  uint32_t magic,boot,sequence,phase,tap;
  uint8_t side,flags,mode,gap;
};
constexpr size_t tagSize=12, legacySize=sizeof(Beacon)+tagSize, motionSize=legacySize+sizeof(orbit_motion::Reading);
struct ArtPacket {
  uint16_t clock,age;
  uint8_t work,tuning,side,x,y,request;
};
constexpr size_t artSize=motionSize+sizeof(ArtPacket);
struct MountPacket {
  orbit_canvas::AlignmentGuide guide;
  uint32_t revision=0;
  int16_t clockError=0;uint16_t reserved=0;
};
constexpr size_t alignSize=artSize+sizeof(MountPacket);
static_assert(legacySize==36 && motionSize==40 && artSize==50,"Canvas beacon layout");
struct Message { uint8_t data[alignSize],length,address[6]; int8_t rssi; uint32_t at; };
QueueHandle_t incoming,settings,layouts,artEdits,touches,mountEdits,headings;
Preferences prefs;
portMUX_TYPE viewLock=portMUX_INITIALIZER_UNLOCKED;
CanvasView published;
orbit_motion::Reading localMotion{},peerMotion{};
uint32_t lastMotionAt=0;
std::atomic<bool> enrolled{false};
std::atomic<int16_t> restoredHeading{3000};
std::atomic<bool> relayReady{false};
std::atomic<bool> directHome{false};
char deliverySecret[65]{};
uint8_t homeSigningKey[32]{};
void updateDeliverySecret() {
  char result[65]{};
  static const uint8_t label[]="Orbit paired delivery v1";
  uint8_t digest[32];
  if(cfg.magic==signature && mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256),
       cfg.key,sizeof(cfg.key),label,sizeof(label)-1,digest)==0) {
    for(unsigned i=0;i<sizeof(digest);++i)snprintf(result+2*i,3,"%02x",digest[i]);
  }
  static const uint8_t homeLabel[]="Orbit WiFi sharing v1";
  uint8_t home[32]{};
  if(cfg.magic==signature)mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256),cfg.key,sizeof(cfg.key),
                                          homeLabel,sizeof(homeLabel)-1,home);
  portENTER_CRITICAL(&viewLock);memcpy(deliverySecret,result,sizeof(result));memcpy(homeSigningKey,home,sizeof(home));portEXIT_CRITICAL(&viewLock);
}
enum Touch : uint8_t { Tap, FromLeft, FromRight, Next, Previous };
struct Gesture { Touch action;uint8_t x,y; };
orbit_canvas::Range signal;
uint8_t peer[6]{},own[6]{};
uint32_t selfBoot,sequence=0,peerBoot=0,peerSequence=0,peerTap=0,localTap=0,launches=0,received=0;
uint32_t anchorAt=0,anchorPhase=0,lastBeacon=0,lastHop=0,lastRadioInit=0;
uint32_t artAt=0,artPhase=0,pulseAt=0,gestureAt=0;
orbit_canvas::Pulse pulse;
bool hasPulse=false,waitingForEcho=false,peerHasArt=false;
uint8_t peerWork=0,peerTuning=50,workRequest=0,tapX=128,tapY=128;
bool radio=false,heardBack=false,peerNear=false,peerJoined=false;
bool peerHasMount=false,guideActive=false;
uint32_t guideAt=0;
int16_t timingError=0;
MountPacket partnerMount{};
orbit_canvas::AlignmentGuide temporaryGuide{};
bool peerLayout=false,peerSwapped=false,peerMotionCapable=false;
uint8_t swipeFlags=0;
uint8_t peerMode=1,peerGap=32,channel=0;

bool save(const Config& next) {
  if(!memcmp(&cfg,&next,sizeof(cfg))) return true;
  if(prefs.putBytes("pair",&next,sizeof(next))!=sizeof(next)) return false;
  cfg=next;
  return true;
}
void setWork(uint8_t work,uint8_t tuning,uint32_t revision) {
  Config next=cfg;next.work=work;next.tuning=tuning;next.artRevision=revision;
  bool changed=cfg.work!=work;
  if(save(next) && changed){hasPulse=false;waitingForEcho=false;}
}
orbit_canvas::AlignmentGuide effectiveGuide(uint32_t now) {
  if(guideActive && now-guideAt<(cfg.side?1800u:8000u))return temporaryGuide;
  guideActive=false;
  return {cfg.correction,cfg.gap,0};
}
void mountUpdate(const MountPacket& message,uint32_t now,Config& next) {
  guideActive=message.guide.visible!=0;
  if(guideActive){temporaryGuide=message.guide;guideAt=now;return;}
  if(next.alignmentId!=message.revision){
    portENTER_CRITICAL(&viewLock);
    auto motion=localMotion;uint32_t sample=lastMotionAt;
    portEXIT_CRITICAL(&viewLock);
    if(motion.reference && uint32_t(now-sample)<550)next.homeHeading=motion.angle;
  }
  next.alignmentId=message.revision;next.correction=message.guide.correction;
}
uint32_t artworkClock(uint32_t now) {
  return (artPhase+(now-artAt)%orbit_canvas::ArtPeriod)%orbit_canvas::ArtPeriod;
}
orbit_canvas::Pulse currentPulse(uint32_t now) {
  if(!hasPulse||now-pulseAt>=orbit_canvas::PulseLife){hasPulse=false;return {};}
  auto current=pulse;current.age=uint16_t(now-pulseAt);return current;
}
void react(uint8_t side,uint8_t x,uint8_t y,uint32_t now) {
  pulse={0,side,x,y};pulseAt=now;hasPulse=true;
}
bool layoutAvailable(uint32_t now) { return !signal.fresh(now)||peerLayout; }
bool swappedAt(uint32_t now) { return cfg.swapped && layoutAvailable(now); }
bool applyLayout(bool swapped,uint32_t id,uint32_t now) {
  if(cfg.side!=0||!layoutAvailable(now)) return false;
  Config next=cfg;
  next.swapped=swapped;
  next.layoutId=id;
  return save(next);
}

uint32_t phaseAt(uint32_t now) {return (anchorPhase+(now-anchorAt)%orbit_canvas::Period)%orbit_canvas::Period;}
bool joined(uint32_t now) {
  if(!signal.fresh(now) || !heardBack) return false;
  if(cfg.side==1) return peerMode && peerJoined;
  return cfg.mode && (cfg.mode==2 || (signal.near && peerNear));
}
void resetPeer() {
  signal={}; heardBack=peerNear=peerJoined=false; peerBoot=peerSequence=peerTap=0;
  peerLayout=peerSwapped=peerMotionCapable=false;peerMotion={};swipeFlags=0;
  peerHasMount=guideActive=peerHasArt=hasPulse=waitingForEcho=false;workRequest=0;
  memset(peer,0,sizeof(peer)); received=0;
}
void launch(uint8_t from,uint32_t now) {
  anchorAt=now;anchorPhase=from?orbit_canvas::Period/2:0;++launches;
}
bool authenticate(const uint8_t* data,size_t length,uint8_t* tag) {
  uint8_t digest[32];
  if(mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256),cfg.key,sizeof(cfg.key),
                     data,length,digest)!=0) return false;
  memcpy(tag,digest,tagSize);return true;
}
void receive(const esp_now_recv_info_t* info,const uint8_t* data,int length) {
  if(!info||!info->src_addr||!info->rx_ctrl||(length!=legacySize && length!=motionSize && length!=artSize && length!=alignSize)) return;
  uint32_t magic;memcpy(&magic,data,sizeof(magic));if(magic!=signature)return;
  Message m{};m.length=length;memcpy(m.data,data,length);
  m.rssi=info->rx_ctrl->rssi; m.at=millis(); memcpy(m.address,info->src_addr,6);
  xQueueOverwrite(incoming,&m);
}
bool startRadio() {
  if(esp_now_init()!=ESP_OK) return false;
  esp_now_peer_info_t entry{}; memcpy(entry.peer_addr,broadcast,6);entry.ifidx=WIFI_IF_STA;entry.channel=0;
  if(esp_now_register_recv_cb(receive)==ESP_OK && esp_now_add_peer(&entry)==ESP_OK) return true;
  esp_now_deinit();return false;
}
void accept(const Message& m,uint32_t now) {
  Beacon b;memcpy(&b,m.data,sizeof(b));
  const size_t signedSize=m.length-tagSize;uint8_t tag[tagSize];
  if(b.side!=(1-cfg.side)||b.phase>=orbit_canvas::Period||b.mode>2||b.gap>orbit_canvas::MaxGap||
     now-m.at>=1200||!authenticate(m.data,signedSize,tag)||memcmp(tag,m.data+signedSize,tagSize)) return;
  orbit_motion::Reading motion{};
  if(m.length>=motionSize) {
    memcpy(&motion,m.data+sizeof(b),sizeof(motion));
    if(!(b.flags&MotionCapable)||!motion.valid())return;
  }
  ArtPacket art{};const bool extended=m.length>=artSize,hasMount=m.length==alignSize;
  if(extended){
    memcpy(&art,m.data+sizeof(b)+sizeof(motion),sizeof(art));
    if(art.clock>=orbit_canvas::ArtPeriod||art.age>orbit_canvas::PulseLife||art.side>1||
       art.work>=orbit_canvas::ArtworkCount||art.tuning>100||art.request>orbit_canvas::ArtworkCount)return;
  }
  MountPacket mount{};
  if(hasMount){
    memcpy(&mount,m.data+artSize-tagSize,sizeof(mount));
    if(!mount.guide.valid()||mount.revision>INT32_MAX)return;
  }
  bool continuing=signal.fresh(now)&&b.boot==peerBoot&&!memcmp(peer,m.address,6);
  if(continuing && int32_t(b.sequence-peerSequence)<=0) return;
  if(!continuing) {signal={};peerHasArt=peerHasMount=false;waitingForEcho=false;memcpy(peer,m.address,6);}
  if(hasMount){peerHasMount=true;partnerMount=mount;}
  if(extended){peerHasArt=true;peerWork=art.work;peerTuning=art.tuning;}
  signal.sample(m.rssi,m.at); ++received;
  heardBack=b.flags&Heard;peerNear=b.flags&Near;peerJoined=b.flags&Joined;
  peerLayout=b.flags&LayoutCapable;peerSwapped=peerLayout && (b.flags&Swapped);
  peerMotionCapable=b.flags&MotionCapable;peerMotion=motion;
  peerMode=b.mode;peerGap=b.gap;
  if(cfg.side==1) {
    const int period=orbit_canvas::Period;
    int target=(b.phase+uint32_t(now-m.at))%period;
    int phase=phaseAt(now), delta=(target-phase+period+period/2)%period-period/2;
    anchorPhase=(!continuing||abs(delta)>115)?target:(phase+delta/3+period)%period;
    anchorAt=now;
    if(continuing && b.tap!=peerTap) ++launches;
    // Remember the last setting for an unplug or a stretch outside radio range.
    Config next=cfg;next.mode=b.mode;next.gap=b.gap;next.swapped=peerSwapped;
    if(extended){
      if(next.work!=art.work){hasPulse=false;waitingForEcho=false;}
      next.work=art.work;next.tuning=art.tuning;
      const int cycle=orbit_canvas::ArtPeriod, target=(art.clock+now-m.at)%cycle;
      const int current=artworkClock(now),error=(target-current+cycle+cycle/2)%cycle-cycle/2;
      timingError=error;
      artPhase=(!continuing||abs(error)>110)?target:(current+error/3+cycle)%cycle;artAt=now;
      if(b.tap!=peerTap || now-gestureAt>420)waitingForEcho=false;
      if(!waitingForEcho){
        unsigned age=art.age+(now-m.at);
        hasPulse=age<orbit_canvas::PulseLife;
        pulse={0,art.side,art.x,art.y};pulseAt=now-age;
      }
    }
    if(hasMount)mountUpdate(mount,now,next);
    save(next);
  } else if(continuing && b.tap!=peerTap && cfg.mode) {
    if(extended && art.request){setWork(art.request-1,cfg.tuning,cfg.artRevision);}
    else {
      if(peerLayout && (b.flags&Swipe))applyLayout(b.flags&SwipeSwapped,cfg.layoutId,now);
      uint8_t from=1 ^ uint8_t(swappedAt(now));
      react(from,extended?art.x:128,extended?art.y:128,now);launch(from,now);
    }
    ++localTap;
  }
  peerBoot=b.boot;peerSequence=b.sequence;peerTap=b.tap;
}
orbit_motion::Reading currentMotion(uint32_t now) {
  portENTER_CRITICAL(&viewLock);auto motion=localMotion;uint32_t at=lastMotionAt;portEXIT_CRITICAL(&viewLock);
  if(int32_t(now-at)>500)motion.reference=orbit_motion::Unavailable;
  return motion;
}
void broadcastState(uint32_t now) {
  Beacon b{}; b.magic=signature;b.boot=selfBoot;b.sequence=++sequence;b.phase=phaseAt(now);
  b.tap=localTap;b.side=cfg.side;b.mode=cfg.mode;b.gap=cfg.gap;
  // Keep beacons readable during rolling updates and if a paired board is downgraded.
  if(!peerHasMount && b.gap>140)b.gap=140;
  b.flags=LayoutCapable|MotionCapable|swipeFlags;
  if(swappedAt(now)) b.flags|=Swapped;
  if(signal.fresh(now)) { b.flags|=Heard;if(signal.near)b.flags|=Near;if(joined(now))b.flags|=Joined; }
  uint8_t packet[alignSize];size_t signedSize=sizeof(b);memcpy(packet,&b,sizeof(b));
  // Periodic extended discovery leaves legacy peers their normal short beacons.
  const bool withMount=(peerHasMount&&signal.fresh(now))||sequence%12==0;
  const bool extended=withMount||(peerHasArt&&signal.fresh(now))||sequence%6==0;
  if(extended || (peerMotionCapable && signal.fresh(now))) {
    auto motion=currentMotion(now);memcpy(packet+signedSize,&motion,sizeof(motion));signedSize+=sizeof(motion);
  }
  if(extended){
    auto effect=currentPulse(now);
    ArtPacket art{uint16_t(artworkClock(now)),effect.age,cfg.work,cfg.tuning,effect.side,
                  cfg.side?tapX:effect.x,cfg.side?tapY:effect.y,workRequest};
    memcpy(packet+signedSize,&art,sizeof(art));signedSize+=sizeof(art);
  }
  if(withMount){
    MountPacket mount{effectiveGuide(now),cfg.alignmentId,timingError,uint16_t((relayReady.load()?1:0)|(directHome.load()?2:0))};
    memcpy(packet+signedSize,&mount,sizeof(mount));signedSize+=sizeof(mount);
  }
  if(authenticate(packet,signedSize,packet+signedSize)) {
    auto rc=esp_now_send(broadcast,packet,signedSize+tagSize);
    if(rc==ESP_ERR_ESPNOW_NOT_INIT || rc==ESP_ERR_ESPNOW_NOT_FOUND) {
      esp_now_deinit();radio=false;
    }
  }
}
void publish(uint32_t now) {
  CanvasView v;
  v.assigned=cfg.magic==signature;v.side=cfg.side;v.mode=cfg.mode;v.gap=cfg.gap;
  v.fresh=signal.fresh(now);v.nearby=v.fresh&&signal.near;v.joined=joined(now);
  v.swapped=swappedAt(now);v.peerLayout=v.fresh&&peerLayout;v.peerSwapped=v.fresh&&peerSwapped;v.layoutId=cfg.layoutId;
  v.rssi=v.fresh?int8_t(lroundf(signal.rssi)):0;v.channel=channel;memcpy(v.peer,peer,6);
  v.phase=phaseAt(now);v.sampledAt=now;v.received=received;v.launches=launches;
  v.motion=currentMotion(now);if(v.fresh)v.peerMotion=peerMotion;
  v.work=v.fresh&&!peerHasArt?0:cfg.work;v.tuning=cfg.tuning;v.artRevision=cfg.artRevision;
  if(v.fresh&&peerHasArt){v.peerWork=peerWork;v.peerTuning=peerTuning;}
  v.artClock=artworkClock(now);v.pulse=currentPulse(now);
  v.alignment=effectiveGuide(now);v.alignmentId=cfg.alignmentId;v.homeHeading=cfg.homeHeading;
  v.peerAlignment=v.fresh&&peerHasMount;
  if(v.peerAlignment){
    v.peerRelay=(partnerMount.reserved&1)!=0;
    v.peerHome=(partnerMount.reserved&2)!=0;
    v.peerGuide=partnerMount.guide.visible;
    v.peerAligned=partnerMount.revision==cfg.alignmentId&&!memcmp(&partnerMount.guide,&v.alignment,sizeof(v.alignment));
    v.clockError=cfg.side?timingError:partnerMount.clockError;
  }
  portENTER_CRITICAL(&viewLock);published=v;portEXIT_CRITICAL(&viewLock);
}
int nibble(char c) { if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;return -1; }
void status(uint32_t now) {
  publish(now);auto v=canvas_view();
  console.printf("ORBIT {\"protocol\":1,\"firmware\":" ORBIT_FIRMWARE_VERSION ",\"layout\":1,\"mac\":\"%02x%02x%02x%02x%02x%02x\",\"side\":%d,\"mode\":%u,\"gap\":%u,\"channel\":%u,\"fresh\":%u,\"near\":%u,\"joined\":%u,\"rssi\":%d,\"received\":%lu,\"launches\":%lu,\"phase\":%lu,\"frames\":%lu,\"panel\":\"%s\",\"swapped\":%u,\"peerLayout\":%u,\"peerSwapped\":%u,\"layoutId\":%lu,\"motion\":%u,\"angle\":%d,\"az\":%d,\"peerMotion\":%u,\"peerAngle\":%d,\"work\":%u,\"tuning\":%u,\"artRevision\":%lu,\"peerWork\":%d,\"peerTuning\":%d,\"artClock\":%lu,\"pulseAge\":%u,\"pulseSide\":%u,\"pulseX\":%u,\"pulseY\":%u,\"guide\":%u,\"peerGuide\":%u,\"peerAlignment\":%u,\"peerAligned\":%u,\"trim0\":%d,\"trim1\":%d,\"shift\":%d,\"guideGap\":%u,\"alignmentId\":%lu,\"homeHeading\":%d,\"clockError\":%d}\n",
    own[0],own[1],own[2],own[3],own[4],own[5],v.assigned?int(v.side):-1,v.mode,v.gap,v.channel,
    v.fresh,v.nearby,v.joined,v.rssi,(unsigned long)v.received,(unsigned long)v.launches,(unsigned long)v.phase,
    (unsigned long)lcd_completed_frame_count(),lcd_driver_name(),v.swapped,v.peerLayout,v.peerSwapped,(unsigned long)v.layoutId,
    v.motion.reference,v.motion.angle,v.motion.accelZ,v.peerMotion.reference,v.peerMotion.angle,
    v.work,v.tuning,(unsigned long)v.artRevision,v.peerWork,v.peerTuning,(unsigned long)v.artClock,
    v.pulse.age,v.pulse.side,v.pulse.x,v.pulse.y,v.alignment.visible,v.peerGuide,v.peerAlignment,v.peerAligned,
    v.alignment.correction.rotation[0],v.alignment.correction.rotation[1],v.alignment.correction.shift,v.alignment.gap,
    (unsigned long)v.alignmentId,v.homeHeading,v.clockError);
}
UsbSketch upload;
char* allocateSketch(size_t size){
  return static_cast<char*>(heap_caps_malloc(size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
}
void usbCommand(const char* line,uint32_t now) {
  if(!strcmp(line,"ORBIT SETUP") || !strcmp(line,"ORBIT SKETCH") || !strncmp(line,"ORBIT SKETCH ",13)){
    bool ok=true;
    if(!strcmp(line,"ORBIT SETUP"))orbit_open_setup();
    else if(!strncmp(line,"ORBIT SKETCH ",13))
      ok=upload.receive(line+13,now,allocateSketch,heap_caps_free,orbit_usb_submit);
    char phase[86];standalone::report(phase);
    console.printf("ORBIT {\"protocol\":1,\"firmware\":" ORBIT_FIRMWARE_VERSION ",\"mac\":\"%02x%02x%02x%02x%02x%02x\","
                   "\"ok\":%u,\"offset\":%u,\"setup\":%u,\"touches\":%lu,\"sketch\":\"%s\","
                   "\"stage\":\"%s\",\"block\":%u,\"psram\":%u}\n",
                   own[0],own[1],own[2],own[3],own[4],own[5],unsigned(ok),upload.offset(),
                   unsigned(orbit_setup_active()),(unsigned long)orbit_touch_count(),phase,
                   standalone::diagnostic(),unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)),
                   unsigned(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
    return;
  }
  if(!strcmp(line,"ORBIT DELIVERY")){
    char health[112];peer_delivery_status(health);
    console.printf("ORBIT {\"protocol\":1,\"mac\":\"%02x%02x%02x%02x%02x%02x\",%s}\n",
      own[0],own[1],own[2],own[3],own[4],own[5],health);return;
  }
  if(!strcmp(line,"ORBIT PLAYBACK")){
    char shown[96];usage_network_presentation(shown);
    console.printf("ORBIT {\"protocol\":1,\"firmware\":" ORBIT_FIRMWARE_VERSION ",\"mac\":\"%02x%02x%02x%02x%02x%02x\",\"presented\":\"%s\"}\n",
      own[0],own[1],own[2],own[3],own[4],own[5],shown);return;
  }
  if(!strcmp(line,"ORBIT STATE")) {status(now);return;}
  int side,mode,gap;char hex[33],extra;
  if(sscanf(line,"ORBIT JOIN %d %32[0-9a-f] %d %d %c",&side,hex,&mode,&gap,&extra)==4 &&
     (side==0||side==1)&&strlen(hex)==32&&mode>=0&&mode<=2&&gap>=0&&gap<=orbit_canvas::MaxGap) {
    Config next{}; next.magic=signature;next.side=side;next.mode=mode;next.gap=gap;
    for(int i=0;i<16;++i) next.key[i]=uint8_t(nibble(hex[2*i])*16+nibble(hex[2*i+1]));
    bool samePair=cfg.magic==signature && cfg.side==side && !memcmp(next.key,cfg.key,sizeof(cfg.key));
    if(samePair) {next.swapped=cfg.swapped;next.layoutId=cfg.layoutId;next.work=cfg.work;next.tuning=cfg.tuning;next.artRevision=cfg.artRevision;
      next.correction=cfg.correction;next.homeHeading=cfg.homeHeading;next.alignmentId=cfg.alignmentId;}
    if(!save(next)) {console.println("ORBIT ERROR save");return;}
    if(!samePair) {updateDeliverySecret();resetPeer();enrolled.store(true);}
    status(now);return;
  }
  if(cfg.magic==signature) {
    if(!strcmp(line,"ORBIT TAP")) {canvas_tap();status(now);return;}
    if(sscanf(line,"ORBIT TAP %d %d %c",&side,&gap,&extra)==2 && side>=0 && side<256 && gap>=0 && gap<256){
      canvas_tap(side,gap);status(now);return;
    }
    if(!strcmp(line,"ORBIT NEXT")||!strcmp(line,"ORBIT PREV")) {
      canvas_step_work(!strcmp(line,"ORBIT NEXT")?1:-1);status(now);return;
    }
    if(sscanf(line,"ORBIT SWIPE %d %c",&side,&extra)==1 && (side==0||side==1)) {
      canvas_swipe(side);status(now);return;
    }
    unsigned long id;
    int heading;
    if(sscanf(line,"ORBIT HEADING %d %c",&heading,&extra)==1 && heading>=-1800 && heading<=1800){
      Config next=cfg;next.homeHeading=int16_t(heading);
      if(!save(next)){console.println("ORBIT ERROR save");return;}
      restoredHeading.store(int16_t(heading));status(now);return;
    }
    int r0,r1,shift,guideGap,visible;
    if(sscanf(line,"ORBIT ALIGN %lu %d %d %d %d %d %c",&id,&r0,&r1,&shift,&guideGap,&visible,&extra)==6 &&
       id<=INT32_MAX && cfg.side==0 && abs(r0)<=1800 && abs(r1)<=1800 && abs(shift)<=260 &&
       guideGap>=0 && guideGap<=255 && (visible==0||visible==1)) {
      MountPacket mount{{{{int16_t(r0),int16_t(r1)},int16_t(shift)},uint8_t(guideGap),uint8_t(visible)},uint32_t(id),0,0};
      Config next=cfg;if(!visible)next.gap=guideGap;
      mountUpdate(mount,now,next);
      if(!save(next)){console.println("ORBIT ERROR save");return;}
      status(now);return;
    }
    if(sscanf(line,"ORBIT WORK %lu %d %d %c",&id,&mode,&gap,&extra)==3 && id<=INT32_MAX &&
       cfg.side==0 && mode>=0 && mode<orbit_canvas::ArtworkCount && gap>=0 && gap<=100) {
      if(cfg.artRevision!=id)setWork(mode,gap,id);
      status(now);return;
    }
    if(sscanf(line,"ORBIT LAYOUT %lu %d %c",&id,&side,&extra)==2 && id>0 && id<=INT32_MAX && (side==0||side==1) && cfg.side==0) {
      if(id!=cfg.layoutId) applyLayout(side,id,now);
      status(now);return;
    }
  }
  if(!strcmp(line,"ORBIT LEAVE")) {
    if(prefs.isKey("pair")&&!prefs.remove("pair")) {console.println("ORBIT ERROR save");return;}
    cfg={};updateDeliverySecret();resetPeer();status(now);return;
  }
  console.println("ORBIT ERROR command");
}
void serialTick(uint32_t now) {
  upload.expire(now,heap_caps_free);
  static char line[108]; static size_t used=0; static bool discard=false;
  for(int i=0;i<150&&console.available();++i) {
    const int c=console.read();
    if(c=='\n') {if(!discard&&used){line[used]=0;usbCommand(line,now);}used=0;discard=false;}
    else if(c>=32&&c<127) {if(used<sizeof(line)-1&&!discard)line[used++]=char(c);else discard=true;}
  }
}
void task(void*) {
  for(;;) {
    const uint32_t now=millis();
    serialTick(now);
    if(cfg.magic==signature) {
      uint16_t edit;
      if(xQueueReceive(settings,&edit,0)&&cfg.side==0 && (cfg.mode!=(edit>>8)||cfg.gap!=(edit&255))) {
        Config next=cfg;next.mode=edit>>8;next.gap=edit&255;save(next);
      }
      LayoutEdit order;
      if(xQueueReceive(layouts,&order,0)&&order.id!=cfg.layoutId) applyLayout(order.swapped,order.id,now);
      ArtEdit art;
      if(xQueueReceive(artEdits,&art,0)&&cfg.side==0&&art.revision!=cfg.artRevision)setWork(art.work,art.tuning,art.revision);
      MountPacket mount;
      if(xQueueReceive(mountEdits,&mount,0)&&cfg.side==0){
        Config next=cfg;mountUpdate(mount,now,next);save(next);
      }
      int16_t heading;
      if(xQueueReceive(headings,&heading,0)){Config next=cfg;next.homeHeading=heading;save(next);}
      if(!radio && (lastRadioInit==0||now-lastRadioInit>1000)) {lastRadioInit=now;radio=startRadio();}
      if(radio) {
        Message m;if(xQueueReceive(incoming,&m,0)) accept(m,now);
        Gesture gesture;
        if(xQueueReceive(touches,&gesture,0)&&cfg.mode) {
          auto action=gesture.action;
          uint8_t from=cfg.side ^ uint8_t(swappedAt(now));
          swipeFlags=0;workRequest=0;
          if(action==Next||action==Previous) {
            if(!signal.fresh(now)||peerHasArt) {
              uint8_t target=(cfg.work+(action==Next?1:orbit_canvas::ArtworkCount-1))%orbit_canvas::ArtworkCount;
              if(cfg.side==0 || !signal.fresh(now))setWork(target,cfg.tuning,cfg.artRevision);
              if(cfg.side==1)workRequest=target+1;
              ++localTap;
            }
          }else{
            if(action!=Tap && layoutAvailable(now)) {
            from=action==FromRight;
            bool reversed=cfg.side ^ from;
            if(cfg.side==0) applyLayout(reversed,cfg.layoutId,now);
            else swipeFlags=Swipe|(reversed?SwipeSwapped:0);
            }
            tapX=gesture.x;tapY=gesture.y;react(from,tapX,tapY,now);
            gestureAt=now;waitingForEcho=cfg.side && peerHasArt && signal.fresh(now);
            ++localTap;launch(from,now);
          }
        }
        if(now-lastBeacon>=140) {
          lastBeacon=now;wifi_second_chan_t secondary;
          esp_wifi_get_channel(&channel,&secondary);
          if(WiFi.getMode()==WIFI_STA && WiFi.status()!=WL_CONNECTED && !signal.fresh(now) && now-lastHop>580) {
            lastHop=now;wifi_country_t country{};esp_wifi_get_country(&country);
            int first=country.schan?country.schan:1, count=country.nchan?country.nchan:11;
            int next=cfg.side==0?first:first+(channel>=first?(channel-first+1)%count:0);
            if(esp_wifi_set_channel(next,WIFI_SECOND_CHAN_NONE)==ESP_OK) channel=next;
          }
          broadcastState(now);
        }
      }
    }
    publish(now);vTaskDelay(pdMS_TO_TICKS(12));
  }
}
}
CanvasView canvas_view() {portENTER_CRITICAL(&viewLock);auto v=published;portEXIT_CRITICAL(&viewLock);return v;}
void canvas_motion(orbit_motion::Reading reading) {
  uint32_t at=millis();
  portENTER_CRITICAL(&viewLock);localMotion=reading;lastMotionAt=at;portEXIT_CRITICAL(&viewLock);
}
bool canvas_take_enrollment() {return enrolled.exchange(false);}
void canvas_tap(uint8_t x,uint8_t y) {Gesture g{Tap,x,y};xQueueOverwrite(touches,&g);}
void canvas_swipe(uint8_t from) {Gesture g{from?FromRight:FromLeft,128,128};xQueueOverwrite(touches,&g);}
void canvas_step_work(int direction) {Gesture g{direction>0?Next:Previous,128,128};xQueueOverwrite(touches,&g);}
void canvas_artwork(int work,int tuning,uint32_t revision) {
  if(!artEdits||work<0||work>=orbit_canvas::ArtworkCount||tuning<0||tuning>100)return;
  ArtEdit edit{revision,uint8_t(work),uint8_t(tuning)};xQueueOverwrite(artEdits,&edit);
}
void canvas_layout(uint32_t request,bool swapped) {
  if(!layouts||request==0) return;
  LayoutEdit edit{request,swapped};xQueueOverwrite(layouts,&edit);
}
void canvas_settings(int mode,int gap) {
  if(settings && mode>=0&&mode<=2&&gap>=0&&gap<=orbit_canvas::MaxGap) {
    uint16_t edit=uint16_t(mode*256+gap);xQueueOverwrite(settings,&edit);
  }
}
void canvas_alignment(const orbit_canvas::AlignmentGuide& guide,uint32_t revision) {
  if(!mountEdits||!guide.valid()||revision>INT32_MAX)return;
  MountPacket edit{guide,revision,0,0};xQueueOverwrite(mountEdits,&edit);
}
void canvas_save_heading(int16_t angle) {
  if(headings&&angle>=-1800&&angle<=1800)xQueueOverwrite(headings,&angle);
}
int16_t canvas_take_heading(){return restoredHeading.exchange(3000);}
bool canvas_delivery_secret(char (&out)[65]){
  portENTER_CRITICAL(&viewLock);memcpy(out,deliverySecret,sizeof(out));portEXIT_CRITICAL(&viewLock);
  return out[0]!=0;
}
void canvas_relay_ready(bool ready){relayReady.store(ready);}
void canvas_home_ready(bool ready){directHome.store(ready);}
bool canvas_verify_home(const char* message,const char* proof){
  if(strlen(proof)!=64)return false;
  uint8_t key[32],digest[32];
  portENTER_CRITICAL(&viewLock);bool assigned=deliverySecret[0];memcpy(key,homeSigningKey,sizeof(key));portEXIT_CRITICAL(&viewLock);
  if(!assigned||mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256),key,sizeof(key),
                                (const uint8_t*)message,strlen(message),digest)!=0)return false;
  static const char hex[]="0123456789abcdef";
  unsigned difference=0;
  for(unsigned i=0;i<sizeof(digest);++i)difference|=(hex[digest[i]>>4]^proof[2*i])|(hex[digest[i]&15]^proof[2*i+1]);
  return difference==0;
}
void canvas_prepare() {
  prefs.begin("orbit-canvas",false);
  size_t len=prefs.getBytesLength("pair");
  if(len==sizeof(cfg)||len==offsetof(Config,correction)||len==offsetof(Config,artRevision)||len==offsetof(Config,layoutId))prefs.getBytes("pair",&cfg,len);
  if(cfg.magic!=signature||cfg.side>1||cfg.mode>2||cfg.gap>orbit_canvas::MaxGap||cfg.swapped>1||cfg.work>=orbit_canvas::ArtworkCount||cfg.tuning>100)cfg={};
  updateDeliverySecret();esp_read_mac(own,ESP_MAC_WIFI_STA);selfBoot=esp_random();publish(millis());
  incoming=xQueueCreate(1,sizeof(Message));settings=xQueueCreate(1,sizeof(uint16_t));
  layouts=xQueueCreate(1,sizeof(LayoutEdit));
  mountEdits=xQueueCreate(1,sizeof(MountPacket));headings=xQueueCreate(1,sizeof(int16_t));
  artEdits=xQueueCreate(1,sizeof(ArtEdit));touches=xQueueCreate(1,sizeof(Gesture));
  assert(incoming&&settings&&layouts&&artEdits&&touches&&mountEdits&&headings);console.setTxBufferSize(1536);console.begin(115200);
}
void canvas_start() {xTaskCreate(task,"Canvas radio",6144,nullptr,2,nullptr);}
