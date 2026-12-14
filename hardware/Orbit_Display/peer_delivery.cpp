#include "peer_delivery.h"
#include <HTTPClient.h>
#include <WebServer.h>
#include <WiFi.h>
#include <cJSON.h>
#include <atomic>
#include <Preferences.h>
#include <esp_random.h>

namespace {
constexpr uint16_t port=18766;
const char* const forwarded[]={
  "X-Orbit-Firmware","X-Orbit-Canvas","X-Orbit-Motion","X-Orbit-Art","X-Orbit-Alignment",
  "X-Orbit-Panel-Frames","X-Orbit-Panel","X-Orbit-GIF-Rate","X-Orbit-Alerts",
  "X-Orbit-Alert-Shown","X-Orbit-Alert-Finished","X-Orbit-Alert-Timing","X-Orbit-Revision",
  "X-Orbit-Asset","X-Orbit-GIF-Load","X-Orbit-Presented","X-Orbit-GIF"
};
struct Route {
  char bridge[65]{},key[65]{},token[33]{},device[19]{};
  bool enabled=false;
};
portMUX_TYPE routeLock=portMUX_INITIALIZER_UNLOCKED;
Route activeRoute{};
Route readRoute(){
  portENTER_CRITICAL(&routeLock);Route route=activeRoute;portEXIT_CRITICAL(&routeLock);
  return route;
}
void setRoute(const Route& route){
  portENTER_CRITICAL(&routeLock);activeRoute=route;portEXIT_CRITICAL(&routeLock);
}
bool hosting=false,joining=false;
char profile[65]{};
uint32_t lastAttempt=0;
TaskHandle_t serverTask=nullptr;
std::atomic<uint32_t> requests{0};
std::atomic<int> result{0};
String networkName(const uint8_t mac[6]){
  char ssid[28];snprintf(ssid,sizeof(ssid),"Orbit-Link-%02X%02X%02X",mac[3],mac[4],mac[5]);
  return String(ssid);
}
bool assetId(const String& id){
  if(id.length()!=32)return false;
  for(char c:id)if(!isxdigit(static_cast<unsigned char>(c)))return false;
  return true;
}
String newChallenge(){
  uint8_t bytes[16];esp_fill_random(bytes,sizeof(bytes));
  char value[33];for(unsigned i=0;i<sizeof(bytes);++i)snprintf(value+i*2,3,"%02x",bytes[i]);
  return String(value);
}
const char* field(cJSON* node,const char* name){
  auto* value=cJSON_GetObjectItemCaseSensitive(node,name);
  return cJSON_IsString(value)?value->valuestring:"";
}
// Only the original board opens its Wi-Fi preferences. The Mac signs a short-lived
// permission for one specific companion and never receives the Wi-Fi password.
bool addHomeNetwork(cJSON* root,const Route& route,const String& challenge){
  auto* offer=cJSON_GetObjectItemCaseSensitive(root,"homeOffer");
  const char *ticket=field(offer,"ticket"),*proof=field(offer,"proof");
  if(!assetId(ticket)||challenge.isEmpty())return false;
  String sender=WiFi.macAddress();sender.replace(":","");sender.toLowerCase();
  String message=sender+"|"+String(route.device+6)+"|"+challenge+"|"+ticket;
  if(!canvas_verify_home(message.c_str(),proof))return false;
  Preferences prefs;if(!prefs.begin("round-usage",true))return false;
  String ssid=prefs.getString("ssid",""),password=prefs.getString("password","");
  String stored=prefs.getString("home","");
  if(stored.length()){
    auto* saved=cJSON_Parse(stored.c_str());
    if(saved){ssid=field(saved,"ssid");password=field(saved,"pass");cJSON_Delete(saved);}
  }
  prefs.end();
  if(ssid.isEmpty()||ssid.length()>32||password.length()>63)return false;
  auto* home=cJSON_AddObjectToObject(root,"homeNetwork");
  return home && cJSON_AddStringToObject(home,"ssid",ssid.c_str()) && cJSON_AddStringToObject(home,"pass",password.c_str()) &&
         cJSON_AddStringToObject(home,"bridge",route.bridge) && cJSON_AddStringToObject(home,"device",route.device+6) &&
         cJSON_AddStringToObject(home,"ticket",ticket);
}
void serve(void*){
  WebServer server(port);
  const size_t count=sizeof(forwarded)/sizeof(forwarded[0]);
  const char* names[count+2];
  for(size_t i=0;i<count;++i)names[i]=forwarded[i];
  names[count]="Authorization";names[count+1]="X-Round-Device";
  server.collectHeaders(names,count+2);
  String allowedAsset, grantedDevice, grantedToken, challenge;
  uint32_t challengeAt=0;
  server.onNotFound([&]{
    const Route route=readRoute();
    ++requests;
    const int denied=!route.enabled?1:!route.device[0]?2:server.method()!=HTTP_GET?3:
                     server.client().localIP()!=WiFi.softAPIP()?4:
                     server.header("Authorization")!=String("Bearer ")+route.token?5:0;
    if(denied){
      result.store(denied);
      server.send(403,"text/plain","Pair the two Orbit displays.");return;
    }
    if(grantedDevice!=route.device||grantedToken!=route.token){
      allowedAsset="";challenge="";grantedDevice=route.device;grantedToken=route.token;
    }
    const String path=server.uri();
    const bool device=path=="/device";
    if((device && server.header("X-Round-Device")!=route.device) ||
       (!device && (!assetId(allowedAsset)||path!=String("/asset/")+allowedAsset))){
      result.store(device?6:7);
      server.send(404,"text/plain","Unknown display resource.");return;
    }
    NetworkClient client;HTTPClient upstream;
    upstream.useHTTP10(true);upstream.setConnectTimeout(1500);upstream.setTimeout(device?2200:10000);
    if(!upstream.begin(client,String(route.bridge)+path)){result.store(8);server.send(503,"text/plain","Orbit offline");return;}
    upstream.addHeader("Authorization",String("Bearer ")+route.key);
    if(device) {
      upstream.addHeader("X-Round-Device",route.device);
      upstream.addHeader("X-Orbit-Delivery","peer");
      if(challenge.isEmpty()||uint32_t(millis()-challengeAt)>90000){
        challenge=newChallenge();challengeAt=millis();
      }
      upstream.addHeader("X-Orbit-Invite",challenge);
    }
    for(const char* name:forwarded)if(server.hasHeader(name))upstream.addHeader(name,server.header(name));
    const int code=upstream.GET(), size=upstream.getSize();
    result.store(code);
    if(code!=200 || size<=0 || size>(device?4096:5310000)){
      server.send(503,"text/plain","Waiting for Orbit");return;
    }
    if(device){
      String body=upstream.getString();
      if(body.length()!=size){server.send(503,"text/plain","Retry");return;}
      cJSON* root=cJSON_Parse(body.c_str());
      auto* controls=cJSON_GetObjectItemCaseSensitive(root,"controls");
      auto* asset=cJSON_GetObjectItemCaseSensitive(controls,"asset");
      allowedAsset=cJSON_IsString(asset)?asset->valuestring:"";
      if(cJSON_HasObjectItem(root,"homeOffer")){
        const bool shared=addHomeNetwork(root,route,challenge);
        cJSON_DeleteItemFromObjectCaseSensitive(root,"homeOffer");
        if(!shared)cJSON_DeleteItemFromObjectCaseSensitive(root,"homeNetwork");
        char* encoded=cJSON_PrintUnformatted(root);
        if(!encoded){cJSON_Delete(root);server.send(503,"text/plain","Retry");return;}
        body=encoded;cJSON_free(encoded);
        if(shared)challenge="";
      }
      cJSON_Delete(root);
      server.send(200,"application/json",body);
    }else{
      server.setContentLength(size);server.send(200,"application/octet-stream","");
      upstream.writeToStream(&server.client());
    }
  });
  bool running=false;
  for(;;){
    const bool enabled=readRoute().enabled;
    if(enabled&&!running){server.begin();running=true;}
    if(!enabled&&running){server.stop();allowedAsset="";challenge="";running=false;}
    if(running)server.handleClient();
    vTaskDelay(pdMS_TO_TICKS(running?3:90));
  }
}
}

