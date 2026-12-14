#pragma once
#include <Arduino.h>
#include "canvas_link.h"

// A canvas partner without home Wi-Fi can fetch its own settings and clips.
void peer_delivery_tick(const CanvasView& canvas, bool homeConfigured, const String& bridge, const String& pairingKey);
void peer_delivery_stop();
bool peer_delivery_connected();
String peer_delivery_address();
String peer_delivery_token();
void peer_delivery_status(char (&out)[112]);
