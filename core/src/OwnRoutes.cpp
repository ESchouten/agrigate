#include "OwnRoutes.h"

#include <algorithm>
#include <cmath>

namespace agrigate {
namespace {

constexpr double kSpeed = 0.2, kTurn = 20;   // meters and degrees in a second, until it is known better
constexpr double kStartMs = 1000;            // of each step it stands still
constexpr double kLeastMs = 1500;
constexpr double kShortestMs = 300, kLongestMs = 900000;   // what is taken for the time of a step
constexpr double kStraight = 2;              // a step has to be so long to tell how fast it drives, in meters
constexpr int kSure = 3;                     // seen less often: a cow may have been in its way

}  // namespace

OwnRoutes::OwnRoutes(const Json& kept, const Json& took) : all_(kept.isArray() ? kept : Json::array()) {
  for (const Json& r : took.items()) {
    Steps& steps = took_[(int)r["number"].num(0)];
    for (const Json& s : r["steps"].items()) steps.push_back({s["ms"].num(0), (int)s["times"].num(0)});
  }
}

Json OwnRoutes::numbers() const {
  Json n = Json::array();
  for (const Json& r : all_.items()) n.add(r["number"]);
  return n;
}

bool OwnRoutes::take(const Json& part) {
  const int number = (int)part["number"].num(0);
  const size_t from = (size_t)part["from"].num(0);
  if (from == 1) {
    number_ = number;
    its_ = Json::array();
  }
  if (number != number_ || from != its_.items().size() + 1) {
    number_ = 0;
    return false;
  }
  for (const Json& step : part["steps"].items()) its_.add(step);
  if (!part["last"].isTrue()) return false;
  if (stepsOf(number).dump() != its_.dump()) took_.erase(number);   // another way now
  Json all = Json::array();
  const auto add = [&] {
    if (!its_.items().empty()) all.add(Json::object({{"number", number}, {"steps", std::exchange(its_, Json::array())}}));
  };
  for (const Json& r : all_.items()) {
    const int n = (int)r["number"].num(0);
    if (n > number) add();
    if (n != number) all.add(r);
  }
  add();
  all_ = std::move(all);
  number_ = 0;
  return true;
}

const Json& OwnRoutes::stepsOf(int route) const {
  static const Json none = Json::array();
  for (const Json& r : all_.items())
    if ((int)r["number"].num(0) == route) return r["steps"];
  return none;
}

void OwnRoutes::follow(Driving& at, int64_t now) {
  const bool digits = !at.route.empty() && at.route.size() <= 2 && std::all_of(at.route.begin(), at.route.end(), [](unsigned char c) { return c >= '0' && c <= '9'; });
  const int route = digits ? std::stoi(at.route) : 0, step = route ? at.step : 0;
  if (!step) return lose();
  if (route != route_ || step != step_) {
    const bool next = route == route_ && step == step_ + 1;
    if (next && since_) learn(route, step_, (double)(now - since_));
    since_ = next ? now : 0;
    route_ = route;
    step_ = step;
  }
  if (!at.stepSince) at.stepSince = since_;
  if (!at.stepTakes) at.stepTakes = takes(route, step);
}

void OwnRoutes::learn(int route, int step, double ms) {
  if (ms < kShortestMs || ms > kLongestMs || step > (int)stepsOf(route).items().size()) return;
  Steps& steps = took_[route];
  if ((int)steps.size() < step) steps.resize((size_t)step);
  Took& t = steps[(size_t)step - 1];
  if (t.times >= kSure) ms = std::min(ms, 2 * t.ms);   // it had to wait: that says little of the next time
  t.times = std::min(t.times + 1, kSure);
  t.ms += (ms - t.ms) / t.times;
  learned_ = true;
}

/** In seconds; none: how far the step goes is not known, nor was it seen. */
std::optional<double> OwnRoutes::takes(int route, int step) const {
  const auto& all = stepsOf(route).items();
  if (step > (int)all.size()) return {};
  const Json& s = all[(size_t)step - 1];
  const bool turns = s["kind"].str() == "corner";
  std::optional<double> guess;
  if (s["distance"].isNumber() || turns) {
    const double arc = s["radius"].num(0) * std::abs(s["angle"].num(0)) * 3.14159 / 180;
    guess = std::max(kLeastMs, kStartMs + 1000 * ((std::abs(s["distance"].num(0)) + std::abs(s["back"].num(0)) + arc) / speed(route) + (turns ? std::abs(s["angle"].num(0)) / kTurn : 0)));
  }
  const auto seen = took_.find(route);
  if (seen == took_.end() || (int)seen->second.size() < step || !seen->second[(size_t)step - 1].times) return guess ? std::optional<double>(*guess / 1000) : std::nullopt;
  const Took& t = seen->second[(size_t)step - 1];
  return (t.times < kSure && guess ? std::min(t.ms, *guess * 1.5 + 5000) : t.ms) / 1000;
}

/** In meters a second, by the steps that were seen: the middle one of this route, that has a speed of its own, else of all. */
double OwnRoutes::speed(int route) const {
  std::vector<double> own, all;
  for (const auto& [number, steps] : took_) {
    const auto& its = stepsOf(number).items();
    for (size_t i = 0; i < steps.size() && i < its.size(); i++) {
      const double far = its[i]["distance"].num(0), ms = steps[i].ms - kStartMs;
      if (!steps[i].times || far < kStraight || ms <= 0) continue;
      all.push_back(far * 1000 / ms);
      if (number == route) own.push_back(all.back());
    }
  }
  std::vector<double>& of = own.size() >= (size_t)kSure ? own : all;
  if (of.size() < (size_t)kSure) return kSpeed;
  std::sort(of.begin(), of.end());
  return of[of.size() / 2];
}

Json OwnRoutes::took() const {
  if (took_.empty()) return Json();
  Json all = Json::array();
  for (const auto& [number, steps] : took_) {
    Json its = Json::array();
    for (const Took& t : steps) its.add(Json::object({{"ms", std::round(t.ms)}, {"times", t.times}}));
    all.add(Json::object({{"number", number}, {"steps", std::move(its)}}));
  }
  return all;
}

}  // namespace agrigate
