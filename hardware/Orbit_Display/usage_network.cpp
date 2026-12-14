#include "usage_network.h"
#include "gif_scaling.h"
#include "gif_transfer.h"
#include "standalone.h"
#include "sketch_runtime.h"
#include "lcd_bsp.h"
#include "canvas_link.h"
#include "peer_delivery.h"
#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <esp_system.h>
#include <cJSON.h>
#include <atomic>
#include <esp_heap_caps.h>
#include <mbedtls/sha256.h>
#include <math.h>
#include <algorithm>

namespace {
QueueHandle_t updates,gifUpdates,streamFrames;
struct UsbOffer { char id[65]; char* source; size_t size; };
QueueHandle_t usbOffers=nullptr;
std::atomic<bool> openSetup{false},setupVisible{false};
bool streaming=false, sketchStream=false;
struct Gesture { int x,y,down,tiltX,tiltY; uint16_t taps; };
Gesture gesture{};
std::atomic<uint32_t> appliedRevision{0};
std::atomic<uint32_t> shownAlert{0};
uint32_t finishedAlert = 0;
AlertFrameTiming finishedTiming = {};
portMUX_TYPE ackMux=portMUX_INITIALIZER_UNLOCKED;
char appliedAsset[33]={};
struct Presentation {int face=-1;uint32_t revision=0,count=0;char asset[33]{};};
Presentation presentation;
char gifLoadHeader[88]={};
String pendingControls;
uint32_t controlsChangedAt=0,lastGifAttempt=0;
WebServer setupServer(80);
Preferences preferences;
UsageSnapshot state;
std::atomic<bool> setupRequested{false};
String wifiName,wifiPassword,bridgeAddress,pairingKey,pendingCode;
struct HomeTrial { String ssid,password,bridge,ticket;uint32_t started=0,attempt=0;bool joining=false; } homeTrial;
String lastHomeTicket;
bool setupActive=false, hasConfig=false, savePending=false, closeSetupOnConnect=false;
uint32_t lastPoll=0,lastConnect=0,connectedSince=0,setupSince=0;

void publish(const char* message) {
  snprintf(state.message,sizeof(state.message),"%s",message);
  state.connected=WiFi.status()==WL_CONNECTED;
  state.setup=setupActive;
  setupVisible=setupActive;
  xQueueOverwrite(updates,&state);
}
bool privateAddress(const String& address) {
  IPAddress ip;
  return ip.fromString(address) && (ip[0]==10 || (ip[0]==172&&ip[1]>=16&&ip[1]<=31) || (ip[0]==192&&ip[1]==168));
}
bool validBridge(String value) {
  if(!value.startsWith("http://") || value.length()>64) return false;
  value.remove(0,7);
  int colon=value.indexOf(':');
  if(colon<1) return false;
  String port=value.substring(colon+1);
  if(port.length()<1||port.length()>5) return false;
  for(size_t i=0;i<port.length();i++) if(!isDigit(port[i])) return false;
  return port.toInt()>0&&port.toInt()<=65535&&privateAddress(value.substring(0,colon));
}
bool validKey(const String& value) {
  if(value.length()!=64) return false;
  for(size_t i=0;i<value.length();i++) if(!isxdigit(value[i])) return false;
  return true;
}
bool validCode(const String& value) {
  if(value.length()!=6) return false;
  for(size_t i=0;i<value.length();i++) if(value[i]<'0'||value[i]>'9') return false;
  return true;
}
String deviceMac(){String mac=WiFi.macAddress();mac.replace(":","");mac.toLowerCase();return mac;}
String jsonString(cJSON* object,const char* key){
  auto* item=cJSON_GetObjectItemCaseSensitive(object,key);return cJSON_IsString(item)?String(item->valuestring):String();
}
void considerHome(cJSON* home){
  if(!cJSON_IsObject(home)||hasConfig||!homeTrial.ticket.isEmpty()||!peer_delivery_connected()||jsonString(home,"device")!=deviceMac())return;
  String ssid=jsonString(home,"ssid"),pass=jsonString(home,"pass"),bridge=jsonString(home,"bridge"),ticket=jsonString(home,"ticket");
  if(ssid.isEmpty()||ssid.length()>32||pass.length()>63||!validBridge(bridge)||ticket.length()!=32||lastHomeTicket==ticket)return;
  for(char c:ticket)if(!isxdigit((unsigned char)c))return;
  lastHomeTicket=ticket;homeTrial={ssid,pass,bridge,ticket};
}
bool saveHome(const String& key){
  cJSON* object=cJSON_CreateObject();if(!object)return false;
  bool ok=cJSON_AddStringToObject(object,"ssid",homeTrial.ssid.c_str())&&cJSON_AddStringToObject(object,"pass",homeTrial.password.c_str())&&
          cJSON_AddStringToObject(object,"bridge",homeTrial.bridge.c_str())&&cJSON_AddStringToObject(object,"key",key.c_str());
  char* serialized=ok?cJSON_PrintUnformatted(object):nullptr;
  ok=serialized&&preferences.putString("home",serialized)==strlen(serialized);
  cJSON_free(serialized);cJSON_Delete(object);return ok;
}
bool runHomeTrial(){
  if(homeTrial.ticket.isEmpty())return false;
  const uint32_t now=millis();
  if(!homeTrial.joining){
    peer_delivery_stop();homeTrial.joining=true;homeTrial.started=now;
    WiFi.setAutoReconnect(false);WiFi.begin(homeTrial.ssid.c_str(),homeTrial.password.c_str());
    return true;
  }
  if(uint32_t(now-homeTrial.started)>45000 || setupRequested.load()){
    WiFi.disconnect(false,false);homeTrial={};return false;
  }
  if(WiFi.status()!=WL_CONNECTED||WiFi.SSID()!=homeTrial.ssid||uint32_t(now-homeTrial.attempt)<1800)return true;
  homeTrial.attempt=now;
  NetworkClient client;HTTPClient http;http.useHTTP10(true);http.setConnectTimeout(1200);http.setTimeout(2200);
  if(!http.begin(client,homeTrial.bridge+"/pair"))return true;
  http.addHeader("Content-Type","application/json");
  int status=http.POST(String("{\"ticket\":\"")+homeTrial.ticket+"\",\"device\":\""+deviceMac()+"\"}");
  if(status==200&&http.getSize()>0&&http.getSize()<=512){
    cJSON* reply=cJSON_Parse(http.getString().c_str());
    String key=jsonString(reply,"key");cJSON_Delete(reply);
    if(validKey(key)&&saveHome(key)){
      wifiName=homeTrial.ssid;wifiPassword=homeTrial.password;bridgeAddress=homeTrial.bridge;pairingKey=key;
      hasConfig=true;homeTrial={};WiFi.setAutoReconnect(true);lastPoll=0;publish("Connected to Orbit over Wi-Fi");
    }
  }else if(status==403){
    WiFi.disconnect(false,false);homeTrial={};
  }
  return true;
}
const char setupPage[] PROGMEM=R"HTML(<!doctype html><html lang="en"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Round Wi-Fi setup</title><style>body{background:#111b24;color:#e8eef1;font:16px/1.5 system-ui;max-width:500px;margin:32px auto;padding:20px}h1{font:30px Georgia}label{display:block;margin:18px 0}input{box-sizing:border-box;width:100%;padding:12px;margin-top:5px;background:#000;color:white;border:1px solid #697783;border-radius:8px;font:inherit}button{padding:12px 24px;background:#62acff;border:0;border-radius:24px;font:inherit}p{color:#acbac5}</style><h1>Connect your display</h1><p>Use the same 2.4 GHz Wi-Fi as your computer. In Orbit on your computer, open Displays and get a six-digit pairing code. It lasts five minutes.</p><form action="/save" method="post"><label>Wi-Fi name<input name="ssid" maxlength="32" required autocomplete="off"></label><label>Wi-Fi password<input name="password" type="password" maxlength="63" autocomplete="off"></label><label>Host address<input name="bridge" placeholder="http://192.168.1.100:18766" maxlength="64" required autocomplete="off"></label><label>Pairing code<input name="code" type="text" inputmode="numeric" pattern="[0-9 ]{6,7}" minlength="6" maxlength="7" placeholder="123 456" required autocomplete="one-time-code"></label><button>Connect</button></form><p>Saved on this display. Hold for six seconds to enter setup, or three seconds to leave.</p></html>)HTML";

void connectWifi() {
  if(!hasConfig) return;
  WiFi.setAutoReconnect(true);
  WiFi.begin(wifiName.c_str(),wifiPassword.c_str());
  closeSetupOnConnect=setupActive;
  lastConnect=millis();connectedSince=0;
  publish("Connecting to Wi-Fi...");
}
void startSetup() {
  if(setupActive) return;
  peer_delivery_stop();
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAPConfig(IPAddress(192,168,4,1),IPAddress(192,168,4,1),IPAddress(255,255,255,0));
  uint32_t random=esp_random();
  snprintf(state.setupName,sizeof(state.setupName),"Round-Setup-%04X",unsigned(random&0xffff));
  snprintf(state.setupPassword,sizeof(state.setupPassword),"%08lx%04lx",(unsigned long)esp_random(),(unsigned long)(random&0xffff));
  if(!WiFi.softAP(state.setupName,state.setupPassword)) {publish("Setup could not start. Restart.");return;}
  setupActive=true;setupSince=millis();connectedSince=0;
  closeSetupOnConnect=false;
  setupServer.begin();publish("Wi-Fi setup");
}
void stopSetup() {
  setupServer.stop();WiFi.softAPdisconnect(true);WiFi.mode(WIFI_STA);
  setupActive=false;state.setupName[0]=state.setupPassword[0]=0;
  publish(hasConfig ? "Connecting..." : "Ready for USB");lastPoll=millis()-15000;
}
bool readNumber(cJSON* object,const char* key,int minimum,int maximum,int& target) {
  cJSON* item=cJSON_GetObjectItemCaseSensitive(object,key);
  if(!cJSON_IsNumber(item)||!isfinite(item->valuedouble)||item->valuedouble<minimum||item->valuedouble>maximum) return false;
  target=int(item->valuedouble);return true;
}
template<size_t N> bool readText(cJSON* object,const char* key,char (&target)[N]) {
  cJSON* item=cJSON_GetObjectItemCaseSensitive(object,key);
  if(!cJSON_IsString(item)||!item->valuestring||strlen(item->valuestring)>=N) return false;
  snprintf(target,N,"%s",item->valuestring);return true;
}
bool readFloat(cJSON* root,const char* key,float lo,float hi,float& out) {
  cJSON* value=cJSON_GetObjectItemCaseSensitive(root,key);
  if(!cJSON_IsNumber(value)||!isfinite(value->valuedouble)||value->valuedouble<lo||value->valuedouble>hi)return false;
  out=value->valuedouble;return true;
}
bool decodeControls(cJSON* root,OrbitControls& next) {
  static const char* modes[]={"usage","nucleus","liquid","sigil","entity","organism","gravity","gif"};
  char name[16];int palette=0,revision=0,pulse=0,accent=0;
  if(!readText(root,"mode",name))return false;
  int mode=-1;for(int i=0;i<8;i++)if(!strcmp(name,modes[i]))mode=i;
  cJSON* paused=cJSON_GetObjectItemCaseSensitive(root,"paused");
  if(mode<0||!cJSON_IsBool(paused)||!readNumber(root,"palette",0,2,palette)
    ||!readNumber(root,"revision",0,2147483647,revision)||!readNumber(root,"pulse",0,2147483647,pulse)
    ||!readNumber(root,"accent",0,0xffffff,accent)||!readText(root,"asset",next.asset)
    ||!readFloat(root,"speed",.25f,2,next.speed)||!readFloat(root,"scale",.6f,1.2f,next.scale)
    ||!readFloat(root,"intensity",.25f,1.5f,next.intensity)||!readFloat(root,"ballSize",.7f,1.6f,next.ballSize)
    ||!readFloat(root,"gravity",.25f,2,next.gravity)||!readFloat(root,"bounce",0,.98f,next.bounce))return false;
  if ((cJSON_GetObjectItemCaseSensitive(root,"detail") && !readFloat(root,"detail",0,1,next.detail))
    || (cJSON_GetObjectItemCaseSensitive(root,"form") && !readFloat(root,"form",0,1,next.form))
    || (cJSON_GetObjectItemCaseSensitive(root,"motion") && !readFloat(root,"motion",0,1,next.motion))) return false;
  next.mode=mode;next.palette=palette;next.revision=revision;next.pulse=pulse;next.accent=accent;next.paused=cJSON_IsTrue(paused);
  next.solo=cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root,"solo"));
  // Older saved configurations and Mac apps use the original full-size face.
  cJSON* scale = cJSON_GetObjectItemCaseSensitive(root, "gifScale");
  cJSON* speed = cJSON_GetObjectItemCaseSensitive(root, "gifSpeed");
  if(speed && (!readNumber(root,"gifSpeed",25,300,next.gifSpeed) || speed->valuedouble!=next.gifSpeed)) return false;
  if (scale && (!readNumber(root, "gifScale", orbit_gif::minScale, orbit_gif::maxScale, next.gifScale)
                || scale->valuedouble != next.gifScale)) return false;
  if(next.asset[0]) {
    int bytes=0;
    if(strlen(next.asset)!=32||!readText(root,"assetHash",next.assetHash)||strlen(next.assetHash)!=64||!readNumber(root,"assetBytes",12,5308428,bytes))return false;
    for(char c:next.asset)if(c&&!isxdigit(c))return false;
    next.assetBytes=bytes;
  }
  return true;
}
DisplayAlert decodeAlert(cJSON* item) {
  int id = 0;
  char kind[12]{}, source[9]{};
  DisplayAlert alert;
  if (!cJSON_IsObject(item) || !readNumber(item, "id", 1, 2147483647, id)
      || !readText(item, "kind", kind) || !readText(item, "source", source)) return alert;
  if (!strcmp(kind, "approval")) alert.kind = AlertKind::Approval;
  else if (!strcmp(kind, "input")) alert.kind = AlertKind::Input;
  else if (!strcmp(kind, "complete")) alert.kind = AlertKind::Complete;
  else return {};
  if (!strcmp(source, "codex")) alert.source = AlertSource::Codex;
  else if (!strcmp(source, "claude")) alert.source = AlertSource::Claude;
  else return {};
  alert.id = uint32_t(id);
  return alert;
}
bool decode(const String& payload) {
  cJSON* root=cJSON_Parse(payload.c_str());if(!root)return false;
  int schema=0;bool valid=readNumber(root,"schema",1,1,schema);
  cJSON* providers=cJSON_GetObjectItemCaseSensitive(root,"providers");
  valid=valid&&cJSON_IsArray(providers)&&cJSON_GetArraySize(providers)==2;
  UsageReading next[2];
  for(int i=0;i<2&&valid;i++) {
    cJSON* provider=cJSON_GetArrayItem(providers,i);
    char name[12],status[24];
    valid=readText(provider,"name",name)&&strcmp(name,i==0?"Codex":"Claude")==0
      &&readNumber(provider,"remaining",-1,100,next[i].remaining)
      &&readNumber(provider,"age",-1,31536000,next[i].age)
      &&readNumber(provider,"reset_in",-1,31536000,next[i].resetIn)
      &&readText(provider,"window",next[i].window)&&readText(provider,"reset",next[i].reset)
      &&readText(provider,"state",status);
    if(valid&&strcmp(status,"recent")&&strcmp(status,"stale")) next[i].remaining=-1;
  }
  cJSON* controls=cJSON_GetObjectItemCaseSensitive(root,"controls");
  OrbitControls nextControls;
  if(controls&&decodeControls(controls,nextControls)) {
    if(nextControls.revision!=state.controls.revision) {
      char* serialized=cJSON_PrintUnformatted(controls);
      if(serialized) {pendingControls=serialized;cJSON_free(serialized);controlsChangedAt=millis();}
    }
    state.controls=nextControls;
  }
  if (valid) state.alert = decodeAlert(cJSON_GetObjectItemCaseSensitive(root, "alert"));
  if(valid) {
    considerHome(cJSON_GetObjectItemCaseSensitive(root,"homeNetwork"));
    auto* canvas=cJSON_GetObjectItemCaseSensitive(root,"canvas");
    int mode,gap;
    if(cJSON_IsObject(canvas)&&readNumber(canvas,"mode",0,2,mode)&&readNumber(canvas,"gap",0,255,gap)) {
      canvas_settings(mode,gap);
      int work,tuning,revision;
      if(readNumber(canvas,"work",0,orbit_canvas::ArtworkCount-1,work)&&readNumber(canvas,"tuning",0,100,tuning)&&
         readNumber(canvas,"artRevision",0,2147483647,revision))canvas_artwork(work,tuning,revision);
      int request=0;auto* swapped=cJSON_GetObjectItemCaseSensitive(canvas,"swapped");
      if(readNumber(canvas,"layoutId",1,2147483647,request)&&cJSON_IsBool(swapped))
        canvas_layout(request,cJSON_IsTrue(swapped));
      auto* align=cJSON_GetObjectItemCaseSensitive(canvas,"alignment");
      int a,b,h,g,active,id;
      if(cJSON_IsObject(align)&&readNumber(align,"a",-1800,1800,a)&&readNumber(align,"b",-1800,1800,b)&&
         readNumber(align,"shift",-260,260,h)&&readNumber(align,"gap",0,255,g)&&readNumber(align,"guide",0,1,active)&&
         readNumber(align,"id",0,2147483647,id))
        canvas_alignment({{{int16_t(a),int16_t(b)},int16_t(h)},uint8_t(g),uint8_t(active)},id);
    }
  }
  cJSON_Delete(root);
  if(!valid) return false;
  state.readings[0]=next[0];state.readings[1]=next[1];state.receivedMillis=millis();return true;
}
bool pairDisplay() {
  NetworkClient client;
  HTTPClient http;
  http.setConnectTimeout(1500);http.setTimeout(3000);http.useHTTP10(true);
  if(!http.begin(client,bridgeAddress+"/pair")) {publish("Check host address · hold to set up");return false;}
  http.addHeader("Content-Type","application/json");
  int code=http.POST("{\"code\":\""+pendingCode+"\"}");
  String key;
  if(code==200&&http.getSize()>0&&http.getSize()<=512) {
    String payload=http.getString();
    cJSON* root=cJSON_Parse(payload.c_str());
    if(root) {
      cJSON* item=cJSON_GetObjectItemCaseSensitive(root,"key");
      if(cJSON_IsString(item)&&item->valuestring) key=item->valuestring;
      cJSON_Delete(root);
    }
  }
  http.end();
  if(validKey(key)) {
    if(!preferences.putString("key",key)) {publish("Could not save pairing · try again");return false;}
    pairingKey=key;pendingCode="";return true;
  }
  if(code==403) {
    pendingCode="";hasConfig=false;startSetup();
    publish("Get a new code in Orbit · hold for setup");
  } else publish("Waiting for Orbit · check host and Wi-Fi");
  return false;
}
void gifProgress(int percent) {
  char label[40];snprintf(label,sizeof(label),"Receiving GIF · %d%%",percent);publish(label);
}
void fetchGif(bool networkAllowed=true) {
  char loaded[33];portENTER_CRITICAL(&ackMux);memcpy(loaded,appliedAsset,sizeof(loaded));portEXIT_CRITICAL(&ackMux);
  if(state.controls.mode!=7||!state.controls.asset[0]||!strcmp(loaded,state.controls.asset)
      ||uxQueueMessagesWaiting(gifUpdates)>0||(lastGifAttempt&&uint32_t(millis()-lastGifAttempt)<2500))return;
  lastGifAttempt=millis();
  OrbitGif gif; GifLoad load;
  const bool viaPeer=peer_delivery_connected();
  if(!loadOrbitGif(state.controls,viaPeer?peer_delivery_address():bridgeAddress,
                   viaPeer?peer_delivery_token():pairingKey,networkAllowed,gif,load,gifProgress)) {
    if(networkAllowed) publish("GIF transfer interrupted · retrying");
    return;
  }
  if(xQueueSend(gifUpdates,&gif,0)!=pdTRUE) {heap_caps_free(gif.data);return;}
  snprintf(gifLoadHeader,sizeof(gifLoadHeader),"%s,%s,%lu,%lu,%d",gif.id,load.fromCache?"cache":"wifi",
      (unsigned long)load.elapsedMs,(unsigned long)load.wireBytes,load.cached?1:0);
  publish("GIF ready");
}
void pollUsage() {
  if(pendingCode.length()&&!pairDisplay()) return;
  NetworkClient client;
  HTTPClient http;
  http.setConnectTimeout(1500);http.setTimeout(1500);http.useHTTP10(true);
  const bool viaPeer=peer_delivery_connected();
  if(!http.begin(client,(viaPeer?peer_delivery_address():bridgeAddress)+"/device")) {publish("Check host address · hold to set up");return;}
  http.addHeader("Authorization","Bearer "+(viaPeer?peer_delivery_token():pairingKey));
  String identifier=WiFi.macAddress();identifier.replace(":","");identifier.toLowerCase();
  http.addHeader("X-Round-Device","round-"+identifier);
  http.addHeader("X-Orbit-Firmware",ORBIT_FIRMWARE_VERSION);
  if(!viaPeer){
    char status[86];standalone::report(status);
    http.addHeader("X-Orbit-Standalone",status);
  }
  if (!viaPeer) http.addHeader("X-Orbit-Stream", "rgb565le-192");
  char displayed[96];usage_network_presentation(displayed);
  http.addHeader("X-Orbit-Presented",displayed);
  const CanvasView cv=canvas_view();
  char report[100];
  snprintf(report,sizeof(report),"%d,%u,%u,%u,%d,%lu,%lu,%02x%02x%02x%02x%02x%02x,%u,%u,%u,%lu,%u,%u",
           cv.assigned?int(cv.side):-1,cv.fresh,cv.nearby,cv.joined,cv.rssi,(unsigned long)cv.received,
           (unsigned long)cv.launches,cv.peer[0],cv.peer[1],cv.peer[2],cv.peer[3],cv.peer[4],cv.peer[5],cv.mode,cv.gap,
           cv.swapped,(unsigned long)cv.layoutId,cv.peerLayout,cv.peerSwapped);
  http.addHeader("X-Orbit-Canvas",report);
  char angles[40];
  snprintf(angles,sizeof(angles),"%u,%d,%u,%d",cv.motion.reference,cv.motion.angle,cv.peerMotion.reference,cv.peerMotion.angle);
  http.addHeader("X-Orbit-Motion",angles);
  char art[64];
  snprintf(art,sizeof(art),"%u,%u,%lu,%d,%d",cv.work,cv.tuning,(unsigned long)cv.artRevision,cv.peerWork,cv.peerTuning);
  http.addHeader("X-Orbit-Art",art);
  char alignment[100];
  snprintf(alignment,sizeof(alignment),"%u,%u,%u,%u,%d,%d,%d,%u,%lu,%d",cv.peerAlignment,cv.alignment.visible,
           cv.peerGuide,cv.peerAligned,cv.alignment.correction.rotation[0],cv.alignment.correction.rotation[1],
           cv.alignment.correction.shift,cv.alignment.gap,(unsigned long)cv.alignmentId,cv.clockError);
  http.addHeader("X-Orbit-Alignment",alignment);
  http.addHeader("X-Orbit-Panel-Frames",String(lcd_completed_frame_count()));
  http.addHeader("X-Orbit-Panel",lcd_driver_name());
  http.addHeader("X-Orbit-GIF-Rate",String(state.controls.gifSpeed));
  http.addHeader("X-Orbit-Alerts","1");
  http.addHeader("X-Orbit-Alert-Shown",String(shownAlert.load()));
  portENTER_CRITICAL(&ackMux);
  const uint32_t finished = finishedAlert;
  const AlertFrameTiming timing = finishedTiming;
  portEXIT_CRITICAL(&ackMux);
  http.addHeader("X-Orbit-Alert-Finished",String(finished));
  if (finished && timing.frames > 1) {
    char measured[56];
    snprintf(measured,sizeof(measured),"%lu,%lu,%lu,%lu",(unsigned long)timing.frames,
        (unsigned long)timing.spanMs,(unsigned long)timing.p95Ms,(unsigned long)timing.maxMs);
    http.addHeader("X-Orbit-Alert-Timing",measured);
  }
  http.addHeader("X-Orbit-Revision",String(appliedRevision.load()));
  char asset[33];portENTER_CRITICAL(&ackMux);memcpy(asset,appliedAsset,sizeof(asset));portEXIT_CRITICAL(&ackMux);
  http.addHeader("X-Orbit-Asset",asset);
  if(gifLoadHeader[0]) http.addHeader("X-Orbit-GIF-Load",gifLoadHeader);
  const char* extraHeaders[]={"X-Orbit-Sketch","X-Orbit-Install"};
  http.collectHeaders(extraHeaders,2);
  if (!viaPeer && sketchStream) {
    portENTER_CRITICAL(&ackMux);
    const Gesture g=gesture;
    portEXIT_CRITICAL(&ackMux);
    char coords[48];
    snprintf(coords,sizeof(coords),"%d,%d,%d,%d,%d,%u",g.x,g.y,g.down,g.tiltX,g.tiltY,unsigned(g.taps));
    http.addHeader("X-Orbit-Input",coords);
  }
  int code=http.GET();
  sketchStream = false;
  streaming = false;
  if(!viaPeer && code==200 && http.hasHeader("X-Orbit-Install")) {
    const String id=http.header("X-Orbit-Install");
    const int size=http.getSize();
    if(size>0 && size<=int(sketches::maxSource) && id.length()==64 && !setupActive) {
      auto* buffer=static_cast<char*>(heap_caps_malloc(size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
      if(buffer && http.getStream().readBytes(buffer,size)==size)
        standalone::offer(id.c_str(),buffer,size,state.controls.revision);
      else heap_caps_free(buffer);
    }
    http.end();return;
  }
  // A control response is JSON and at most 4 KiB. A direct, authenticated
  // stream response always contains exactly one frame, with no flash writes.
  if (!viaPeer && code == 200 && http.getSize() == int(orbitStreamBytes)) {
    uint8_t* buffer = static_cast<uint8_t*>(heap_caps_malloc(orbitStreamBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (buffer) {
      const size_t got = http.getStream().readBytes(buffer, orbitStreamBytes);
      if (got == orbitStreamBytes && xQueueSend(streamFrames, &buffer, 0) == pdTRUE)
        { streaming = true; sketchStream = http.header("X-Orbit-Sketch")=="1"; }
      else heap_caps_free(buffer);
    }
    http.end();
    return;
  }
  if(code==200&&http.getSize()>0&&http.getSize()<=4096) {
    bool ok=decode(http.getString());http.end();
    publish(ok?"Wi-Fi connected":"Waiting for Orbit");
    if(ok)fetchGif();
  } else {
    http.end();publish(code==403?"Pair again in Orbit · hold to set up":"Computer offline · last scene");
  }
}
}

void usage_network_prepare() {
  canvas_prepare();
  usbOffers=xQueueCreate(1,sizeof(UsbOffer));
  updates=xQueueCreate(1,sizeof(UsageSnapshot));assert(updates);
  streamFrames=xQueueCreate(1,sizeof(uint8_t*));assert(streamFrames);
  gifUpdates=xQueueCreate(1,sizeof(OrbitGif));assert(gifUpdates);
}
bool orbit_take_frame(uint8_t*& pixels) {
  return xQueueReceive(streamFrames,&pixels,0)==pdTRUE;
}
bool usage_network_read(UsageSnapshot& snapshot) {return xQueueReceive(updates,&snapshot,0)==pdTRUE;}
void usage_network_alert_shown(uint32_t id) { shownAlert.store(id); }
void usage_network_alert_finished(uint32_t id, AlertFrameTiming timing) {
  portENTER_CRITICAL(&ackMux);
  finishedTiming = timing;
  finishedAlert = id;
  portEXIT_CRITICAL(&ackMux);
}
void usage_network_request_setup() {setupRequested.store(true);}
void orbit_open_setup(){openSetup.store(true);}
bool orbit_setup_active(){return setupVisible.load();}
bool orbit_usb_submit(const char* id,char* source,size_t size){
  if(!usbOffers || setupVisible || openSetup || !source || !size || size>sketches::maxSource)return false;
  UsbOffer job{};
  strlcpy(job.id,id,sizeof(job.id));job.source=source;job.size=size;
  return xQueueSend(usbOffers,&job,0)==pdTRUE;
}
bool usage_network_take_gif(OrbitGif& gif) {return xQueueReceive(gifUpdates,&gif,0)==pdTRUE;}
void usage_network_present(int face,uint32_t revision,const char* asset){
  portENTER_CRITICAL(&ackMux);presentation.face=face;presentation.revision=revision;
  ++presentation.count;strlcpy(presentation.asset,asset,sizeof(presentation.asset));portEXIT_CRITICAL(&ackMux);
}
void usage_network_presentation(char (&text)[96]){
  portENTER_CRITICAL(&ackMux);const auto p=presentation;portEXIT_CRITICAL(&ackMux);
  snprintf(text,sizeof(text),"%d,%lu,%s,%lu",p.face,(unsigned long)p.revision,p.asset,(unsigned long)p.count);
}
void usage_network_ack(uint32_t revision,const char* asset) {
  appliedRevision.store(revision);portENTER_CRITICAL(&ackMux);snprintf(appliedAsset,sizeof(appliedAsset),"%s",asset?asset:"");portEXIT_CRITICAL(&ackMux);
}
void usage_network_begin() {
  preferences.begin("round-usage",false);
  wifiName=preferences.getString("ssid","");wifiPassword=preferences.getString("password","");
  bridgeAddress=preferences.getString("bridge","");pairingKey=preferences.getString("key","");
  String home=preferences.getString("home","");
  if(!home.isEmpty()){
    auto* saved=cJSON_Parse(home.c_str());
    if(saved){
      const auto ssid=jsonString(saved,"ssid"),key=jsonString(saved,"key"),bridge=jsonString(saved,"bridge");
      if(!ssid.isEmpty()&&validKey(key)&&validBridge(bridge)){
        wifiName=ssid;wifiPassword=jsonString(saved,"pass");bridgeAddress=bridge;pairingKey=key;
      }
      cJSON_Delete(saved);
    }
  }
  String cached=preferences.getString("controls","");
  if(cached.length()){cJSON* root=cJSON_Parse(cached.c_str());if(root){decodeControls(root,state.controls);cJSON_Delete(root);}}
  hasConfig=wifiName.length()>0&&validBridge(bridgeAddress)&&validKey(pairingKey);
  const char* headers[]={"Origin","Host","Content-Length"};setupServer.collectHeaders(headers,3);
  setupServer.on("/",HTTP_GET,[]{
    if(setupServer.client().localIP()!=WiFi.softAPIP()) {setupServer.send(403,"text/plain","Join the setup Wi-Fi first.");return;}
    setupServer.sendHeader("Cache-Control","no-store");setupServer.send(200,"text/html",setupPage);
  });
  setupServer.on("/save",HTTP_POST,[]{
    String origin=setupServer.header("Origin");
    if(setupServer.client().localIP()!=WiFi.softAPIP() || (origin.length()&&origin!="http://192.168.4.1"&&origin!="http://192.168.4.1:80")) {
      setupServer.send(403,"text/plain","Open 192.168.4.1 on the setup Wi-Fi.");return;
    }
    if(setupServer.header("Content-Length").toInt()>1024) {setupServer.send(413,"text/plain","Form too large");return;}
    String ssid=setupServer.arg("ssid"),password=setupServer.arg("password"),bridge=setupServer.arg("bridge"),code=setupServer.arg("code");
    bridge.trim();while(bridge.endsWith("/"))bridge.remove(bridge.length()-1);code.trim();code.replace(" ","");
    if(ssid.length()<1||ssid.length()>32||password.length()>63||(password.length()>0&&password.length()<8)||!validBridge(bridge)||!validCode(code)) {
      setupServer.send(400,"text/plain","Check Wi-Fi name/password, local Host address (http://address:port), and the six-digit pairing code from Orbit.");return;
    }
    wifiName=ssid;wifiPassword=password;bridgeAddress=bridge;pairingKey="";pendingCode=code;
    preferences.putString("ssid",wifiName);preferences.putString("password",wifiPassword);
    preferences.putString("bridge",bridgeAddress);preferences.remove("key");
    if(preferences.isKey("home"))preferences.remove("home");
    hasConfig=true;savePending=true;
    setupServer.sendHeader("Cache-Control","no-store");
    setupServer.send(200,"text/html","<meta name='viewport' content='width=device-width'><h2>Saved. Connecting...</h2><p>Reconnect your computer to its normal Wi-Fi. The display will pair with Orbit and receive your artwork. If it stays in setup, return here to check the Wi-Fi details.</p>");
  });
  WiFi.persistent(false);WiFi.mode(WIFI_STA);
  // A first boot and an offline restart must both leave the sketch surface
  // available. Only a user gesture or ORBIT SETUP opens the Wi-Fi portal.
  if(hasConfig) connectWifi();
  else publish("Ready for USB");
  standalone::begin(state.controls.revision);
  if(hasConfig||canvas_view().assigned)fetchGif(false);
  canvas_start();
}
void usage_network_loop() {
  standalone::tick(state.controls.revision);
  // Only the network task owns the install prompt and current revision.
  UsbOffer job;
  if(usbOffers && xQueueReceive(usbOffers,&job,0)==pdTRUE){
    if(setupActive || openSetup || setupRequested)heap_caps_free(job.source);
    else standalone::offer(job.id,job.source,job.size,state.controls.revision);
  }
  uint32_t now=millis();
  if(runHomeTrial())return;
  if(openSetup.exchange(false) && !setupActive)startSetup();
  if(canvas_take_enrollment()&&setupActive&&!hasConfig) stopSetup();
  if(setupRequested.exchange(false)) {
    if(setupActive) stopSetup();
    else startSetup();
  }
  if(setupActive) setupServer.handleClient();
  if(savePending) {savePending=false;connectWifi();return;}
  if(!setupActive)peer_delivery_tick(canvas_view(),hasConfig,bridgeAddress,pairingKey);
  now=millis();
  if(pendingControls.length()&&uint32_t(now-controlsChangedAt)>2000){preferences.putString("controls",pendingControls);pendingControls="";}
  if(WiFi.status()==WL_CONNECTED) {
    if(!connectedSince) connectedSince=now;
    if(setupActive&&hasConfig&&closeSetupOnConnect&&uint32_t(now-connectedSince)>5000)stopSetup();
    if(!setupActive&&uint32_t(now-lastPoll)>=(streaming ? 100 : 350)) {lastPoll=now;pollUsage();}
  } else {
    connectedSince=0;
    // A saved display retries quietly. Only an explicit hold opens the portal.
    if(hasConfig&&uint32_t(now-lastConnect)>20000) connectWifi();
  }
  if(setupActive&&hasConfig&&uint32_t(millis()-setupSince)>600000) {
    stopSetup();publish("Wi-Fi unavailable · hold to set up");
  }
}


void orbit_sketch_input(int x,int y,bool down,int tiltX,int tiltY,uint16_t taps) {
  portENTER_CRITICAL(&ackMux);
  gesture={x,y,int(down),tiltX,tiltY,taps};
  portEXIT_CRITICAL(&ackMux);
}
