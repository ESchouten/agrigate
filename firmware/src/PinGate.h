// Who may use the API: whoever knows the robot's own PIN (without one the robot cannot be used either: open).
// No hardware code.
#pragma once
#include <cstdint>
#include <string>

class PinGate {
 public:
  /** [authorization]: that header's value. 200, 401, or for a minute 429 after five different wrong ones. */
  int check(const std::string& authorization, const std::string& pin, uint32_t now) {
    if (closed_ && int32_t(now - until_) < 0) return 429;
    closed_ = false;
    const std::string bearer = "Bearer ";
    const std::string given = authorization.rfind(bearer, 0) == 0 ? authorization.substr(bearer.size()) : "";
    if (pin.empty() || given == pin) {
      wrong_ = 0;
      return 200;
    }
    if (given.empty() || (wrong_ && given == last_)) return 401;   // the same again is a phone with an old PIN, not a guess
    last_ = given;
    if (++wrong_ >= 5) {
      wrong_ = 0;
      closed_ = true;
      until_ = now + 60000;
    }
    return 401;
  }

 private:
  int wrong_ = 0;
  std::string last_;
  bool closed_ = false;
  uint32_t until_ = 0;
};
