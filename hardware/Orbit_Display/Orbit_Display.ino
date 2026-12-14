#include "lcd_bsp.h"
#include "FT3168.h"
#include "usage_network.h"

void setup() {
  Serial.begin(115200);
  Touch_Init();
  usage_network_prepare();
  lcd_lvgl_Init();
  usage_network_begin();
}

void loop() {
  usage_network_loop();
  delay(5);
}
