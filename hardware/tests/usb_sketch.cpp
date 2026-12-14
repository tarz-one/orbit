#include "usb_sketch.h"
#include <cassert>
#include <cstdio>
#include <string>
static char* allocate(size_t n){return static_cast<char*>(malloc(n));}
static std::string digest(64,'a');
static unsigned count=0;
static bool deliver(const char* id,char* data,size_t len){
    assert(id==digest && len==4 && !strcmp(data,"test"));
    ++count;
    free(data);
    return true;
}
int main(){
    UsbSketch u;
    uint32_t now=0xfffffff0;
    auto send=[&](const std::string& line){
        return u.receive(line.c_str(),now++,allocate,free,deliver);
    };
    assert(!send("BEGIN 100000 "+digest));
    assert(!send("BEGIN 16385 "+digest));
    assert(!send("BEGIN 0 "+digest));
    assert(!send("BEGIN 4 1234"));
    assert(!send("BEGIN 4 "+std::string(64,'z')));
    assert(!send("DATA 0 74"));
    assert(send("BEGIN 4 "+digest));
    assert(!send("DATA 1 74"));
    assert(!send("DATA 0 7"));
    assert(!send("DATA 0 00"));
    assert(!send("DATA 0 zz"));
    assert(send("DATA 0 7465") && u.offset()==2);
    assert(send("DATA 0 7465") && u.offset()==2);
    assert(!send("DATA 0 74ff"));
    assert(!send("SAVE "+digest));
    assert(!send("DATA 2 737474"));
    assert(send("DATA 2 7374"));
    assert(!send("SAVE "+std::string(64,'b')));
    assert(count==0);
    assert(send("SAVE "+digest));
    assert(count==1 && !send("SAVE "+digest));
    assert(send("BEGIN 4 "+digest));
    now+=16000;
    assert(!send("DATA 0 74657374"));
    assert(!send("SAVE "+digest));
    assert(count==1);
    puts("USB transfer, limits, retries and expiry passed");
}
