// The lists of the ICAR Animal Data Exchange standard (icar.org) that farm servers offer: an
// animal's events (calvings, inseminations, ...), each naming its animal by an ICAR identifier.
// What their items mean; a server that is read by them as a whole is an IcarSource.
#pragma once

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

  std::map<std::string, std::string> breedAgain;   // the last time that "do not breed" was taken back, by her id

  explicit Herd(std::vector<Animal>& a) : animals(a) {}
  void add(const std::string& id, Animal a);
  /** Another identifier of the animal that was added last. */
  void also(const Json& identifier);
  /** The animal an ICAR identifier ({"id", "scheme"}) names; null for one not in the herd. */
  Animal* animal(const Json& identifier);
  /** All lactations were read: an animal without one never calved. */
  void young();
};

/** The items of an ICAR list: {"member": [...]} as the standard has it, or a server's own
 *  envelope {"data": [...]}. */
const Json& items(const Json& list);

/** The id of the identifier with [scheme] in a list of identifiers; "" if there is none. */
std::string idOf(const Json& identifiers, const char* scheme);

/** Her official number, from a list of identifiers: that of a scheme for one, or else one that has the
 *  form of the European ("NL 123456789"); "" if there is none. */
std::string lifeNumber(const Json& identifiers);
/** A life number as it was once typed in ("NL 1234 5678 9", "NL123456789", spaces around it): "NL 123456789". */
std::string lifeNumber(const std::string& typed);

/** An animal from its item in the list "animals". */
Animal animal(const Json& item);

/** The figures of a list of milkings ("milking-visits"), for each machine they were on. */
class Milkings {
 public:
  void add(const std::string& machine, const Json& visit);
  /** Sets the machine's figures and its last visit; all 0 for one without a milking. */
  void put(const std::string& machine, Machine& m) const;
  /** The machines there were milkings on. */
  std::vector<std::string> machines() const;

 private:
  struct Sum { double kg = 0, complete = 0, incomplete = 0, unsaid = 0; int64_t last = 0; };
  std::map<std::string, Sum> of_;
  // Whether a milking was complete need not be said. Some servers leave out what is false: once it is
  // said of one, a milking of which it is not said was not. Said of none, it is not known.
  bool said_ = false;
};

/** The lists of events: a list's name in its address, and what one of its events says of its animal. */
using Read = void (*)(Herd&, Animal&, const Json& event);
extern const std::vector<std::pair<const char*, Read>> kEvents;

/** The same for the lists "lactations" and "gestations". */
void lactation(Herd& herd, Animal& a, const Json& lactation);
void gestation(Herd& herd, Animal& a, const Json& gestation);

/** Reads one item of such a list, or all of an answer, into the herd. */
void read(Herd& herd, const Json& item, Read event);
void readAll(Herd& herd, const Json& list, Read event);

/** What the lists do not count themselves, counted from the events on the day of the read (UTC). */
void count(Animal& a, int64_t now);

}  // namespace icar
}  // namespace agrigate
