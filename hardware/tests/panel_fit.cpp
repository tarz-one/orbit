#include "../boards/panel_fit.h"
#include <cassert>
#include <cstdio>

template<unsigned W, unsigned H, unsigned S>
void check() {
    using Fit = orbit::PanelFit<W,H,S>;
    unsigned sx, sy;
    assert(!Fit::touch(0,0,sx,sy));
    assert(!Fit::touch(-1,H/2,sx,sy));
    assert(!Fit::touch(W/2,H,sx,sy));
    assert(Fit::touch(Fit::left,H/2,sx,sy) && sx == 0);
    assert(Fit::touch(Fit::left + Fit::diameter - 1,H/2,sx,sy) && sx == S - 1);
    assert(Fit::touch(W/2,Fit::top,sx,sy) && sy == 0);
    assert(Fit::touch(W/2,Fit::top + Fit::diameter - 1,sx,sy) && sy == S - 1);
    auto pixel=[](unsigned x,unsigned y) {
        assert(x < S && y < S);
        return uint16_t(1 + (x + y * S) % 65535);
    };
    uint16_t line[W];
    for(unsigned y=0;y<H;++y) {
        Fit::row(y,line,pixel);
        for (unsigned x=0;x<W;++x) {
            const bool hit=Fit::touch(x,y,sx,sy);
            if(x<Fit::left || y<Fit::top || x>=Fit::left+Fit::diameter || y>=Fit::top+Fit::diameter)
                assert(!hit);
            assert(line[x]==(hit ? pixel(sx,sy) : 0));
        }
    }
}
int main(){
    check<466,466,466>();
    check<240,240,466>();
    check<368,448,192>();
    check<449,368,466>();
    check<321,241,192>();
    puts("Panel fit and touch passed for round, square, portrait and landscape layouts.");
}
