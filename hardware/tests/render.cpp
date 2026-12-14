// Stress all parameter ranges and optionally emit real panel rasters as RGB565.
#include "visual_engine.h"
#include "visual_raster.h"
#include <cstdio>
#include <algorithm>
#include <cstdlib>
#include <cmath>

int main(int argc, char** argv) {
    using namespace visual;
    static Frame frame;
    static uint16_t pixels[kSize*kSize];
    int maximum = 0;
    for(int mode=0;mode<kModeCount;mode++){
        Engine engine; engine.setMode(mode);
        for(int i=0;i<600;i++){
            Settings settings;
            if(i>=120){
                settings.detail = (i%2)?1.f:0;
                settings.form = (i%3)?1.f:0;
                settings.motion = (i%4)?1.f:0;
                settings.scale = i%7?1.2f:.6f;
                settings.intensity = i%11?1.5f:.25f;
                settings.ballSize = i%19?1.6f:.7f;
                engine.setPalette(i%3);
                if(i%9==0) engine.pulse(i%466,392);
            }
            engine.configure(settings);
            engine.step(.04f,{.2f*sinf(.04f*i), .35f*cosf(.03f*i), 116,325,i>=120&&i%5!=0});
            engine.render(frame);
            if(!engine.healthy() || frame.overflow || frame.count==0) {
                std::fprintf(stderr,"Failed frame %d in mode %d\n", i, mode);return 1;
            }
            maximum = std::max(maximum,int(frame.count));
            if(argc==2 && i<120) {
                std::fill_n(pixels,kSize*kSize,0);
                rasterize(frame,{pixels,0,0,kSize,kSize,0,0,kSize-1,kSize-1,false});
                char path[1024];
                std::snprintf(path,sizeof(path),"%s/%d.raw",argv[1],mode);
                FILE *file=std::fopen(path,i?"ab":"wb");
                if (!file || std::fwrite(pixels,sizeof(pixels),1,file)!=1) return 2;
                std::fclose(file);
            }
        }
    }
    std::printf("3600 frames, peak %d of %d commands.\n",maximum,kMaxCommands);
}
