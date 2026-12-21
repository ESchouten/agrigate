// Every driver in this build: add a new one (drivers/<name>/src) here.
#include "Source.h"

namespace agrigate {

extern const Driver t4c, fullsense, astronaut, vc3, dairyplan;

const std::vector<const Driver*>& drivers() {
  static const std::vector<const Driver*> all = {&t4c, &fullsense, &astronaut, &vc3, &dairyplan};
  return all;
}

}  // namespace agrigate
