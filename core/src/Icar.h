// The lists of the ICAR Animal Data Exchange standard (icar.org) that farm servers offer: an
// animal's events (calvings, inseminations, ...), each naming its animal by an ICAR identifier.
// For the drivers whose server has them (drivers/t4c, drivers/fullsense).
#pragma once

#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "Json.h"
#include "Model.h"

namespace agrigate {
namespace icar {

/** The herd being read: each animal by the id its server gives it in ICAR (a life number on one
 *  server, its own id on another), and the sires' names, if the server lists its sires. */
struct Herd {
  std::vector<Animal>& animals;
  std::map<std::string, size_t> byId;
  std::map<std::string, std::string> sireByCode, sireByLife;

  explicit Herd(std::vector<Animal>& a) : animals(a) {}
  void add(const std::string& id, Animal a);
  /** The animal an ICAR identifier ({"id", "scheme"}) names; null for one not in the herd. */
  Animal* animal(const Json& identifier);
};

/** The items of an ICAR list: {"member": [...]} as the standard has it, or a server's own
 *  envelope {"data": [...]}. */
const Json& items(const Json& list);

/** The id of the identifier with [scheme] in a list of identifiers; "" if there is none. */
std::string idOf(const Json& identifiers, const char* scheme);

/** The lists of events: a list's name in its address, and what one of its events says of its animal. */
using Read = void (*)(Herd&, Animal&, const Json& event);
extern const std::vector<std::pair<const char*, Read>> kEvents;

/** Reads the answer that is such a list into the herd. */
void read(Herd& herd, const Json& list, Read event);

}  // namespace icar
}  // namespace agrigate
