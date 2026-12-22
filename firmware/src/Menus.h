// The settings, on the device itself: the PIN, which robot, the wifi and updates. No phone, no app (Erik
// 2026-11-11). Each menu closes by itself when nobody presses.
#pragma once
#include <string>

namespace menus {
void settings();
/** Asks for the robot's PIN, and uses it from now on; false: cancelled. */
bool pin(const std::string& why);
}  // namespace menus
