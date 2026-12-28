#include "RunLog.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

#include "Moment.h"

namespace agrigate {
namespace {

constexpr int64_t kGuessMs = 1800000;   // what was within a longer time than this is not guessed
constexpr int64_t kLeastMs = 60000;     // no run is over sooner
constexpr int64_t kNoneMs = 10000;      // this is none: its number and route are not written at once
constexpr size_t kUndated = 50;         // so many wait for the clock

int64_t ms(const Json& j) { return (int64_t)j.num(0); }

}  // namespace

RunLog::RunLog(const Json& memory)
    : at_(ms(memory["at"])), away_(ms(memory["away"])), number_((int)memory["number"].num(-1)), next_(ms(memory["next"])), nextRoute_(memory["route"].str()) {
  const Json& run = memory["run"];
  run_ = {(int)run["number"].num(0), run["route"].str(), ms(run["begin"]), 0, ms(run["margin"]), ms(run["drove"]), ms(run["stopped"])};
}

Json RunLog::memory() const {
  Json run;
  if (run_.begin) run = Json::object({{"number", run_.number}, {"route", run_.route}, {"begin", run_.begin}, {"margin", run_.margin}, {"drove", run_.drove}, {"stopped", run_.stopped}});
  return Json::object({{"at", at_}, {"away", away_}, {"number", number_}, {"next", next_}, {"route", nextRoute_}, {"run", std::move(run)}});
}

void RunLog::drives(int64_t now, int number, const std::string& route) {
  if (run_.begin && (run_.number != number || run_.route != route)) ends(now);
  if (!run_.begin) {
    const int64_t half = (now - at_) / 2;
    const bool guess = at_ && half >= 0 && half <= kGuessMs / 2;
    run_ = {number, route};
    run_.begin = planned(now, number) ? next_ : guess ? now - half : now;
    run_.margin = planned(now, number) ? 0 : guess ? half : -1;
  }
  run_.drove = at_ = now;
  run_.stopped = next_ = 0;
  number_ = number;
}

void RunLog::stands(int64_t now, int number, int64_t next, const std::string& route) {
  if (!run_.begin && planned(now, number) && now - next_ >= kLeastMs) run_ = {number, nextRoute_, next_, 0, 0, next_};   // all of it out of reach
  if (run_.begin) ends(now);
  at_ = now;
  number_ = number;
  next_ = next;
  nextRoute_ = route;
}

void RunLog::stopped(int64_t now) {
  if (!run_.stopped) run_.stopped = now;
  at_ = now;
}

/** Between when it was last known to drive and [now]. */
void RunLog::ends(int64_t now) {
  Run run = std::exchange(run_, {});
  const int64_t until = run.stopped ? run.stopped : now, from = std::max(run.drove, std::min(away_, until));
  if (std::abs(until - run.begin) < kNoneMs) return;
  if (until >= from && until - from <= kGuessMs) {
    run.end = from + (until - from) / 2;
    if (run.margin >= 0) run.margin += std::max(run.end - run.drove, until - run.end);
  }
  over_.push_back(std::move(run));
  if (over_.size() > kUndated) over_.erase(over_.begin());
}

std::vector<Json> RunLog::over(int64_t now) {
  const auto dated = [](int64_t at) { return !timeJson(at).isNull(); };
  if (clock_ && !dated(clock_) && dated(now)) {
    std::vector<int64_t*> all = {&at_, &away_, &next_};
    over_.push_back(std::move(run_));
    for (Run& r : over_) all.insert(all.end(), {&r.begin, &r.end, &r.drove, &r.stopped});
    for (int64_t* at : all)
      if (*at && !dated(*at)) *at += now - clock_;
    run_ = std::move(over_.back());
    over_.pop_back();
  }
  clock_ = now;
  std::vector<Json> all;
  if (dated(now))
    for (const Run& r : std::exchange(over_, {}))   // its begin first: the buttons look for it there (firmware/src/Runs.cpp)
      all.push_back(Json::object({{"begin", timeJson(r.begin)}, {"end", timeJson(r.end)}, {"margin", r.end && r.margin >= 0 ? Json(r.margin / 1000) : Json()}, {"route", known(r.route)}, {"number", r.number}}));
  return all;
}

std::optional<Json> RunLog::period(const std::map<std::string, std::string>& query) {
  Json period = Json::object({});
  for (const char* key : {"from", "to"}) {
    const auto given = query.find(key);
    if (given == query.end()) continue;
    const int64_t at = timeMs(given->second);
    if (!at) return std::nullopt;
    period.set(key, timeText(at));
  }
  return period;
}

Json RunLog::within(const Json& period, const Json& runs) {
  const std::string &from = period["from"].str(), &to = period["to"].str();
  Json all = Json::array();
  for (const Json& run : runs.items())
    if (const std::string& begin = run["begin"].str(); begin >= from && (to.empty() || begin < to)) all.add(run);
  return all;
}

}  // namespace agrigate
