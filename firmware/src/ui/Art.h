// Made by firmware/make_ui_assets.py: the robot of art/robot.html on the screens.
#pragma once
#include "lvgl.h"

typedef struct {
  int16_t x, y;   // where it goes on the screen
  lv_image_dsc_t image;
} Art;

#ifdef __cplusplus
extern "C" {
#endif
extern const Art ui_art_home[1];
extern const Art ui_art_asks[1];
extern const Art ui_art_wrong[1];
extern const Art ui_art_drives[9];
extern const Art ui_art_hand[5];
extern const Art ui_art_hand_drives[5];
#ifdef __cplusplus
}
#endif
