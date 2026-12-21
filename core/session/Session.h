// A manure robot's session: what core/session_c.h and core/clean_c.h stand on, until such a robot is a
// source of the farm (core/src) like every other.
#pragma once

#include <deque>
#include <memory>
#include <string>

#include "Clean.h"
#include "session_c.h"

struct session {
  std::unique_ptr<agrigate::clean::Robot> robot;
  std::deque<std::string> out;   // the bytes to write next
  std::string step;              // of the running command, until the host took it (clean_next_step)
};

/** The one driver there is for it (drivers/discovery): its robot, and what a host needs to reach one. */
agrigate::clean::Robot* discoveryRobot(const std::string& pin);
std::string discoveryJson();

/** [s] into a caller's buffer as the C API promises: cut to [size], the full length returned. */
int32_t copyOut(const std::string& s, char* buf, int32_t size);
