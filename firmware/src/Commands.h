// The robot does something: the screen shows how it goes, and what came of it. Whatever runs can be cancelled
// with any button, until the robot was told to start (Erik 2026-11-18). Every call here takes until the
// person is done with its last screen.
#pragma once

namespace commands {
/** The button of route [letter]: starts it, or stops the one that runs. */
void route(char letter);
/** The schedule on, or off: the other way than the home screen shows. */
void schedule();
/** Drives the robot by hand, until the person is done. */
void manual();
/** Shows a command that came in over the API, the same way; false when there is none. */
bool fromOutside();
}  // namespace commands
