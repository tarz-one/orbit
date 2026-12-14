// Implements the same two C entry points declared by Waveshare's FT3168.h.
// The FT3168 implementation and its register writes are excluded from this build.
#include <Arduino.h>
#include "FT3168.h"
#include "lcd_config.h"
#include "cst9217.h"

namespace {
constexpr i2c_port_t bus = I2C_NUM_0;
volatile bool pending = false;
void IRAM_ATTR onReport() { __atomic_store_n(&pending, true, __ATOMIC_RELAXED); }
}

void Touch_Init() {
    i2c_config_t config{};
    config.mode = I2C_MODE_MASTER;
    config.sda_io_num = EXAMPLE_PIN_NUM_TOUCH_SDA;
    config.scl_io_num = EXAMPLE_PIN_NUM_TOUCH_SCL;
    config.sda_pullup_en = GPIO_PULLUP_ENABLE;
    config.scl_pullup_en = GPIO_PULLUP_ENABLE;
    config.master.clk_speed = 300000;
    ESP_ERROR_CHECK(i2c_param_config(bus, &config));
    ESP_ERROR_CHECK(i2c_driver_install(bus, config.mode, 0, 0, 0));

    pinMode(ORBIT_TOUCH_INT, INPUT_PULLUP);
    pinMode(ORBIT_TOUCH_RESET, OUTPUT);
    digitalWrite(ORBIT_TOUCH_RESET, LOW);
    delay(30);
    digitalWrite(ORBIT_TOUCH_RESET, HIGH);
    delay(1000);
    attachInterrupt(ORBIT_TOUCH_INT, onReport, FALLING);
}

uint8_t getTouch(uint16_t* x, uint16_t* y) {
    // Keep contact between interrupts. Expire stale data if a release is lost.
    static uint32_t lastReport = 0;
    static bool down = false;
    static uint16_t px = 0, py = 0;
    if (__atomic_exchange_n(&pending, false, __ATOMIC_RELAXED) ||
        digitalRead(ORBIT_TOUCH_INT) == LOW) {
        const uint8_t cmd[] = {0xd0, 0x00, cst9217::ack};
        cst9217::Report report{};
        const auto timeout = pdMS_TO_TICKS(10);
        down = i2c_master_write_read_device(bus, cst9217::address, cmd, 2,
                                           report, sizeof(report), timeout) == ESP_OK &&
               i2c_master_write_to_device(bus, cst9217::address, cmd, 3, timeout) == ESP_OK &&
               cst9217::decode(report, px, py);
        lastReport = millis();
    }
    if (uint32_t(millis() - lastReport) > 1200) down = false;
    if (!down) return 0;
    *x = px;
    *y = py;
    return 1;
}
