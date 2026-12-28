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

/** One of its routes: [runs] is what it consists of, as the machine shows it ("1 2 3"). */
struct Route {
  std::string id, name, runs;
};

/** Of a machine that drives: its routes, and when it drives them by itself. */
struct Driving {
  std::optional<bool> schedule;   // whether it does, on its own times
  std::string nextRun, route;     // [route]: the one that runs now
  int step = 0;                   // of that route, the number of the one it is at; 0: not known
  int64_t stepSince = 0;          // it was seen to begin that
  std::optional<double> stepTakes;   // how long it takes for that, in seconds
  int64_t nextRunAt = 0;          // [nextRun], that is on the machine's own clock, as a time
  std::vector<Route> routes;
};

/** The command a machine carries out now. */
struct Running {
  std::string what;   // as in the API's path: "routes/A/start"
  std::vector<std::string> steps;   // all it takes, by the driver's names
  size_t done = 0;    // so many of them; the next one is what it does now
  std::optional<double> progress;   // of that one, when it takes long, in percent
  bool cancellable = false;
};

/** How a machine's last command ended: what was [done], in a word, or the API's word for what went wrong. */
struct Ended {
  std::string what;
  std::string done, error, message;
  int64_t at = 0;
};

struct Machine {
  std::string id;   // the source's own for it; the farm makes one of it that is the only one (Farm::view)
  std::string name, group;
  Kind kind = Kind::Unknown;
  State state = State::Unknown;
  std::string stateRaw;   // as the source gives it, or the machine shows it
  std::string language;   // of its display: "nl"
  int64_t stateSince = 0, lastVisit = 0;
  std::vector<Alarm> alarms;
  std::string asks;       // a person, in the API's word: "finishRoute", whether to finish the route that was stopped
  std::optional<double> batteryVolt;
  std::optional<Milking> milking;
  std::optional<Driving> driving;

  /** What it can be told to do (the API's words); none: it is only read. */
  std::vector<std::string> can;
  std::optional<Running> running;
  std::optional<Ended> lastCommand;

  // of a source that knows several, where that differs from the source's own
  bool online = true;
  std::optional<int64_t> updated;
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
  /** What is not known of her here, as [more] has it: the same animal, by another source. */
  void complete(const Animal& more);
};

// ---- as the API's words and JSON
const char* name(Kind k);
const char* name(State s);
Json json(const Alarm& a);
Json json(const Milking& m);
Json json(const Driving& d);
Json json(const Running& r);
Json json(const Ended& e);
/** Without her lists of events ([lists] false) as a machine or an event names her. */
Json json(const Animal& a, bool lists);

// ---- and back, as another Agrigate gives them: a word that is not known here is Unknown
State state(const std::string& word);
Alarm alarm(const Json& j);
Machine machine(const Json& j);
Animal animal(const Json& j);

}  // namespace agrigate
