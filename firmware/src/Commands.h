// The robot does something: the screen shows how it goes. What came of it is a line on the home screen, that
// shows the robot as it is then; only what went wrong gets a screen of its own. Whatever runs can be cancelled
// with any button, until the robot was told to start (Erik 2026-11-18).
#pragma once
#include "Screens.h"

namespace commands {
/** The button of route [letter]: starts it, or stops the one that runs. */
void route(char letter);
/** Stops the route that runs, and never starts one. */
void stop();
/** The robot was seen to ask whether to finish its route: the person's answer to that, if it still does. */
void answer();
/** The schedule on, or off: the other way than the home screen shows. */
void schedule();
/** Drives the robot by hand, until the person is done. */
void manual();
/** Shows a command that came in over the API, the same way; false when there is none. */
bool fromOutside();
/** What came of the last one: good news for a short while, bad news for longer. */
screens::Note news();
}  // namespace commands
