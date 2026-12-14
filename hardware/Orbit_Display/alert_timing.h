#pragma once
#include <stdint.h>

typedef struct {
  uint32_t frames, spanMs, p95Ms, maxMs;
} AlertFrameTiming;
