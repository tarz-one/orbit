// POSIX test adapter. Use real files and JS, simulated queues, clock and NVS.
#pragma once
#include "standalone.h"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <mutex>
#include <thread>
#include <vector>
#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/sha.h>
#endif
struct String;
constexpr int MALLOC_CAP_SPIRAM=1,MALLOC_CAP_8BIT=2,ESP_RST_PANIC=1,
    ESP_RST_INT_WDT=2,ESP_RST_TASK_WDT=3,ESP_RST_WDT=4;
inline int esp_reset_reason(){return std::getenv("ORBIT_TEST_PANIC")?1:0;}
inline void* heap_caps_malloc(size_t n,int){return std::malloc(n);}
inline void heap_caps_free(void* p){std::free(p);}
inline int mbedtls_sha256(const uint8_t* data,size_t n,uint8_t* hash,int){
#ifdef __APPLE__
    CC_SHA256(data,CC_LONG(n),hash);
#else
    SHA256(data,n,hash);
#endif
    return 0;
}
inline std::atomic<uint32_t> extra{0};
inline uint32_t millis(){
    using namespace std::chrono;
    return uint32_t(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count())+extra;
}
inline bool orbitStorageReady(){
    // Both a confirmed install and a boot restore must pause scene rendering
    // before the worker starts loading the sketch.
    assert(standalone::starting());
    return true;
}
constexpr auto FILE_WRITE=std::ios::binary|std::ios::out|std::ios::trunc;
constexpr auto FILE_READ=std::ios::binary|std::ios::in;
struct File {
    std::fstream v;
    explicit operator bool(){return bool(v);}
    int size(){v.seekg(0,std::ios::end);int n=v.tellg();v.seekg(0);return n;}
    int readBytes(char* p,size_t n){return v.read(p,n)?n:0;}
    int write(uint8_t* p,size_t n){return v.write((char*)p,n)?n:0;}
    void close(){v.close();}
};
inline struct Disk {
    File open(const char* path,std::ios::openmode mode){
        assert(path[0]=='/');
        return File{std::fstream(path+1,mode)};
    }
} FFat;
struct Preferences {
    bool begin(const char*,bool){return true;}
    size_t getBytesLength(const char* path){
        std::ifstream f(path,std::ios::binary|std::ios::ate);
        return f?size_t(f.tellg()):0;
    }
    size_t getBytes(const char* path,void* p,size_t n){
        return std::ifstream(path,std::ios::binary).read((char*)p,n)?n:0;
    }
    size_t putBytes(const char* path,const void* p,size_t n){
        return std::ofstream(path,std::ios::binary).write((const char*)p,n)?n:0;
    }
    void remove(const char* path){std::remove(path);}
    void end(){}
};
using portMUX_TYPE=std::mutex;
#define portMUX_INITIALIZER_UNLOCKED {}
#define portENTER_CRITICAL(m) (m)->lock()
#define portEXIT_CRITICAL(m) (m)->unlock()
using TaskHandle_t=std::thread*;
inline void xTaskCreatePinnedToCore(void (*f)(void*),const char*,int,void*,int,TaskHandle_t* task,int){
    *task=new std::thread(f,nullptr);
}
inline int pdMS_TO_TICKS(int n){return n;}
inline void vTaskDelay(int n){std::this_thread::sleep_for(std::chrono::milliseconds(n));}
constexpr int pdTRUE=1;
struct Queue {
    std::mutex lock;
    bool full=false;
    std::vector<uint8_t> data;
};
using QueueHandle_t=Queue*;
inline Queue* xQueueCreate(int,size_t n){auto q=new Queue;q->data.resize(n);return q;}
inline int store(Queue* q,const void* p,bool replace){
    std::lock_guard<std::mutex> hold(q->lock);
    if(q->full && !replace)return 0;
    std::memcpy(q->data.data(),p,q->data.size());q->full=true;
    return 1;
}
inline int xQueueSend(Queue* q,const void* p,int){return store(q,p,false);}
inline int xQueueOverwrite(Queue* q,const void* p){return store(q,p,true);}
inline int pop(Queue* q,void* p,bool take){
    std::lock_guard<std::mutex> hold(q->lock);
    if(!q->full)return 0;
    std::memcpy(p,q->data.data(),q->data.size());
    if(take)q->full=false;
    return 1;
}
inline int xQueueReceive(Queue* q,void* p,int ticks){
    if(pop(q,p,true))return 1;
    if(ticks)vTaskDelay(ticks);
    return 0;
}
inline int xQueuePeek(Queue* q,void* p,int){return pop(q,p,false);}
