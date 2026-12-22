// The API as it was until version 1.6 (/api/clean/..., and before 1.6.223 /api/...): an app that was not
// updated yet still finds its robot. What it asks, in the words of the API of now, and the answer in its own.
// No hardware code.
#pragma once
#include <cctype>
#include <cmath>
#include <cstring>
#include <string>

#include "Farm.h"

namespace old {

/** What the robot is asked for [method] [path], "POST routes/A/button" or "GET " (only how it was last seen);
 *  "" for what is not of the old API. */
inline std::string call(const std::string& method, const std::string& path) {
  for (const std::string root : {"/api/clean/", "/api/"}) {
    if (path.rfind(root, 0) != 0) continue;
    const std::string what = path.substr(root.size());
    if (method == "GET") return what == "status" ? "GET " : what == "status/fresh" ? "POST refresh" : "";
    if (method != "POST") return "";
    if (what == "stop" || what == "answer/yes" || what == "answer/no") return "POST " + what;
    if (what == "planning/on" || what == "planning/off") return "POST schedule" + what.substr(8);
    if (what.rfind("route/", 0) == 0 && what.size() > 6 && std::strchr("ABCDabcd", what[6])) {
      const std::string then = what.substr(7);
      const std::string route = std::string("POST routes/") + (char)std::toupper((unsigned char)what[6]);
      return then.empty() ? route + "/button" : then == "/dryRun" ? route + "/check" : "";
    }
  }
  return "";
}

/** [age]: milliseconds since the robot was seen as [m]; -1: it was not. */
inline agrigate::Json answer(const agrigate::Answer& a, const agrigate::Machine& m, int64_t age) {
  using agrigate::Json;
  static const struct { const char *now, *then; } faults[] = {
      {"unreachable", "NotFound"}, {"loginRejected", "AuthRejected"}, {"busy", "Busy"}, {"noConfirmation", "NoConfirmation"}, {"cancelled", "Cancelled"}};
  Json fault;
  if (a.status != 200) {
    fault = "Failed";
    for (const auto& f : faults)
      if (a.body["error"].str() == f.now) fault = f.then;
  }
  Json status;
  if (age >= 0 && m.cleaning) {
    const agrigate::Cleaning& c = *m.cleaning;
    status = Json::object({{"planning", c.schedule ? Json(*c.schedule) : Json()}, {"nextRun", c.nextRun},
                           {"batteryMv", c.batteryVolt ? Json((int)std::lround(*c.batteryVolt * 1000)) : Json()}, {"activity", c.activity}, {"route", c.route},
                           {"busy", m.state != agrigate::State::Idle}, {"driving", m.state == agrigate::State::Working}, {"finishQuestion", c.finishRoute}});
  }
  return Json::object({{"ok", a.status == 200}, {"fault", fault}, {"message", a.body["message"].str()}, {"age", status.isNull() ? Json() : Json(age / 1000)}, {"status", status}});
}

}  // namespace old
