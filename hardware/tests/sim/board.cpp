#include "platform.h"
#include "standalone.h"
#include "sketch_runtime.h"

std::string status(){char buf[86];standalone::report(buf);return buf;}
void waitFor(const std::string& phase){
    for(int i=0;i<300;i++){
        if(status().find(phase)==0 && !standalone::starting())return;
        vTaskDelay(10);
    }
    std::cerr<<"Expected "<<phase<<", got "<<status()<<", starting="<<standalone::starting()<<std::endl;std::abort();
}
void pixels(uint16_t expected){
    for(int i=0;i<100;i++){
        uint8_t* p=nullptr;
        if(standalone::take(p)){
            uint16_t v=*reinterpret_cast<uint16_t*>(p);
            heap_caps_free(p);
            if(v==expected)return;
        }
        vTaskDelay(12);
    }
    std::abort();
}
std::string send(const char* source,bool corrupted=false){
    uint8_t hash[32];char id[65];
    mbedtls_sha256(reinterpret_cast<const uint8_t*>(source),strlen(source),hash,0);
    for(int i=0;i<32;i++)snprintf(id+2*i,3,"%02x",hash[i]);
    auto* copy=strdup(source);
    if(corrupted)copy[0]^=1;
    standalone::offer(id,copy,strlen(source),7);
    if(!corrupted){
        char code[7];
        assert(!standalone::starting());
        assert(standalone::prompt(code));
        assert(std::string(id).substr(0,6)==code);
        assert(status()=="confirm,"+std::string(id));
    }
    return id;
}
std::vector<uint16_t> frame(){
    for(int i=0;i<150;i++){
        uint8_t* raw=nullptr;
        if(standalone::take(raw)){
            auto p=reinterpret_cast<uint16_t*>(raw);
            std::vector<uint16_t> result(p,p+sketches::side*sketches::side);
            heap_caps_free(raw);
            return result;
        }
        vTaskDelay(10);
    }
    std::abort();
}
void focusTimer(bool install){
    if(install){
        std::ifstream file("focus-timer.js");
        std::string source((std::istreambuf_iterator<char>(file)),{});
        assert(!source.empty());
        send(source.c_str());
        assert(!standalone::playing());
        standalone::approve();
        standalone::tick(7);
    }
    // The second process starts with only the saved sketch and NVS record.
    waitFor("running,");
    const auto idle=frame();
    assert(std::count(idle.begin(),idle.end(),0x7779)>100); // mint ring
    standalone::input(233,233,0,0,true,1);
    frame(); // drain a possible frame queued before the tap
    const auto started=frame();
    assert(idle!=started);
    standalone::input(233,233,0,0,false,1);
    extra+=26*60*1000;
    frame();
    const auto complete=frame();
    assert(std::count(complete.begin(),complete.end(),0xfdcf)>100); // orange ring
}
int main(int argc,char** argv) {
    assert(argc==2);
    const std::string mode(argv[1]);
    const char* code="ctx.fillStyle=input.pressed?'#00ff00':'#ff0000';ctx.fillRect(0,0,192,192);";
    standalone::begin(7);
    if(mode=="focus" || mode=="focus-restore"){
        focusTimer(mode=="focus");
    }else if(mode=="install"){
        send(code,true);waitFor("failed");
        send(code);standalone::tick(7);assert(!standalone::playing());
        extra+=46000;standalone::tick(7);waitFor("expired");
        auto id=send(code);
        standalone::approve();standalone::tick(7);
        waitFor("running,"+id);pixels(0xf800);
        standalone::input(10,45,0,0,true,1);pixels(0x07e0);
    }else if(mode=="invalid" || mode=="panic"){
        waitFor("failed");assert(!standalone::playing());assert(!std::ifstream("saved"));
    }else if(mode=="empty"){
        assert(!standalone::starting());
        assert(status()=="idle");assert(!std::ifstream("saved"));
    }else{
        waitFor("running");pixels(0xf800);
        if(mode=="badreplacement"){
            send("while(true){}");standalone::approve();standalone::tick(7);
            waitFor("failed");assert(std::ifstream("saved"));
        }else if(mode=="exit"||mode=="send"){
            if(mode=="exit")standalone::leave();
            standalone::tick(mode=="exit"?7:8);
            for(int i=0;i<50 && std::ifstream("saved");i++)vTaskDelay(10);
            assert(!standalone::playing());assert(!std::ifstream("saved"));
        }
    }
    std::cout<<"Board simulation passed: "<<mode<<std::endl;
    std::_Exit(0);
}
