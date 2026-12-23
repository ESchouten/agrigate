// The settings, on the device itself, without a phone: which robot, its PIN, the wifi, the app, the language and updates. Every
// menu is a list: left back, middle this one, right the next. It closes by itself when nobody presses.
#pragma once
#include <string>

namespace menus {
void settings();
/** Asks for the robot's PIN, and uses it from now on; false: cancelled. */
bool pin(const std::string& why);
}  // namespace menus
