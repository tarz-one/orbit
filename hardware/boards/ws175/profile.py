"""Waveshare ESP32-S3-Touch-AMOLED-1.75, USB power. No 1.75C assumption.

Offsets refer to the same pinned sources as board_changes.py. The controller is
known. Never probe for panel ID using the 1.43's hardwired pin assignments.
"""
from pathlib import Path
import shutil

OMIT = {"FT3168.cpp", "read_lcd_id_bsp.c", "read_lcd_id_bsp.h"}
CHANGES = [
    ("lcd_config.h", 8, 15, """#define EXAMPLE_PIN_NUM_LCD_CS 12
#define EXAMPLE_PIN_NUM_LCD_PCLK 38
#define EXAMPLE_PIN_NUM_LCD_DATA0 4
#define EXAMPLE_PIN_NUM_LCD_DATA1 5
#define EXAMPLE_PIN_NUM_LCD_DATA2 6
#define EXAMPLE_PIN_NUM_LCD_DATA3 7
#define EXAMPLE_PIN_NUM_LCD_RST 39"""),
    ("lcd_config.h", 24, 27, """#define EXAMPLE_PIN_NUM_TOUCH_SCL 14
#define EXAMPLE_PIN_NUM_TOUCH_SDA 15
#define ORBIT_TOUCH_RESET 40
#define ORBIT_TOUCH_INT 11"""),
    ("lcd_bsp.c", 4, 5, ""),
    # CO5300 address window, RGB565, +6 column origin and power-up delays.
    # The flush path already applies +6 for the CO5300. Do not add it twice.
    ("lcd_bsp.c", 26, 36, """  {0xfe, (uint8_t[]){0x20}, 1, 0},
  {0x19, (uint8_t[]){0x10}, 1, 0},
  {0x1c, (uint8_t[]){0xa0}, 1, 0},
  {0xfe, (uint8_t[]){0}, 1, 0},
  {0xc4, (uint8_t[]){0x80}, 1, 0},
  {0x3a, (uint8_t[]){0x55}, 1, 0},
  {0x35, (uint8_t[]){0}, 1, 0},
  {0x53, (uint8_t[]){0x20}, 1, 0},
  {0x51, (uint8_t[]){0xff}, 1, 0},
  {0x63, (uint8_t[]){0xff}, 1, 0},
  {0x2a, (uint8_t[]){0, 6, 1, 0xd7}, 4, 0},
  {0x2b, (uint8_t[]){0, 0, 1, 0xd1}, 4, 600},
  {0x11, NULL, 0, 600},
  {0x29, NULL, 0, 0},"""),
    ("lcd_bsp.c", 41, 42, "  READ_LCD_ID = CO5300_ID;"),
]


def copy_sources(sketch):
    for name in ("cst9217.cpp", "cst9217.h"):
        shutil.copyfile(Path(__file__).with_name(name), sketch / name)
