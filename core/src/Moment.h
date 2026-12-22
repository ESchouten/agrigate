// Moments and days as text and back: a moment is milliseconds since 1970-01-01 UTC, 0 for one that is
// not known. (Not Time.h: Windows and a Mac would take that for the system's <time.h>.)
#pragma once

#include <cstdint>
#include <string>

#include "Json.h"

namespace agrigate {

constexpr int64_t kDayMs = 24 * 3600 * 1000LL;

/** Now, by this device's clock. */
int64_t clockMs();

/** "2026-11-22T15:30:00+01:00", "...Z", "....123Z" -> the moment; 0 for anything else. A text without a
 *  zone is UTC, or with [local] the time of this computer's zone. */
int64_t timeMs(const std::string& when, bool local = false);

/** "2026-11-22T14:30:00.123Z" */
std::string timeText(int64_t ms);

/** The same for the API: null for a moment that is not known, also because the clock was never set (a
 *  device that has been nowhere to learn the time starts in 1970). */
inline Json timeJson(int64_t ms) { return ms < 10 * 365 * kDayMs ? Json() : Json(timeText(ms)); }

/** The farm's day of an event, "2025-11-25": from "2025-11-24T23:00:00Z" (a day's start in the farm's
 *  time zone, given in UTC) or "2025-11-25T00:00:00". A UTC time from noon on is taken as the next day:
 *  a farm's midnight lies within 12 hours of UTC. Not one that is no time zone's midnight ("15:12:08"):
 *  that is a moment. "" for anything else. */
std::string day(const std::string& when);

}  // namespace agrigate
