"""Orbit additions to the pinned Waveshare V3 drivers. Original files stay upstream.
Ranges use zero-based, half-open line numbers in the unmodified, verified sources.
"""
DRIVERS = ['FT3168.cpp', 'FT3168.h', 'esp_lcd_sh8601.c', 'esp_lcd_sh8601.h', 'lcd_bsp.c', 'lcd_bsp.h', 'lcd_config.h', 'read_lcd_id_bsp.c', 'read_lcd_id_bsp.h']
CHANGES = [
    ('FT3168.cpp', 15, 16, r'''  ret = i2c_master_write_to_device(TEST_I2C_PORT,addr,pbuf,len+1,pdMS_TO_TICKS(10));'''),
    ('FT3168.cpp', 23, 24, r'''  ret = i2c_master_write_read_device(TEST_I2C_PORT,addr,&reg,1,buf,len,pdMS_TO_TICKS(10));'''),
    ('FT3168.cpp', 29, 30, r'''  ret = i2c_master_write_read_device(TEST_I2C_PORT,addr,writeBuf,writeLen,readBuf,readLen,pdMS_TO_TICKS(10));'''),
    ('FT3168.cpp', 53, 68, r'''  uint8_t data=0, buf[4]={};
  if(I2C_read_buff(I2C_ADDR_FT3168,0x02,&data,1)!=ESP_OK || (data&0x0f)==0)
    return 0;
  if(I2C_read_buff(I2C_ADDR_FT3168,0x03,buf,4)!=ESP_OK)
    return 0;
  *x=(((uint16_t)buf[0]&0x0f)<<8)|buf[1];
  *y=(((uint16_t)buf[2]&0x0f)<<8)|buf[3];
  if(*x>=EXAMPLE_LCD_H_RES) *x=EXAMPLE_LCD_H_RES-1;
  if(*y>=EXAMPLE_LCD_V_RES) *y=EXAMPLE_LCD_V_RES-1;
  return 1;'''),
    ('FT3168.cpp', 69, 71, r''''''),
    ('esp_lcd_sh8601.c', 278, 279, r'''    ESP_RETURN_ON_ERROR(tx_color(sh8601, io, LCD_CMD_RAMWR, color_data, len), TAG, "send pixels failed");'''),
    ('lcd_bsp.c', 5, 5, r'''#include "visual_app.h"
#include "display_rotate.h"
#include "round_span.h"'''),
    ('lcd_bsp.c', 8, 9, r'''// Render in logical coordinates; rotate into two reusable DMA staging buffers.
// This avoids LVGL's 10 KB rotation buffer and its wait after every small slice.
static lv_color_t *transfer_buffers[2];
static SemaphoreHandle_t transfer_slots;
static unsigned transfer_write_index, transfer_read_index;
static bool transfer_is_last[2];
static uint32_t completed_frames,submitted_frames;
static portMUX_TYPE timing_lock = portMUX_INITIALIZER_UNLOCKED;
static bool timing_active;
static uint32_t timing_frames, first_us, previous_us, longest_ms;
static uint16_t gaps_ms[128];
void lcd_start_alert_timing(void) {
  portENTER_CRITICAL(&timing_lock);
  timing_frames = longest_ms = 0;
  memset(gaps_ms, 0, sizeof(gaps_ms));
  timing_active = true;
  portEXIT_CRITICAL(&timing_lock);
}
AlertFrameTiming lcd_finish_alert_timing(void) {
  AlertFrameTiming result = {0};
  portENTER_CRITICAL(&timing_lock);
  timing_active = false;
  result.frames = timing_frames;
  if (timing_frames > 1) {
    result.spanMs = (previous_us - first_us + 500) / 1000;
    result.maxMs = longest_ms;
    const uint32_t target = ((timing_frames-1)*95+99)/100;
    uint32_t count = 0;
    for (unsigned i=0; i<128; ++i) {
      count += gaps_ms[i];
      if (count >= target) { result.p95Ms = i < 127 ? i : longest_ms; break; }
    }
  }
  portEXIT_CRITICAL(&timing_lock);
  return result;
}
uint32_t lcd_completed_frame_count(void) {
  return __atomic_load_n(&completed_frames, __ATOMIC_RELAXED);
}
uint32_t lcd_submitted_frame_count(void) {
  return __atomic_load_n(&submitted_frames, __ATOMIC_RELAXED);
}'''),
    ('lcd_bsp.c', 12, 12, r'''const char* lcd_driver_name(void) { return READ_LCD_ID==SH8601_ID ? "SH8601" : "CO5300"; }'''),
    ('lcd_bsp.c', 82, 83, r'''  const size_t buffer_pixels = EXAMPLE_LCD_H_RES * EXAMPLE_LVGL_BUF_HEIGHT;
  lv_color_t *buf1 = heap_caps_malloc(buffer_pixels * sizeof(lv_color_t), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);'''),
    ('lcd_bsp.c', 84, 87, r'''  for (unsigned i=0; i<2; ++i) {
    transfer_buffers[i] = heap_caps_malloc(buffer_pixels * sizeof(lv_color_t), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    assert(transfer_buffers[i]);
  }
  transfer_slots = xSemaphoreCreateCounting(2, 2);
  assert(transfer_slots);
  lv_disp_draw_buf_init(&disp_buf, buf1, NULL, buffer_pixels);'''),
    ('lcd_bsp.c', 94, 96, r'''  // Keep LVGL's logical orientation and touch transform. Rotation itself is
  // performed below without its blocking software-rotation path.
  disp_drv.sw_rotate = 0;'''),
    ('lcd_bsp.c', 97, 98, r''''''),
    ('lcd_bsp.c', 105, 105, r'''  indev_drv.long_press_time = 6000;'''),
    ('lcd_bsp.c', 121, 125, r'''    visual_app_init();'''),
    ('lcd_bsp.c', 172, 175, r'''  // SPI color transfers complete in submission order. A slot is never reused
  // until this callback releases it, even when the CPU gets ahead of the bus.
  const unsigned slot = transfer_read_index;
  transfer_read_index = (transfer_read_index + 1) & 1;
  if (transfer_is_last[slot]) {
    __atomic_add_fetch(&completed_frames, 1, __ATOMIC_RELAXED);
    portENTER_CRITICAL_ISR(&timing_lock);
    if (timing_active) {
      const uint32_t now = (uint32_t)esp_timer_get_time();
      if (timing_frames == 0) first_us = now;
      else {
        const uint32_t ms = (now-previous_us+999)/1000;
        gaps_ms[ms < 127 ? ms : 127]++;
        if (ms > longest_ms) longest_ms = ms;
      }
      previous_us = now;
      ++timing_frames;
    }
    portEXIT_CRITICAL_ISR(&timing_lock);
  }
  BaseType_t wake = pdFALSE;
  xSemaphoreGiveFromISR(transfer_slots, &wake);
  return wake == pdTRUE;'''),
    ('lcd_bsp.c', 178, 185, r'''  const int width=area->x2-area->x1+1, height=area->y2-area->y1+1;
  assert(width*height <= EXAMPLE_LCD_H_RES*EXAMPLE_LVGL_BUF_HEIGHT);
  xSemaphoreTake(transfer_slots, portMAX_DELAY);
  const unsigned slot=transfer_write_index;
  // Full-width LVGL strips contain four invisible corners. Trim each strip
  // to the widest visible row before rotating and submitting it to QSPI.
  int crop=0;
  if(width==EXAMPLE_LCD_H_RES) {
    const int middle=EXAMPLE_LCD_V_RES/2;
    const int nearest=area->y2<middle?area->y2:(area->y1>middle?area->y1:middle);
    crop=round_display_inset(EXAMPLE_LCD_H_RES,nearest);
  }
  display_rotate_270_strided((uint16_t*)transfer_buffers[slot], (const uint16_t*)color_map+crop,
                             width-2*crop,height,width);
  transfer_is_last[slot]=lv_disp_flush_is_last(drv);
  if(transfer_is_last[slot]) __atomic_add_fetch(&submitted_frames,1,__ATOMIC_RELAXED);
  transfer_write_index=(transfer_write_index+1)&1;
  const int panel_offset = READ_LCD_ID == SH8601_ID ? 0 : 6;
  esp_lcd_panel_handle_t panel_handle=(esp_lcd_panel_handle_t)drv->user_data;
  ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(panel_handle,
      EXAMPLE_LCD_H_RES-1-area->y2+panel_offset, area->x1+crop,
      EXAMPLE_LCD_H_RES-area->y1+panel_offset, area->x2+1-crop,
      transfer_buffers[slot]));
  // The source is now copied, so LVGL may render the next strip while DMA
  // transmits this one. DMA completion releases only the staging-buffer slot.
  lv_disp_flush_ready(drv);'''),
    ('lcd_bsp.h', 14, 15, r'''#include "alert_timing.h"'''),
    ('lcd_bsp.h', 30, 30, r'''uint32_t lcd_completed_frame_count(void);
uint32_t lcd_submitted_frame_count(void);
const char* lcd_driver_name(void);
void lcd_start_alert_timing(void);
AlertFrameTiming lcd_finish_alert_timing(void);'''),
    # Three RGB565 strips, freeing 44,736 bytes of internal memory for the JS task.
    ('lcd_config.h', 17, 18, r'''#define EXAMPLE_LVGL_BUF_HEIGHT        16'''),
]
