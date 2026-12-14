// A synchronous, drawing-only QuickJS host shared by firmware and host tests.
// User code is always source. No native modules, module loader or bytecode imports.
#include "sketch_runtime.h"
#include "src/qjs/quickjs.h"
#include "src/qjs/orbit_api.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdlib>
#include <new>
#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#include <esp_timer.h>
#else
#include <chrono>
#endif

namespace sketches {
namespace {
int64_t microsNow() {
#ifdef ESP_PLATFORM
    return esp_timer_get_time();
#else
    using namespace std::chrono;
    return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
#endif
}
constexpr size_t budget=768*1024;
// QuickJS can use any extra capacity reported here as writable string space.
// Keep the requested size instead of exposing heap padding or guard bytes.
// Preserve the allocator's alignment and use the same path in host tests.
constexpr size_t prefix=std::max(sizeof(size_t),alignof(max_align_t));
void* resize(void*,void* p,size_t n) {
    auto* raw=p?static_cast<uint8_t*>(p)-prefix:nullptr;
    if(!n || n>budget)return nullptr;
#ifdef ESP_PLATFORM
    void* updated=heap_caps_realloc(raw,prefix+n,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
#else
    void* updated=std::realloc(raw,prefix+n);
#endif
    if(!updated)return nullptr;
    std::memcpy(updated,&n,sizeof(n));
    return static_cast<uint8_t*>(updated)+prefix;
}
void* allocate(void*,size_t n) {return resize(nullptr,nullptr,n);}
void* zeros(void*,size_t n,size_t m) {
    if(!n || m>budget/n)return nullptr;
    void* p=allocate(nullptr,n*m);
    if(p)std::memset(p,0,n*m);
    return p;
}
void release(void*,void* p) {
    if(!p)return;
    auto* raw=static_cast<uint8_t*>(p)-prefix;
#ifdef ESP_PLATFORM
    heap_caps_free(raw);
#else
    std::free(raw);
#endif
}
size_t capacity(const void* p) {
    size_t n=0;
    if(p)std::memcpy(&n,static_cast<const uint8_t*>(p)-prefix,sizeof(n));
    return n;
}
// Five columns, low bit at the top. Small labels share the same drawing budget.
const uint8_t glyphs[][5]={
    {62,65,65,65,62},{0,66,127,64,0},{98,81,73,73,70},{34,65,73,73,54},{24,20,18,127,16},
    {39,69,69,69,57},{62,73,73,73,50},{1,113,9,5,3},{54,73,73,73,54},{38,73,73,73,62},
    {126,9,9,9,126},{127,73,73,73,54},{62,65,65,65,34},{127,65,65,34,28},{127,73,73,73,65},
    {127,9,9,9,1},{62,65,73,73,122},{127,8,8,8,127},{0,65,127,65,0},{32,64,65,63,1},
    {127,8,20,34,65},{127,64,64,64,64},{127,2,12,2,127},{127,4,8,16,127},{62,65,65,65,62},
    {127,9,9,9,6},{62,65,81,33,94},{127,9,25,41,70},{38,73,73,73,50},{1,1,127,1,1},
    {63,64,64,64,63},{31,32,64,32,31},{127,32,24,32,127},{99,20,8,20,99},{3,4,120,4,3},
    {97,81,73,69,67},{0,0,36,0,0},{99,19,8,100,99},{0,0,96,0,0},{8,8,8,8,8},{8,8,62,8,8},
    {64,32,8,4,1}
};
constexpr char alphabet[]="0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ:%.-+/";
uint16_t blend(uint16_t prev,int c,int alpha,bool plus) {
    int inv=plus?255:255-alpha;
    int r=(((prev>>11)*inv+((c>>19)&31)*alpha)+127)/255;
    int g=((((prev>>5)&63)*inv+((c>>10)&63)*alpha)+127)/255;
    int b=(((prev&31)*inv+((c>>3)&31)*alpha)+127)/255;
    return uint16_t((std::min(r,31)<<11)|(std::min(g,63)<<5)|std::min(b,31));
}
}
struct Runtime::Core {
    JSRuntime* rt=nullptr;
    JSContext* ctx=nullptr;
    JSValue step=JS_UNDEFINED;
    int64_t deadline=0,frameLimit=0;
    // Some S3 frames take over a second while servicing the display. Keep
    // the short timeout for loops with no drawing progress and cap total work.
    static constexpr int64_t progressWindow=250000, maxFrameTime=2000000;
    uint16_t* pixels=nullptr;
    int fuel=0, calls=0;
    static int interrupt(JSRuntime*,void* ptr) {
        return microsNow()>static_cast<Core*>(ptr)->deadline;
    }
    // Coordinates and loop bounds are checked independently of the JS wrapper.
    bool shape(int kind,int x,int y,int u,int v,int width,int rgb,int alpha,bool plus,const char* label) {
        const int radius=std::max(0,std::min(384,u));
        const int size=std::max(1,std::min(8,u/8));
        int x0=x,y0=y,x1=x+u,y1=y+v;
        switch(kind) {
        case 0: case 1: break;
        case 2: case 3:
            x0=x-radius;y0=y-radius;x1=x+radius+1;y1=y+radius+1;break;
        case 4:
            x0=std::min(x,u)-width;x1=std::max(x,u)+width+1;
            y0=std::min(y,v)-width;y1=std::max(y,v)+width+1;break;
        case 5: {
            int length=std::min(40,int(std::strlen(label)));
            x0=x-std::clamp(v,0,2)*length*3*size;x1=x0+length*6*size;
            y0=y-7*size;y1=y;break;
        }
        default:return false;
        }
        const int left=std::max(0,x0),right=std::min(192,x1);
        const int top=std::max(0,y0),bottom=std::min(192,y1);
        if(left>=right || top>=bottom)return true;
        fuel-=(right-left)*(bottom-top);
        if(fuel<0)return false;
        int inner=std::max(0,radius-std::max(1,v));
        const float dx=u-x,dy=v-y,inv=1.f/std::max(1.f,dx*dx+dy*dy);
        for(int j=top;j<bottom;j++)for(int i=left;i<right;i++) {
            if(kind==2||kind==3) {
                int square=(i-x)*(i-x)+(j-y)*(j-y);
                if(square>radius*radius || (kind==3 && square<inner*inner))continue;
            } else if(kind==4) {
                float t=std::clamp(((i-x)*dx+(j-y)*dy)*inv,0.f,1.f);
                float a=i-x-t*dx,b=j-y-t*dy;
                if(a*a+b*b>.25f*width*width+.25f)continue;
            } else if(kind==5) {
                int col=(i-x0)/size;
                const char* glyph=std::strchr(alphabet,label[col/6]);
                if(!glyph || col%6==5 || !(glyphs[glyph-alphabet][col%6]&(1<<((j-y0)/size))))continue;
            }
            auto& pixel=pixels[j*192+i];
            pixel=kind==0?0:blend(pixel,rgb,alpha,plus);
        }
        return true;
    }
    static JSValue paint(JSContext* c,JSValueConst,int count,JSValueConst* args) {
        auto& self=*static_cast<Core*>(JS_GetContextOpaque(c));
        const auto now=microsNow();
        if(!self.pixels || count!=9 || ++self.calls>1400 || now>self.deadline)
            return JS_ThrowRangeError(c,"Frame budget exceeded");
        double a[7];
        for(int k=0;k<7;k++) {
            if(JS_ToFloat64(c,&a[k],args[k]))return JS_EXCEPTION;
            if(!std::isfinite(a[k]) || std::abs(a[k])>(k==5?16777215:4096))
                return JS_ThrowRangeError(c,"Invalid drawing coordinate");
        }
        const int type=int(a[0]);
        const char* text=type==5?JS_ToCString(c,args[8]):"";
        if(!text)return JS_EXCEPTION;
        int32_t width=1;
        if(type==4 && JS_ToInt32(c,&width,args[8]))return JS_EXCEPTION;
        bool ok=self.shape(type,lround(a[1]),lround(a[2]),lround(a[3]),lround(a[4]),
                           std::clamp(int(width),1,32),int(a[5]),int(255*std::clamp(a[6],0.,1.)),
                           JS_ToBool(c,args[7]),text);
        if(type==5)JS_FreeCString(c,text);
        if(ok)self.deadline=std::min(self.frameLimit,now+progressWindow);
        return ok?JS_UNDEFINED:JS_ThrowRangeError(c,"Drawing budget exceeded");
    }
    bool init(const char* code,size_t len) {
        static const JSMallocFunctions alloc{zeros,allocate,release,resize,capacity};
        rt=JS_NewRuntime2(&alloc,nullptr);
        if(!rt)return false;
        JS_SetMemoryLimit(rt,budget);
        JS_SetMaxStackSize(rt,16*1024);
        deadline=microsNow()+1200000;
        JS_SetInterruptHandler(rt,interrupt,this);
        ctx=JS_NewContext(rt);
        if(!ctx)return false;
        JS_SetContextOpaque(ctx,this);
        JSValue api=JS_Eval(ctx,orbitApi,sizeof(orbitApi)-1,"api.js",JS_EVAL_TYPE_GLOBAL);
        if(JS_IsException(api))return false;
        JS_FreeValue(ctx,api);
        auto global=JS_GetGlobalObject(ctx);
        auto bind=JS_GetPropertyStr(ctx,global,"orbitDevice");
        auto ctor=JS_GetPropertyStr(ctx,global,"Function");
        JS_FreeValue(ctx,global);
        const char prefix[]="\"use strict\";\n";
        char* body=static_cast<char*>(js_malloc(ctx,sizeof(prefix)+len));
        if(!body){JS_FreeValue(ctx,bind);JS_FreeValue(ctx,ctor);return false;}
        std::memcpy(body,prefix,sizeof(prefix)-1);std::memcpy(body+sizeof(prefix)-1,code,len);
        body[sizeof(prefix)-1+len]=0;
        JSValue args[]={JS_NewString(ctx,"ctx"),JS_NewString(ctx,"input"),JS_NewString(ctx,"state"),JS_NewString(ctx,body)};
        js_free(ctx,body);
        JSValue user=JS_CallConstructor(ctx,ctor,4,args);
        for(auto arg:args)JS_FreeValue(ctx,arg);
        JS_FreeValue(ctx,ctor);
        if(!JS_IsException(user)) {
            JSValue pair[]={JS_NewCFunction(ctx,paint,"draw",9),user};
            step=JS_Call(ctx,bind,JS_UNDEFINED,2,pair);
            JS_FreeValue(ctx,pair[0]);JS_FreeValue(ctx,user);
        }
        JS_FreeValue(ctx,bind);
        return JS_IsFunction(ctx,step);
    }
    ~Core(){
        if(ctx){JS_FreeValue(ctx,step);JS_FreeContext(ctx);}
        if(rt)JS_FreeRuntime(rt);
    }
};
Runtime::~Runtime(){stop();}
void Runtime::stop(){delete core;core=nullptr;}
bool Runtime::start(const char* code,size_t size){
    stop();
    if(!code || !size || size>maxSource || std::memchr(code,0,size))return false;
    core=new(std::nothrow) Core();
    if(core && core->init(code,size))return true;
    stop();return false;
}
bool Runtime::draw(const Input& in,uint16_t* out){
    if(!core || !out)return false;
    auto c=core->ctx;
    JSValue args[]={JS_NewFloat64(c,in.time),JS_NewFloat64(c,in.dt),JS_NewFloat64(c,in.x),
                    JS_NewFloat64(c,in.y),JS_NewBool(c,in.pressed),JS_NewBool(c,in.tap),
                    JS_NewFloat64(c,in.tiltX),JS_NewFloat64(c,in.tiltY)};
    core->pixels=out;core->calls=0;core->fuel=1000000;
    std::memset(out,0,bytes);
    const auto start=microsNow();
    core->deadline=start+Core::progressWindow;
    core->frameLimit=start+Core::maxFrameTime;
    auto result=JS_Call(c,core->step,JS_UNDEFINED,8,args);
    for(auto value:args)JS_FreeValue(c,value);
    bool ok=!JS_IsException(result) && core->calls>0 && core->fuel>=0 && microsNow()<=core->deadline;
    JS_FreeValue(c,result);
    core->pixels=nullptr;
    if(!ok)stop();
    return ok;
}
}
