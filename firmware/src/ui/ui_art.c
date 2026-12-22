// Made by firmware/make_ui_assets.py: the robot of art/robot.html on the screens.
#include "Art.h"

__asm__(".section .rodata.ui_art,\"a\"\n.balign 4\nui_art_pixels: .incbin \"" __FILE__ ".565\"\n.previous");
extern const uint8_t ui_art_pixels[];
#define ART(x, y, width, height, at) \
  {x, y, {.header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565, .w = width, .h = height, .stride = 2 * width}, \
          .data_size = 2 * width * height, .data = ui_art_pixels + at}}
const Art ui_art_home[] = {
  ART(0, 0, 320, 150, 0),
};
const Art ui_art_asks[] = {
  ART(0, 0, 320, 150, 96000),
};
const Art ui_art_wrong[] = {
  ART(0, 0, 320, 120, 192000),
};
const Art ui_art_drives[] = {
  ART(0, 0, 320, 150, 268800),
  ART(100, 50, 220, 98, 364800),
  ART(100, 50, 220, 98, 407920),
  ART(100, 50, 220, 98, 451040),
  ART(100, 50, 220, 98, 494160),
  ART(100, 50, 220, 98, 537280),
  ART(100, 50, 220, 98, 580400),
  ART(100, 50, 220, 98, 623520),
  ART(100, 50, 220, 98, 666640),
};
const Art ui_art_hand[] = {
  ART(0, 0, 132, 114, 709760),
  ART(0, 30, 44, 60, 739856),
  ART(88, 30, 44, 60, 745136),
  ART(44, 0, 44, 24, 750416),
  ART(44, 88, 44, 26, 752528),
};
const Art ui_art_hand_drives[] = {
  ART(0, 0, 132, 114, 754816),
  ART(0, 30, 44, 60, 784912),
  ART(88, 30, 44, 60, 790192),
  ART(44, 0, 44, 24, 795472),
  ART(44, 88, 44, 26, 797584),
};
// d8df897ac4c6f9795d15dd67bb2449a0cc36ae0e8a1d31b8001a00134b6f1191
