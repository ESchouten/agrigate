#include "OwnRoutes.h"

namespace agrigate {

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

}  // namespace agrigate
