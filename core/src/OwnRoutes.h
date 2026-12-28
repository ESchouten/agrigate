// A machine's own routes, step by step, as the API gives them (RouteSteps). They are read one step after the other, here
// or by a small device that has no room to keep them and passes each on: they are put together here.
#pragma once

#include <vector>

#include "Json.h"

namespace agrigate {

class OwnRoutes {
 public:
  /** [kept]: all() of the last time. */
  explicit OwnRoutes(const Json& kept) : all_(kept.isArray() ? kept : Json::array()) {}
  const Json& all() const { return all_; }
  Json numbers() const;
  /** A [part] of a route: {"number": 3, "from": 5, "steps": [..], "last": false}. With its last step it takes the place of
   *  what was known of that route; without any the machine does not have it (any more). True: all() is something else. */
  bool take(const Json& part);

 private:
  Json all_, its_ = Json::array();   // its_: the steps so far of the route [number_]
  int number_ = 0;                   // 0: a part of it was missed
};

}  // namespace agrigate
