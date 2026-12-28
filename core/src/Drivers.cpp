// Every driver in this build: add a new one (drivers/<name>/src) here.
#include "Source.h"

namespace agrigate {

extern const Driver discovery, t4c, fullsense, astronaut, delpro, vc3, dairyplan, crv_, icar_, another;

const std::vector<const Driver*>& drivers() {
  static const std::vector<const Driver*> all = {&discovery, &t4c, &fullsense, &astronaut, &delpro, &vc3, &dairyplan, &crv_, &icar_, &another};
  return all;
}

}  // namespace agrigate
