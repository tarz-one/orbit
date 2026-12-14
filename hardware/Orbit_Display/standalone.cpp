#include "standalone.h"
#include "sketch_runtime.h"
#include "gif_transfer.h"
#include <Arduino.h>
#include <Preferences.h>
#include <FFat.h>
#include <atomic>
#include <algorithm>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <mbedtls/sha256.h>

namespace standalone {
namespace {
struct Record { char id[65]; uint8_t slot; };
struct Job {
    Record record{};
    char* source=nullptr;
    size_t length=0;
    uint32_t generation=0;
};
struct Sample {
    float x=233,y=233,tiltX=0,tiltY=0;
    bool pressed=false;
    uint16_t taps=0;
};
QueueHandle_t jobs=nullptr,frames=nullptr,samples=nullptr;
TaskHandle_t task=nullptr;
std::atomic<const char*> detail{"idle"};
#ifdef ESP_PLATFORM
// The stack must remain accessible while writing flash. Reserve it in internal
// RAM before LVGL, Wi-Fi and media buffers can fragment the heap.
alignas(16) StackType_t workerStack[32768 / sizeof(StackType_t)];
StaticTask_t workerControl;
#endif
std::atomic<bool> active{false}, exitRequested{false}, confirmed{false}, busy{false};
std::atomic<uint32_t> generation{0};
portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;
char status[86]="idle", code[7]={};
Job waiting;
uint32_t offerAt=0, anchor=0;
constexpr char paths[][32]={"/orbit-gif-v1/sketch-a.js","/orbit-gif-v1/sketch-b.js"};
constexpr char last[]="saved";
void notice(const char* word,const char* id="") {
    char message[86]={};
    snprintf(message,sizeof(message),"%s%s%s",word,*id?",":"",id);
    portENTER_CRITICAL(&guard);
    memcpy(status,message,sizeof(status));
    portEXIT_CRITICAL(&guard);
}
void promptCode(const char* id) {
    portENTER_CRITICAL(&guard);
    memcpy(code,id,6); code[6]=0;
    portEXIT_CRITICAL(&guard);
}
bool matches(const Job& job) {
    if(!job.source || !job.length || job.length>sketches::maxSource || job.record.id[64])return false;
    uint8_t digest[32];
    if(mbedtls_sha256(reinterpret_cast<const uint8_t*>(job.source),job.length,digest,0)!=0)return false;
    const char* hex="0123456789abcdef";
    for(int i=0;i<32;i++)
        if(job.record.id[i*2]!=hex[digest[i]>>4]||job.record.id[i*2+1]!=hex[digest[i]&15])return false;
    return true;
}
bool readFile(Job& job) {
    File f=FFat.open(paths[job.record.slot],FILE_READ);
    if(!f||!f.size()||f.size()>sketches::maxSource)return false;
    job.length=f.size();
    job.source=static_cast<char*>(heap_caps_malloc(job.length,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
    return job.source && f.readBytes(job.source,job.length)==job.length && matches(job);
}
bool commit(Job& job,Preferences& prefs) {
    // Write and re-read the inactive slot before publishing one NVS record.
    Record old{};
    if(prefs.getBytesLength(last)==sizeof(old))prefs.getBytes(last,&old,sizeof(old));
    job.record.slot=old.slot==1?0:1;
    File f=FFat.open(paths[job.record.slot],FILE_WRITE);
    if(!f||f.write(reinterpret_cast<uint8_t*>(job.source),job.length)!=job.length)return false;
    f.close();
    Job verify{job.record};
    bool ok=readFile(verify);
    heap_caps_free(verify.source);
    return ok && job.generation==generation && prefs.putBytes(last,&job.record,sizeof(Record))==sizeof(Record);
}
void worker(void*) {
    Preferences prefs;
    const bool ready=prefs.begin("orbit-sketch",false);
    sketches::Runtime vm;
    Job job;
    Sample sample;
    uint16_t lastTap=0;
    uint32_t previous=0,epoch=0;
    bool running=false;
    for(;;) {
        if(running && generation!=job.generation){
            vm.stop();running=false;active=false;busy=false;
            if(ready)prefs.remove(last);
        }
        Job request;
        if(xQueueReceive(jobs,&request,running?0:pdMS_TO_TICKS(80))==pdTRUE) {
            active=false; running=false; vm.stop();
            job=request;
            bool restoring=!job.source;
            bool valid=ready && (restoring?readFile(job):matches(job));
            notice("testing",job.record.id);
            detail=ready?"source":"preferences";
            bool ok=valid && job.generation==generation;
            if(ok){detail="runtime";ok=vm.start(job.source,job.length);}
            // Test initial frames before replacing a known-good saved program.
            auto* trial=static_cast<uint16_t*>(heap_caps_malloc(sketches::bytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
            if(ok){detail=trial?"draw":"pixels";ok=trial && vm.draw({},trial) && vm.draw({.05,.05},trial);}
            heap_caps_free(trial);
            if(ok && !restoring){detail="save";ok=commit(job,prefs);}
            heap_caps_free(job.source);job.source=nullptr;
            if(ok && job.generation==generation) {
                running=true;
                xQueuePeek(samples,&sample,0);
                lastTap=sample.taps;
                epoch=previous=millis();
            } else {
                vm.stop();
                if(ready && (restoring||job.generation!=generation))prefs.remove(last);
                notice("failed",job.record.id);
                busy=false;
            }
        }
        if(!running)continue;
        const uint32_t now=millis();
        xQueuePeek(samples,&sample,0);
        sketches::Input in{.05+uint32_t(now-epoch)*.001,std::min(.1,uint32_t(now-previous)*.001),
            sample.x*191./465,sample.y*191./465,sample.pressed,sample.taps!=lastTap,
            std::clamp(sample.tiltX,-1.f,1.f),std::clamp(sample.tiltY,-1.f,1.f)};
        previous=now;lastTap=sample.taps;
        auto* buffer=static_cast<uint8_t*>(heap_caps_malloc(sketches::bytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
        detail="frame";
        if(!buffer || !vm.draw(in,reinterpret_cast<uint16_t*>(buffer))) {
            heap_caps_free(buffer);vm.stop();prefs.remove(last);
            running=false;active=false;notice("failed",job.record.id);busy=false;
            continue;
        }
        if(generation!=job.generation || xQueueSend(frames,&buffer,0)!=pdTRUE) {
            heap_caps_free(buffer);
        } else if(!active.exchange(true)) {
            notice("running",job.record.id);
        }
        if(active)busy=false;
        const uint32_t elapsed=millis()-now;
        vTaskDelay(pdMS_TO_TICKS(elapsed<55?55-elapsed:5)+1);
    }
}
void start(Job job,uint32_t revision) {
    anchor=revision; job.generation=generation;
    busy=true;
    notice("testing",job.record.id);
    if(!task && jobs && frames && samples) {
#ifdef ESP_PLATFORM
        task=xTaskCreateStaticPinnedToCore(worker,"orbit-js",sizeof(workerStack),nullptr,
                                           1,workerStack,&workerControl,1);
#else
        xTaskCreatePinnedToCore(worker,"orbit-js",32768,nullptr,1,&task,1);
#endif
    }
    detail=task?"filesystem":"task";
    const bool ready=task && orbitStorageReady();
    if(ready)detail="queue";
    if(!ready || xQueueSend(jobs,&job,0)!=pdTRUE) {
        heap_caps_free(job.source);notice("storage",job.record.id);busy=false;
    }
}
}
void begin(uint32_t revision) {
    jobs=xQueueCreate(1,sizeof(Job));frames=xQueueCreate(1,sizeof(uint8_t*));samples=xQueueCreate(1,sizeof(Sample));
    Preferences prefs;
    if(!prefs.begin("orbit-sketch",false))return;
    Job job;
    if(prefs.getBytesLength(last)!=sizeof(Record) ||
       prefs.getBytes(last,&job.record,sizeof(Record))!=sizeof(Record) ||
       job.record.slot>1 || job.record.id[64])return;
    // Never enter a restart loop after a panic or watchdog reset.
    const auto reason=esp_reset_reason();
    if(reason==ESP_RST_PANIC||reason==ESP_RST_INT_WDT||reason==ESP_RST_TASK_WDT||reason==ESP_RST_WDT) {
        prefs.remove(last);notice("failed",job.record.id);return;
    }
    prefs.end();
    start(job,revision);
}
void offer(const char* id,char* source,size_t size,uint32_t revision) {
    if(!source || strlen(id)!=64 || strspn(id,"0123456789abcdef")!=64 || busy || waiting.source){heap_caps_free(source);return;}
    Job candidate{};
    memcpy(candidate.record.id,id,64);
    candidate.source=source;candidate.length=size;
    if(!matches(candidate)){heap_caps_free(source);notice("failed",id);return;}
    waiting=candidate;offerAt=millis();anchor=revision;
    confirmed=false;promptCode(id);notice("confirm",id);
}
void tick(uint32_t revision) {
    bool stop=exitRequested.exchange(false) || ((active || busy || waiting.source) && revision!=anchor);
    if(stop) {
        ++generation;
        active=false;notice("idle");
    }
    if(!waiting.source)return;
    if(stop || uint32_t(millis()-offerAt)>45000) {
        heap_caps_free(waiting.source);notice("expired",waiting.record.id);
    } else if(confirmed.exchange(false)) {
        start(waiting,revision);
    } else return;
    waiting={};promptCode("      ");
}
const char* diagnostic(){return detail.load();}
void report(char (&out)[86]) {
    portENTER_CRITICAL(&guard);memcpy(out,status,sizeof(status));portEXIT_CRITICAL(&guard);
}
bool prompt(char (&out)[7]){
    portENTER_CRITICAL(&guard);memcpy(out,code,sizeof(code));portEXIT_CRITICAL(&guard);
    return out[0] && out[0]!=' ';
}
void approve(){confirmed=true;}
void leave(){exitRequested=true;}
bool starting(){return busy.load();}
bool playing(){return active;}
void input(float x,float y,float tiltX,float tiltY,bool pressed,uint16_t taps) {
    Sample s{x,y,tiltX,tiltY,pressed,taps};
    if(samples)xQueueOverwrite(samples,&s);
}
bool take(uint8_t*& pixels) {
    return frames && xQueueReceive(frames,&pixels,0)==pdTRUE;
}
}