void peer_delivery_stop(){
  canvas_relay_ready(false);setRoute({});
  if(hosting)WiFi.softAPdisconnect(true);
  if(joining)WiFi.disconnect(false,false);
  hosting=false;joining=false;lastAttempt=0;profile[0]=0;
}
void peer_delivery_tick(const CanvasView& cv,bool homeConfigured,const String& bridge,const String& pairingKey){
  canvas_home_ready(homeConfigured&&WiFi.status()==WL_CONNECTED);
  char secret[65]{};
  if(!cv.assigned || !canvas_delivery_secret(secret)){
    if(hosting||joining)peer_delivery_stop();
    return;
  }
  if(profile[0] && strcmp(profile,secret))peer_delivery_stop();
  const uint32_t now=millis();
  if(cv.side==0 && homeConfigured && WiFi.status()==WL_CONNECTED){
    if(cv.fresh&&cv.peerHome){if(hosting)peer_delivery_stop();return;}
    if(!hosting){
      if(lastAttempt && now-lastAttempt<5000)return;
      lastAttempt=now;
      uint8_t mac[6];WiFi.macAddress(mac);
      const String password=String(secret).substring(0,32);
      IPAddress ap(192,168,WiFi.localIP()[2]==244?245:244,1);
      if(!WiFi.mode(WIFI_AP_STA)||!WiFi.softAPConfig(ap,ap,IPAddress(255,255,255,0))||
         !WiFi.softAP(networkName(mac).c_str(),password.c_str(),WiFi.channel(),0,1))return;
      if(!serverTask && xTaskCreate(serve,"Orbit peer delivery",8192,nullptr,1,&serverTask)!=pdPASS){
        WiFi.softAPdisconnect(true);return;
      }
      hosting=true;strlcpy(profile,secret,sizeof(profile));
    }
    Route route;
    strlcpy(route.bridge,bridge.c_str(),sizeof(route.bridge));strlcpy(route.key,pairingKey.c_str(),sizeof(route.key));
    strlcpy(route.token,secret+32,sizeof(route.token));
    if(cv.fresh)snprintf(route.device,sizeof(route.device),"round-%02x%02x%02x%02x%02x%02x",
                          cv.peer[0],cv.peer[1],cv.peer[2],cv.peer[3],cv.peer[4],cv.peer[5]);
    route.enabled=true;setRoute(route);canvas_relay_ready(true);
  }else if(cv.side==1&&!homeConfigured){
    if(hosting)peer_delivery_stop();
    if(cv.fresh && cv.peerRelay && WiFi.status()!=WL_CONNECTED && (!lastAttempt||now-lastAttempt>=8000)){
      lastAttempt=now;strlcpy(profile,secret,sizeof(profile));joining=true;
      WiFi.setAutoReconnect(false);
      WiFi.begin(networkName(cv.peer).c_str(),String(secret).substring(0,32).c_str(),cv.channel);
    }
  }else if(hosting||joining)peer_delivery_stop();
}
bool peer_delivery_connected(){return joining&&WiFi.status()==WL_CONNECTED;}
String peer_delivery_address(){return String("http://")+WiFi.gatewayIP().toString()+":"+String(port);}
String peer_delivery_token(){return String(profile+32);}
void peer_delivery_status(char (&out)[112]){
  const auto cv=canvas_view();
  snprintf(out,sizeof(out),"\"hosting\":%u,\"stations\":%u,\"requests\":%lu,\"result\":%d,\"peerRelay\":%u",
           readRoute().enabled,WiFi.softAPgetStationNum(),(unsigned long)requests.load(),result.load(),cv.peerRelay);
}
