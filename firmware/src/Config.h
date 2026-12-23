// What the device is and keeps: its version, and in its flash which robot it is for, the wifi, its language.
// Safe from any task.
#pragma once
#include <functional>
#include <string>

extern const char* const kVersion;   // "2.0.412", as the apps of the same release (main.cpp)
extern const long kBuild;

struct Config {
  std::string pin;
  std::string address, name;   // of the robot, as Bluetooth has them; no address yet: the strongest in reach
  bool classic = false;        // it has no Bluetooth LE
  std::string wifi, wifiPassword;
  std::string language, robotLanguage = "nl";   // "nl", "en"...: the one chosen for the screen, if any, and the robot's
  std::string memory;          // what lasts of what the core gave to keep of the robot (core/agrigate.h, "keep")
  std::string updated;         // the version it just updated to, until that was shown

  /** The screen speaks Dutch, else English. */
  bool dutch() const { return (language.empty() ? robotLanguage : language) == "nl"; }
};

/** As it is now. */
Config config();
/** [how] changes it, in the flash too. */
void configure(const std::function<void(Config&)>& how);
