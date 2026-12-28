// The log of the robot's runs, for who wants to see how often it drove and how long. It is in the flash, so it outlives a
// power cut: a file for each month and robot, with a line for each run, as the core gives it ("run" in core/agrigate.h).
#pragma once
#include <functional>
#include <string>

#include "Json.h"

namespace runs {
void add(const agrigate::Json& run);
/** Gives [to] the lines of a period (RunLog::period), the oldest first, until it says false. */
void read(const agrigate::Json& period, const std::function<bool(const std::string& line)>& to);
}  // namespace runs
