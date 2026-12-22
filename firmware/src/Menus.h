// The settings, on the device itself: which robot, its PIN, the wifi, the app and updates. No phone, no app (Erik
// 2026-11-11). Every menu is a list: left the next, middle this one, right back. It closes by itself when nobody
// presses.
#pragma once
#include <string>

namespace menus {
void settings();
/** Asks for the robot's PIN, and uses it from now on; false: cancelled. */
bool pin(const std::string& why);
}  // namespace menus
