#pragma once
#include <stdint.h>
#include <stddef.h>

namespace standalone {
void begin(uint32_t revision);
void tick(uint32_t revision);
void offer(const char* id, char* source, size_t size, uint32_t revision);
void report(char (&out)[86]);
const char* diagnostic();
bool prompt(char (&code)[7]);
void approve();
void leave();
bool starting();
bool playing();
void input(float x,float y,float tiltX,float tiltY,bool pressed,uint16_t taps);
bool take(uint8_t*& pixels);
}
