// The buttons' screens, drawn with LVGL in the app's look (red header, light cards, Inter).
//
// A draw function (Screens.cpp) keeps a simple shape: it starts with `ui::Screen s(title);` and places
// text, cards and button labels at fixed positions. The screen is built off-screen and shown, whole,
// when `s` goes out of scope: never half a screen, no flicker. A new title fades in; the same title (a
// counter, a cursor) is swapped at once. Drawn after that (a hint, a download's progress) goes onto the
// shown screen.
//
// LVGL runs in its own task on the other processor core (draws, animates, shows the presses on the
// labels above the three buttons); every call from the firmware takes the same lock (ui::Lock).
#pragma once
#include <cstdint>
#include <string>

#include "Icons.h"
#include "lvgl.h"

extern "C" {
LV_FONT_DECLARE(ui_font_body)
LV_FONT_DECLARE(ui_font_bold)
LV_FONT_DECLARE(ui_font_title)
LV_FONT_DECLARE(ui_font_big)
LV_FONT_DECLARE(ui_font_icon)
LV_FONT_DECLARE(ui_font_small)
}

namespace ui {
// ---- the app's colours (0xRRGGBB) and fonts -----------------------------------------------
using Color = uint32_t;
const Color kRed = 0xC8102E, kRedDeep = 0x9B0C24, kRedSoft = 0xFFE5E7, kRedFill = 0xFFCCD2;
const Color kBg = 0xF6F4F3, kCard = 0xFFFFFF, kLine = 0xE4DFDE, kChip = 0xF0EDEC;
const Color kInk = 0x1C1B1B, kMuted = 0x5E5857, kWhite = 0xFFFFFF;
const Color kOk = 0x1B7F3B, kOkSoft = 0xE3F4E8, kErr = 0xA8200D, kErrSoft = 0xFCE8E4;
const Color kNone = 0xFF000000;   // no fill / no border

using Font = const lv_font_t*;
// body, bold and title also hold the icons (Icons.h); kIcon is icons only, large; kSmall
// is for captions (no icons)
const Font kBody = &ui_font_body, kBold = &ui_font_bold, kTitle = &ui_font_title, kBig = &ui_font_big,
                  kIcon = &ui_font_icon, kSmall = &ui_font_small;

// A hold action fires once its button is down this long (Buttons.cpp).
const uint32_t kHoldMs = 1500;

const int kW = 320, kH = 240, kHeaderH = 48, kFooterY = 200;
const int kBtnX[3] = {56, 160, 264};   // centres above the three physical buttons

extern bool animate;   // fades and slides; off for still pictures

struct Lock {   // LVGL is not thread-safe
  Lock();
  ~Lock();
};

/** After M5.begin(), before the first screen: starts LVGL's task. */
void begin();
/** Draws what is due now (for a picture). */
void refresh();

// ---- a screen
/** Red header with the logo and the title on a light background; shown when it goes out of scope. */
struct Screen {
  Lock lock;
  explicit Screen(const std::string& title);
  ~Screen();
  Screen(const Screen&) = delete;
  Screen& operator=(const Screen&) = delete;
};

// ---- text
int textW(const std::string& s, Font f);
int fontH(Font f);
lv_obj_t* text(const std::string& s, int x, int y, Font f, Color c);
void centred(const std::string& s, int cx, int y, Font f, Color c);
/** Inside width [w], wrapped at spaces and at '\n', above [maxY]; the y below the last line. */
int wrap(const std::string& s, int x, int y, int w, Font f, Color c, int maxY);
/** An icon and a text after it, the icon in its own colour. */
int iconText(const char* icon, const std::string& s, int x, int y, Font f, Color c, Color ic, int gap = 8);

// ---- shapes
/** A rounded box: fill and/or border (kNone = without). */
lv_obj_t* box(int x, int y, int w, int h, int r, Color fill, Color border = kNone, int bw = 1);
/** The brand's gradient, over [o]. */
void redden(lv_obj_t* o);
/** White ones float a little (soft shadow), tinted ones (ok / error) lie flat. */
void card(int x, int y, int w, int h, Color fill, bool border = true);
/** A large round icon (results, questions) of size [d]. */
void disc(int x, int y, int d, const char* icon, Color fill, Color ink = kWhite);
void dot(int cx, int cy, int r, Color c);
/** A QR code, [size] px square, dark on a white square with a quiet zone of [margin]. */
void qr(const std::string& data, int x, int y, int size, int margin = 6);
void spinner(int x, int y, int d);
/** On a screen being built with the same title and steps as the shown one, it slides on from where that
 *  one was; drawn on the shown screen, it moves the bar already there. */
void progressBar(int x, int y, int w, int done, int total);

// ---- the three buttons
enum class Pill { Primary, Neutral };
/** Labels above the three buttons: small keys at the bottom; the home screen uses taller route keys. A
 *  label may start with an icon (Icons.h). */
void pills(const std::string (&label)[3], const Pill (&style)[3], int y = kFooterY + 6, int h = 30, Font font = kBold);
inline void pills(const std::string (&label)[3], Pill style) { pills(label, {style, style, style}); }
/** A hold key above button [i]: what the button does when held. Outlined, with a small caption; while the
 *  button is held it fills up from the left and is full after [ms], when the action fires. Let go early:
 *  it empties and the tap action counts. Tall (h >= 50): caption, icon, word stacked. Low: caption and
 *  word on one line. */
void holdKey(int i, int y, int h, const char* caption, const char* icon, const std::string& word, uint32_t ms = kHoldMs);
/** Its fill for how long its button has been held (0 = empty). */
void fillHold(int i, uint32_t heldMs);
void hint(const std::string& s);
/** Under a result: the hint, and a thin bar that empties over [ms], when the screen closes by itself. */
void closeHint(const std::string& s, uint32_t ms);
}  // namespace ui
