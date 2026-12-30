// The robot this device is for. It runs the same core as the app (core/agrigate.h):
// a farm of one robot, here with the ESP32's Bluetooth under it. The buttons, the screens and the API
// over wifi (ApiServer.h) all ask that farm, in the API's own words (api/openapi.yaml).
#pragma once
#include <cstdint>
#include <functional>
#include <string>

#include "Farm.h"

namespace robot {

/** The robot of the settings (Config.h), and a task of its own that carries its bytes. */
void on();
/** Lets go of the robot, as it was found, and of Bluetooth's line. It takes until that is done. For who needs
 *  Bluetooth or the memory: a search, an update; and before on() with other settings. */
void off();
/** The words of the screen, and what it says about itself, in the language of now (Config::dutch). */
void speak();

/** What kind of robot it is: its name, what it looks like in the air, */
const agrigate::Driver& kind();
/** and whether a PIN lets one in. */
bool hasPin();

/** Any request to the API. [then] gets the answer: now, or later on another task. */
void ask(const std::string& method, const std::string& target, const std::string& body, std::function<void(const agrigate::Answer&)> then);
/** The path of [what] of the robot: "/api/machines/robot-1a2b/routes/A/button". */
std::string path(const std::string& what);

struct Seen {
  agrigate::Machine machine;
  agrigate::Report report;
  /** Milliseconds since it was read; -1: it was not, or too long ago to say. */
  int64_t age() const;
  /** Minutes until its next run; -1: that is not known. */
  int wait() const;
};
/** The robot as it was last seen, and what it does now. */
Seen seen();
/** A connection was lost at a bad moment: the robot is owed its schedule, which the next one puts back. */
bool owes();
/** There is a connection with it, or one is being made: the radio is taken. */
bool connected();
/** Changes whenever the robot's state or running command changes (lock-free). */
uint32_t revision();

/** Called a few times a second, on the robot's task. */
extern std::function<void()> beat;
}  // namespace robot
