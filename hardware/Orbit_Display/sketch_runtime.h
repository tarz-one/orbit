#pragma once
#include <stdint.h>
#include <stddef.h>

namespace sketches {
constexpr size_t maxSource = 16384, side = 192, bytes = side*side*2;
struct Input {
    double time=0, dt=0, x=96, y=96;
    bool pressed=false, tap=false;
    double tiltX=0, tiltY=0;
};
class Runtime {
    struct Core;
    Core* core=nullptr;
public:
    Runtime() = default;
    ~Runtime();
    Runtime(const Runtime&)=delete;
    Runtime& operator=(const Runtime&)=delete;
    bool start(const char* code, size_t size);
    bool draw(const Input& input, uint16_t* out);
    void stop();
};
}
