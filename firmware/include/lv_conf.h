// LVGL settings for the buttons' screens (LVGL 9.2, see platformio.ini). Only what differs from
// LVGL's defaults (lv_conf_internal.h). The same file is used for the PC preview and tests.
#if 1   // LVGL reads this file only when this is 1
#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_DEPTH 16              // the M5Stack's ILI9342C: RGB565

// memory and text functions from the C library (the ESP32's heap); no LVGL pool to size
#define LV_USE_STDLIB_MALLOC LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB

#define LV_USE_OS LV_OS_NONE           // the firmware guards LVGL with its own mutex (ui::Lock)
#define LV_DEF_REFR_PERIOD 16          // ms: smooth enough for the short fades and presses
#define LV_DPI_DEF 130
#define LV_DRAW_LAYER_SIMPLE_BUF_SIZE (4 * 1024)    // fades draw through a layer in strips; no PSRAM here
#define LV_DRAW_SW_CIRCLE_CACHE_SIZE 0              // do not cache circle masks on the heap
#define LV_OBJ_STYLE_CACHE 0

// Only color formats actually drawn (RGB565 display/strip, ARGB8888 fade layer, A8 cow marks, I1 QR code)
#define LV_DRAW_SW_SUPPORT_RGB888 0
#define LV_DRAW_SW_SUPPORT_XRGB8888 0
#define LV_DRAW_SW_SUPPORT_L8 0
#define LV_DRAW_SW_SUPPORT_I2 0
#define LV_DRAW_SW_SUPPORT_I4 0
#define LV_DRAW_SW_SUPPORT_I8 0
#define LV_DRAW_SW_SUPPORT_A1 0
#define LV_DRAW_SW_SUPPORT_A2 0
#define LV_DRAW_SW_SUPPORT_A4 0
#define LV_DRAW_SW_SUPPORT_AL88 0

#define LV_USE_LOG 0
#define LV_USE_ASSERT_NULL 1
#define LV_USE_ASSERT_MALLOC 1
#define LV_ASSERT_HANDLER_INCLUDE <stdlib.h>
#define LV_ASSERT_HANDLER abort();    // a restart loses nothing; a screen that stands still does

// fonts: Inter (src/ui, made by make_ui_assets.py); none of LVGL's own
#define LV_FONT_MONTSERRAT_14 0
#define LV_FONT_CUSTOM_DECLARE LV_FONT_DECLARE(ui_font_body)
#define LV_FONT_DEFAULT &ui_font_body
#define LV_USE_FONT_PLACEHOLDER 0      // a character they do not have, in a name from a phone, is left out

// no theme: every object is styled by the firmware (ui:: in Ui.h)
#define LV_USE_THEME_DEFAULT 0
#define LV_USE_THEME_SIMPLE 0
#define LV_USE_THEME_MONO 0

// widgets: only labels, images and the QR code are used
#define LV_USE_ANIMIMG 0
#define LV_USE_ARC 0
#define LV_USE_BAR 0
#define LV_USE_BUTTON 0
#define LV_USE_BUTTONMATRIX 0
#define LV_USE_CALENDAR 0
#define LV_USE_CANVAS 1                // under the QR code
#define LV_USE_CHART 0
#define LV_USE_CHECKBOX 0
#define LV_USE_DROPDOWN 0
#define LV_USE_IMAGEBUTTON 0
#define LV_USE_KEYBOARD 0
#define LV_USE_LED 0
#define LV_USE_LINE 0
#define LV_USE_LIST 0
#define LV_USE_MENU 0
#define LV_USE_MSGBOX 0
#define LV_USE_ROLLER 0
#define LV_USE_SCALE 0
#define LV_USE_SLIDER 0
#define LV_USE_SPAN 0
#define LV_USE_SPINBOX 0
#define LV_USE_SPINNER 0
#define LV_USE_SWITCH 0
#define LV_USE_TEXTAREA 0
#define LV_USE_TABLE 0
#define LV_USE_TABVIEW 0
#define LV_USE_TILEVIEW 0
#define LV_USE_WIN 0
#define LV_USE_GRID 0
#define LV_USE_OBSERVER 0
#define LV_USE_QRCODE 1                // settings > link the app: a phone's camera adds this robot to the app

#define LV_BUILD_EXAMPLES 0

#endif  // LV_CONF_H
#endif
