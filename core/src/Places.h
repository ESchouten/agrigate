// Which animal is where, as a source tells it: every place that reads an animal's responder (a
// milking robot's box, a feeding station, a gate) with the animal it has now, and the rules that make
// one row of clear events out of what such a place says.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Model.h"

namespace agrigate {

/** An animal as a place reads her: often only her responder. */
struct Sighting {
  std::string number, name, responder;
  bool empty() const { return number.empty() && name.empty() && responder.empty(); }
};
/** Her, of an animal in the API's JSON. */
Sighting sighting(const Json& animal);

struct Place {
  std::string id, name;   // the source's own
  Kind kind = Kind::Unknown;
  /** The last animal identified here, since when. She stays until the next one, as a source does not
   *  always say when an animal leaves. */
  Sighting animal;
  int64_t since = 0;
  int64_t visitSince = 0;   // the place serves its animal since then (a robot: milks her); 0: it does not
  bool afterwards = false;  // the source only tells an animal once the place is done with her

  // what the rules below remember
  Sighting visitor;           // the animal of that visit (or of the last one), for its end
  int64_t lastEnd = 0;        // the last visit end
  int64_t lastRefusal = 0;    // when the animal here was refused last
  int64_t pendingStart = 0;   // a start not yet told: an identification may still come with it
  std::vector<std::pair<int64_t, Sighting>> recent;   // the last identifications here

  bool occupied() const { return since != 0; }
};

/** What happened, for the farm's events. */
enum class Event { Identified, VisitStarted, VisitEnded, Refused, StateChanged, AlarmRaised };
const char* name(Event e);
std::optional<Event> event(const std::string& word);

struct Happening {
  Event event;
  int64_t time;
  std::string machine;   // its id at its source
  Sighting animal;                  // of the first four
  State state = State::Unknown;     // of the other two: the machine's state now
  std::optional<Alarm> alarm = {};
};

class Places {
 public:
  /** Every place, in the order they were first told of. A reference holds until the next new place. */
  std::vector<Place> all;
  /** What happened and was not taken yet, oldest first. */
  std::vector<Happening> told;

  /** The place [id], added (as [kind]) when it is new. */
  Place& at(const std::string& id, Kind kind);
  /** The source identified [a] at [p]. The same animal there again within 5 s is the same one. A gate
   *  has let her out at once: she walks through it. */
  void identified(Place& p, const Sighting& a, int64_t now);
  /** [p] started serving an animal (a robot: the milking started): the one identified closest to
   *  [now], within a minute. A start during a visit is the same visit. */
  void visitStarted(Place& p, int64_t now);
  /** [p] is done with its animal and lets her out. */
  void visitEnded(Place& p, int64_t now);
  /** [p] does not serve the animal with [responder] and lets her out. */
  void refused(Place& p, const std::string& responder, int64_t now);
  /** Another source says that [p] is done with [a]. The end of her visit, when [p] itself told neither
   *  that nor a refusal: a heifer that only gets used to a robot is identified, and nothing more. */
  void doneWith(Place& p, const Sighting& a, int64_t now);
  /** Tells a start once its moment has passed (call it from the driver's tick). */
  void settle(int64_t now);

 private:
  void tellStart(Place& p);
};

}  // namespace agrigate
