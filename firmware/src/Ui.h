// The buttons' screens, drawn with LVGL: 2 inches, looked at from an arm's length or more, with gloves on.
//
// They look like the app: a red head with white words on it, and white cards and red keys on a light ground.
//
//   - The head has, as large as fits, the one thing that matters. It is red as long as nothing is the matter,
//     soft green while the robot drives and when something worked, soft orange when somebody has to do something, and
//     soft red when something went wrong.
//   - The keys below it stand right above the three buttons, as wide as the buttons they go with. Red is what a
//     button is for, or what is on; the rest is white. What holding a button does stands above its key, and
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
LV_FONT_DECLARE(ui_font_small)
LV_IMAGE_DECLARE(ui_cow);
LV_IMAGE_DECLARE(ui_cow_large);
}

namespace ui {
// ---- the colours (0xRRGGBB) and fonts -----------------------------------------------------
using Color = uint32_t;
const Color kRed = 0xC8102E, kGreen = 0x1B7F3B, kWhite = 0xFFFFFF;
const Color kGround = 0xF6F4F3, kLine = 0xE4DFDE, kInk = 0x1C1B1B, kGrey = 0x5E5857;   // and the words on it
const Color kTitleOn = 0x01000000, kWordsOn = 0x02000000, kLessOn = 0x03000000, kBadOn = 0x04000000;   // on the head, in its own colours
const Color kNone = 0xFF000000;   // no fill

enum class Mood { Calm, Good, Asks, Wrong };   // the head: red, soft green, soft orange, soft red

using Font = const lv_font_t*;
// body, bold and title also hold the icons (Icons.h); kBig and kHuge (a time, "Rijdt") are for the one thing that
// matters most; kSmall is for what is read from nearby
const Font kBody = &ui_font_body, kBold = &ui_font_bold, kTitle = &ui_font_title, kBig = &ui_font_big, kHuge = &ui_font_huge,
           kSmall = &ui_font_small;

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
  /** With a head of [head] pixels high; 0: without. */
  explicit Screen(const std::string& name, int head = 0, Mood mood = Mood::Calm);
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

// ---- on the head
/** Something goes on: a bright spot goes along the top. */
void moving();
/** How far something is: a bar at [kBarY]. One that is built with the name of the shown one goes on from where that
 *  was; drawn on the shown screen, it goes on there. */
void share(int done, int total);
const int kBarY = 138;
/** A white label with a dot in [c] before its words; it ends at [right]. */
void pill(const std::string& s, int right, int y, Color c);
/** The app's mark on its tile, as in the app: red on white where the head is red, else white on red. */
void mark(int x, int y);
/** The same, large and without the tile, in the middle of the screen's width. */
void largeMark(int y);

// ---- shapes
lv_obj_t* box(int x, int y, int w, int h, int r, Color fill);   // rounded
/** A white box with a thin line around it. */
lv_obj_t* card(int x, int y, int w, int h, int r);
/** A card for a digit, a letter or a row: red, with white words, when it is [chosen]. */
void tile(int x, int y, int w, int h, int r, bool chosen);
void dot(int cx, int cy, int r, Color c);
/** How strong a signal is, as a phone shows it. */
void bars(int x, int y, int rssi, Color on, Color off);
/** A QR code, [size] px square, dark on a white card with a quiet zone of [margin]. */
void qr(const std::string& data, int x, int y, int size, int margin = 6);

// ---- the three buttons
enum class Look { Main, Plain, Off, Yes, No };   // red, white, grey, white with a green and with a red word
/** What a tap does: a key above button [i], or above all of [i] to [last], from [y] down to them. [label]
 *  may start with an icon; with [under], in small, what comes of it. */
void key(int i, int last, int y, Look look, const std::string& label, Font font, const std::string& under = "");
inline void key(int i, int y, Look look, const std::string& label, Font font = kBold, const std::string& under = "") { key(i, i, y, look, label, font, under); }
/** What holding button [i] does: a caption and the [word], between [y] and its key at [end]. While the button
 *  is held it fills up from the left, and is full after [ms], when the action fires. Let go early: it empties
 *  and the tap counts. */
void holdKey(int i, int y, int end, const std::string& caption, const std::string& word, uint32_t ms = kHoldMs);
}  // namespace ui
