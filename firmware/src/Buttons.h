// The three buttons under the screen, and how bright the screen is: it dims after a minute and never
// goes off, so that a press always acts at once, a stop too.
#pragma once
#include <M5Unified.h>

#include <cstdint>

namespace buttons {
/** Left, middle, right. */
inline m5::Button_Class& at(int i) { return M5.getButton(i); }

/** Reads them, a few times a second or more; a press makes the screen bright. */
void read();
/** One went down since the last read(). */
bool pressed();
/** A press this soon after a screen came was meant for the one before it: somebody in a hurry presses twice. */
constexpr uint32_t kMeantMs = 1000;
/** Reads them: the one that went down now, on a screen that came at [shown]; -1 without. */
int pressedOn(uint32_t shown);
/** Waits until none is down. */
void release();
/** Waits until one is pressed, and let go; false after [ms] without. */
bool wait(uint32_t ms);
/** How long a screen with news stays, unless a button closes it. */
constexpr uint32_t kNewsMs = 20000;
/** Whether the hold action of button [i], down since [since] (0: it is not), fires: at once when it is down
 *  long enough, while it still is, with a short beep. Its hold key on the screen is full at that moment. */
bool held(int i, uint32_t since);

/** As a press does. */
void wake();
void dim();   // when it is time
/** Someone was here in the last two minutes. */
bool inUse();
}  // namespace buttons

/** Good, wrong, or only that it was heard. */
enum class Tone { Heard, Good, Wrong, Asks };
void beep(Tone t);
/** Before the first one. */
void beginBeeps();
