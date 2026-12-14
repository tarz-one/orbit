#pragma once
#include <Arduino.h>
#include "usage_network.h"

struct GifLoad {
  uint32_t elapsedMs=0, wireBytes=0;
  bool fromCache=false, cached=false;
};
bool loadOrbitGif(const OrbitControls& clip, const String& address, const String& key,
                  bool networkAllowed, OrbitGif& result, GifLoad& receipt, void (*progress)(int));

// Mount on the networking task only. Never format a non-blank partition.
bool orbitStorageReady();
