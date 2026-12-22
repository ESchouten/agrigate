// The buttons' screens, drawn with LVGL: 2 inches, looked at from an arm's length or more, with gloves on.
//
//   - The light along the top says how the robot is, in one colour that can be seen from far away: white when all
//     is well, green while it drives, amber when somebody has to do something, red when it went wrong. Under it, as
//     large as fits, the one thing that matters.
//   - The keys below it stand right above the three buttons, as wide as the buttons they go with. White
//     starts something, green drives on, red stops. What holding a button does stands above its key, and
//     fills up while it is held.
//
// A draw function (Screens.cpp) keeps a simple shape: it starts with `ui::Screen s(name);` and places
// texts and keys at fixed positions. The screen is built off-screen and shown, whole, when `s` goes out
// of scope: never half a screen, no flicker. Another name fades in; the same name (a counter, a cursor) is
// swapped at once. Drawn after that (a download's progress) goes onto the shown screen.
//
// LVGL runs in its own task on the other processor core (draws, animates, shows the presses on the keys);
// every call from the firmware takes the same lock (ui::Lock).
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
LV_FONT_DECLARE(ui_font_huge)
LV_FONT_DECLARE(ui_font_icon)
LV_FONT_DECLARE(ui_font_small)
}

namespace ui {
// ---- the colours (0xRRGGBB) and fonts -----------------------------------------------------
using Color = uint32_t;
const Color kBg = 0x080808, kLine = 0x3E444D, kSoft = 0x23272D;
const Color kWhite = 0xFFFFFF, kInk = 0x0B0D10, kMuted = 0xA9AFB8;   // words: on the background, on a white key, less important
const Color kGreen = 0x2ED573, kAmber = 0xFFB020, kRed = 0xFF4D61;
const Color kNone = 0xFF000000;   // no fill / no border

using Font = const lv_font_t*;
// body, bold and title also hold the icons (Icons.h); kIcon is icons only, large; kBig and kHuge (a time, "Rijdt")
// are for the one thing that matters most; kSmall (no icons) is for what is read from nearby
const Font kBody = &ui_font_body, kBold = &ui_font_bold, kTitle = &ui_font_title, kBig = &ui_font_big, kHuge = &ui_font_huge,
                  kIcon = &ui_font_icon, kSmall = &ui_font_small;

// A hold action fires once its button is down this long (Buttons.cpp).
const uint32_t kHoldMs = 1500;

const int kW = 320, kH = 240, kMargin = 12;
const int kKeyX[3] = {7, 111, 215}, kKeyW = 98, kKeyEnd = 236;   // right above the three physical buttons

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
struct Screen {
  Lock lock;
  explicit Screen(const std::string& name);
  ~Screen();
  Screen(const Screen&) = delete;
  Screen& operator=(const Screen&) = delete;
};

// ---- text
int textW(const std::string& s, Font f);
/** Of a line; of kBig and kHuge: of its capitals. */
int fontH(Font f);
void text(const std::string& s, int x, int y, Font f, Color c);
void centred(const std::string& s, int cx, int y, Font f, Color c);
/** It ends at [right]. */
void before(const std::string& s, int right, int y, Font f, Color c);
/** Cut, and ending in "...", when it is wider than [w]. */
std::string fit(std::string s, Font f, int w);
/** Inside width [w], wrapped at spaces and at '\n', above [maxY]; the y below the last line. */
int wrap(const std::string& s, int x, int y, int w, Font f, Color c, int maxY);

// ---- the light along the top (kNone: off)
void light(Color c);
/** Its left and its right half, each on its own. */
void light(Color left, Color right);
/** Something goes on: a bright spot goes along it. */
void moving(Color c);
/** How far something is, as the part that is lit. On a screen being built with the same name as the shown one it
 *  goes on from where that one was; drawn on the shown screen, it moves the light already there. */
void share(Color c, int done, int total);

// ---- shapes
/** A rounded box: fill and/or border (kNone = without); with [low] the fill goes over into that at the bottom. */
lv_obj_t* box(int x, int y, int w, int h, int r, Color fill, Color border = kNone, Color low = kNone);
/** A box for a digit, a letter or a row: white with dark words when it is [chosen]. */
void tile(int x, int y, int w, int h, int r, bool chosen);
void dot(int cx, int cy, int r, Color c);
/** How strong a signal is, as a phone shows it. */
void bars(int x, int y, int rssi, Color on, Color off);
/** A QR code, [size] px square, dark on a white square with a quiet zone of [margin]. */
void qr(const std::string& data, int x, int y, int size, int margin = 6);

// ---- the three buttons
enum class Look { Start, Plain, Go, Stop };   // white, dark, green, red
/** What a tap does: a key above button [i], or above all of [i] to [last], from [y] down to them. [label]
 *  may start with an icon; with [under], in small, what comes of it. */
void key(int i, int last, int y, Look look, const std::string& label, Font font, const std::string& under = "");
inline void key(int i, int y, Look look, const std::string& label, Font font = kBold, const std::string& under = "") { key(i, i, y, look, label, font, under); }
/** What holding button [i] does: a caption and the [word], between [y] and its key at [end]. While the button
 *  is held it fills up from the left, and is full after [ms], when the action fires. Let go early: it empties
 *  and the tap counts. */
void holdKey(int i, int y, int end, const std::string& caption, const std::string& word, uint32_t ms = kHoldMs);
}  // namespace ui
