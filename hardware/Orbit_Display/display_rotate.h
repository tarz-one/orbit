#pragma once
#include <stdint.h>
#ifdef __XTENSA__
#pragma GCC push_options
#pragma GCC optimize("O3")
#endif
#ifdef __cplusplus
extern "C" {
#endif
// Native panel x = 465 - logical y; native panel y = logical x.
// Output dimensions are height x width. Source and destination must not overlap.
static inline void display_rotate_270_strided(uint16_t* destination,const uint16_t* source,int width,int height,int stride) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
  // The panel uses even rectangles. Transpose each 2x2 block with two
  // aligned reads and two aligned writes, keeping the RGB565 bytes intact.
  if(((width|height|stride)&1)==0 && (((uintptr_t)source|(uintptr_t)destination)&3)==0) {
    for(int y=0;y<height;y+=2) {
      const uint16_t* top=source+y*stride;
      const uint16_t* bottom=top+stride;
      for(int x=0;x<width;x+=2) {
        uint16_t* dest=destination+x*height+(height-2-y);
        uint32_t a,b;
        __builtin_memcpy(&a,__builtin_assume_aligned(top+x,4),sizeof(a));
        __builtin_memcpy(&b,__builtin_assume_aligned(bottom+x,4),sizeof(b));
        const uint32_t left=(a<<16)|(b&0xffffu),right=(a&0xffff0000u)|(b>>16);
        __builtin_memcpy(__builtin_assume_aligned(dest,4),&left,sizeof(left));
        __builtin_memcpy(__builtin_assume_aligned(dest+height,4),&right,sizeof(right));
      }
    }
    return;
  }
#endif
  // Clipped or unaligned sources may still arrive through the generic caller.
  for(int y0=0;y0<height;y0+=16) for(int x0=0;x0<width;x0+=16) {
    int ymax=y0+16<height?y0+16:height;
    int xmax=x0+16<width?x0+16:width;
    for(int x=x0;x<xmax;x++) for(int y=y0;y<ymax;y++)
      destination[x*height+height-1-y]=source[y*stride+x];
  }
}
static inline void display_rotate_270(uint16_t* destination,const uint16_t* source,int width,int height) {
  display_rotate_270_strided(destination,source,width,height,width);
}
#ifdef __cplusplus
}
#endif
#ifdef __XTENSA__
#pragma GCC pop_options
#endif
