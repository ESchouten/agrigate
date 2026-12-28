// A machine's own routes, step by step, as the API gives them (RouteSteps). They are read one step after the other, here
// or by a small device that has no room to keep them and passes each on: they are put together here. And how long the
// machine takes for each step, from the times that it was seen to begin and to end it: that says where it is within one.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <vector>

#include "Json.h"
#include "Model.h"

namespace agrigate {

class OwnRoutes {
 public:
  /** [kept], [took]: all() and took() of the last time. */
  explicit OwnRoutes(const Json& kept, const Json& took);
  const Json& all() const { return all_; }
  Json numbers() const;
  /** A [part] of a route: {"number": 3, "from": 5, "steps": [..], "last": false}. With its last step it takes the place of
   *  what was known of that route; without any the machine does not have it (any more). True: all() is something else. */
  bool take(const Json& part);

  /** Where the machine is, each time that it is looked at: how long its step takes is filled in, if [at] does not say it. */
  void follow(Driving& at);
  /** What is known of its steps now; null: nothing. */
  Json took() const;
  /** It learned something since this was asked last. */
  bool learned() { return std::exchange(learned_, false); }

 private:
  struct Took { double ms = 0; int times = 0; };
  using Steps = std::vector<Took>;
  const Json& stepsOf(int route) const;
  void learn(int route, int step, double ms);
  std::optional<double> takes(int route, int step) const;
  double speed(int route) const;

  Json all_, its_ = Json::array();   // its_: the steps so far of the route [number_]
  int number_ = 0;                   // 0: a part of it was missed
  std::map<int, Steps> took_;        // by route
  int route_ = 0, step_ = 0;         // where it was, the last time; 0: not known
  int64_t since_ = 0;                // stepSince of that
  bool learned_ = false;
};

}  // namespace agrigate
