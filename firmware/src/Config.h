// What the device keeps when it is off, in its flash: which robot it is for, the wifi, its language.
// Safe from any task.
#pragma once
#include <functional>
#include <string>

struct Config {
  std::string pin;
  std::string address, name;   // of the robot, as Bluetooth has them; no address yet: the strongest in reach
  bool classic = false;        // it has no Bluetooth LE
  std::string wifi, wifiPassword;
  std::string language = "nl";   // of the screen: the robot's
  std::string memory;          // what the core gave to keep of the robot (core/agrigate.h, "keep")
  std::string updated;         // the version it just updated to, until that was shown
};

/** As it is now. */
Config config();
/** [how] changes it, in the flash too. */
void configure(const std::function<void(Config&)>& how);
