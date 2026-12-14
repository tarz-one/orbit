#pragma once
#include "sketch_runtime.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// One transfer per USB port. Never interpret input here. The same SHA-256,
// physical confirmation, runtime and storage checks as Wi-Fi run in offer().
class UsbSketch {
    char digest[65]{};
    char* data = nullptr;
    unsigned total = 0, used = 0;
    uint32_t touched = 0;
    static int hex(char c) {
        if(c>='0' && c<='9') return c-'0';
        if(c>='a' && c<='f') return c-'a'+10;
        return -1;
    }
    static bool number(const char*& s,unsigned& out) {
        if(*s<'0' || *s>'9') return false;
        out=0;
        for(int n=0; *s>='0' && *s<='9'; ++n) {
            if(n>=5) return false;
            out=out*10+(*s++-'0');
        }
        return *s++==' ';
    }
public:
    using Allocate = char* (*)(size_t);
    using Release = void (*)(void*);
    using Submit = bool (*)(const char*, char*, size_t);
    unsigned offset() const { return used; }
    void expire(uint32_t now,Release release) {
        if(data && uint32_t(now-touched)>15000) {
            release(data);
            data=nullptr; used=total=0;
        }
    }
    bool receive(const char* line,uint32_t now,Allocate allocate,Release release,Submit submit) {
        expire(now,release);
        unsigned n;
        if(!strncmp(line,"BEGIN ",6)) {
            line+=6;
            if(!number(line,n) || !n || n>sketches::maxSource ||
               strlen(line)!=64 || strspn(line,"0123456789abcdef")!=64) return false;
            if(data)release(data);
            data=allocate(n+1);
            total=n; used=0; touched=now;
            memcpy(digest,line,65);
            return data!=nullptr;
        }
        if(!data) return false;
        if(!strncmp(line,"DATA ",5)) {
            line+=5;
            if(!number(line,n) || n>used) return false;
            const size_t len=strlen(line);
            if(!len || len>80 || len%2 || n+len/2>total) return false;
            for(size_t i=0;i<len;i+=2) {
                int a=hex(line[i]), b=hex(line[i+1]);
                if(a<0 || b<0) return false;
                const char c=char(a*16+b);
                if(!c || (n<used && data[n]!=c)) return false;
                data[n++]=c;
            }
            if(n>used) used=n;
            touched=now;
            return true;
        }
        if(strncmp(line,"SAVE ",5) || strcmp(line+5,digest) || used!=total)return false;
        data[total]=0;
        if(!submit(digest,data,used)) return false;
        data=nullptr; used=total=0;
        return true;
    }
};
