#include "sketch_runtime.h"
#include <fstream>
#include <iostream>
#include <cassert>
#include <cstring>
#include <algorithm>

int main(int count,char** files){
    sketches::Runtime vm;
    sketches::Input in;
    static uint16_t pixels[192*192];
    for(int k=1;k<count;k++){
        std::ifstream file(files[k]);
        std::string source((std::istreambuf_iterator<char>(file)),{});
        assert(vm.start(source.c_str(),source.size()));
        for(int j=0;j<30;j++){
            in={j*.066,.066,70.,120.,j>8 && j<15,j==9,.2,-.3};
            assert(vm.draw(in,pixels));
        }
        if(const char* out=std::getenv("ORBIT_RASTERS")){
            std::ofstream frame(std::string(out)+"/"+std::to_string(k)+".raw",std::ios::binary);
            frame.write(reinterpret_cast<const char*>(pixels),sizeof(pixels));
            assert(frame.good());
        }
        std::cout<<files[k]<<" rendered"<<std::endl;
    }
    const char* simple="if(input.tap)state.t=true;ctx.fillStyle=state.t?'#00ff00':'#ff0000';ctx.fillRect(input.x,input.y,8,8);";
    assert(vm.start(simple,std::strlen(simple)));
    in={};assert(vm.draw(in,pixels)); assert(pixels[96*192+96]==0xf800);
    in.tap=true; in.x=42;assert(vm.draw(in,pixels));assert(pixels[96*192+42]==0x07e0);
    in.tap=false;assert(vm.draw(in,pixels));assert(pixels[96*192+42]==0x07e0);
    assert(vm.start(simple,std::strlen(simple)));
    assert(vm.draw(in,pixels));assert(pixels[96*192+42]==0xf800);
    assert(!vm.start("if(",3));
    assert(!vm.start("a",sketches::maxSource+1));
    for(auto source:{"while(true){}","ctx.fillRect(NaN,0,1,1)","fetch('invalid')",
                     "const b=new ArrayBuffer(2000000);ctx.fillRect(1,2,3,4)",
                     "for(let i=0;i<40;i++)ctx.fillRect(0,0,192,192)",
                     "function f(){f()} f()","ctx.fillText(input.data.label,20,20)"}){
        assert(vm.start(source,std::strlen(source)));
        assert(!vm.draw(in,pixels));
    }
    assert(vm.start(simple,std::strlen(simple)) && vm.draw(in,pixels));
    std::cout<<"Input, state, restart, limits and failure recovery passed.\n";
}
