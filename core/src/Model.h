// What a farm is made of, as a driver fills it in and as the API gives it (api/openapi.yaml
// describes every field). What is not known: "" for a text, 0 for a moment, Unknown for a word and
// no value for a figure; the API says null (or "unknown") for each.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "Json.h"

namespace agrigate {

// ---- machines
enum class Kind { Unknown, MilkingRobot, ManureRobot, FeedingRobot, FeedingStation, Gate };
enum class State { Unknown, Idle, Working, Cleaning, Paused, Assistance, Alarm, Emergency, Offline };
enum class Severity { Unknown, Info, Warning, Error };

struct Alarm {
  int64_t time = 0;
  Severity severity = Severity::Unknown;
  std::string code, text;
};

/** A milking robot's figures, as its farm software shows them. */
struct Milking {
  std::optional<double> kg, count, failed;
};

struct Machine {
  std::string id;   // the source's own
  std::string name, group;
  Kind kind = Kind::Unknown;
  State state = State::Unknown;
  std::string stateRaw;   // as the source gives it
  int64_t stateSince = 0, lastVisit = 0;
  std::vector<Alarm> alarms;
  std::optional<Milking> milking;
};

// ---- animals
enum class Production { Unknown, Milking, Dry, Young };
enum class Reproduction { Unknown, Open, Inseminated, Pregnant, DoNotBreed };
enum class InseminationType { Unknown, Ai, Diy, Bull, Embryo };
enum class CheckResult { Unknown, Pregnant, NotPregnant };
enum class HeatMethod { Unknown, Visual, Activity };

struct Insemination {
  std::string date, sireName, sireCode, sireLifeNumber;
  InseminationType type = InseminationType::Unknown;
};
struct PregnancyCheck {
  std::string date;
  CheckResult result = CheckResult::Unknown;
};
struct Heat {
  std::string date;
  HeatMethod method = HeatMethod::Unknown;
};

/** A day is "2025-11-25", the farm's own. */
struct Animal {
  std::string id;   // the source's own
  std::string number, name, lifeNumber, workNumber, responder, birthDate, group;
  Production production = Production::Unknown;
  Reproduction reproduction = Reproduction::Unknown;
  std::string reproductionRaw;   // as the source gives it
  std::optional<double> lactation, daysInMilk, pregnantDays, daysSinceInsemination, daysSinceHeat, inseminationsThisLactation;
  std::string calvingDate, expectedCalving, dryOffDate, doNotBreedDate;
  std::vector<Insemination> inseminations;
  std::vector<PregnancyCheck> pregnancyChecks;
  std::vector<Heat> heats;

  /** After the source's last word: its lists oldest first, and "do not breed" only as long as it holds. */
  void settle();
};

// ---- as the API's words and JSON
const char* name(Kind k);
const char* name(State s);
Json json(const Alarm& a);
Json json(const Milking& m);
/** Without her lists of events ([lists] false) as a machine or an event names her. */
Json json(const Animal& a, bool lists);

}  // namespace agrigate
