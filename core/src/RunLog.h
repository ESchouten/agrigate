// The runs of a machine that drives by itself, made of the looks at it now and then: when each began, how long it took
// and which route it was. What was in between two looks is guessed, and how far off that may be is with each run. The
// machine numbers its runs: that tells of one that nobody saw.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "Json.h"

namespace agrigate {

class RunLog {
 public:
  /** [memory]: memory() of the last time. */
  explicit RunLog(const Json& memory);
  Json memory() const;

  // ---- a look at it: [number] is that of the run, or of the last one
  void drives(int64_t now, int number, const std::string& route);
  /** Its next run is at [next] (0: none), of [route]. */
  void stands(int64_t now, int number, int64_t next, const std::string& route);
  /** Somebody stopped it: it may go on. */
  void stopped(int64_t now);
  /** It cannot be reached. Where it stands it can: so it is under way, if it was to. */
  void away(int64_t now) { away_ = now; }

  /** The runs that are over, each once, as the API gives them (Run). They wait for a clock that is not set yet, as after a
   *  power cut: from then on it is known when they were. */
  std::vector<Json> over(int64_t now);

  /** The "from" and the "to" of a request for them, as timeText() writes them; nothing when they are no times. */
  static std::optional<Json> period(const std::map<std::string, std::string>& query);
  /** Those of [runs] that began at "from" or later, and before "to". */
  static Json within(const Json& period, const Json& runs);

 private:
  struct Run {
    int number = 0;
    std::string route;
    int64_t begin = 0, end = 0;       // 0: none; not known
    int64_t margin = 0;               // how far off its begin may be; then how far off its duration; -1: not known
    int64_t drove = 0, stopped = 0;   // when it was last known to drive; not to any more
  };
  bool planned(int64_t now, int number) const { return next_ && next_ <= now && number == number_ + 1; }
  void ends(int64_t now);

  int64_t at_ = 0, away_ = 0;   // the last look; the last one in vain
  int number_ = -1;             // the last one
  int64_t next_ = 0;
  std::string nextRoute_;
  Run run_;                     // the one it drives, if that has a begin
  std::vector<Run> over_;
  int64_t clock_ = 0;           // what it said last
};

}  // namespace agrigate
