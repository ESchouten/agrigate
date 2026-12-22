// A server that offers its farm in the ICAR Animal Data Exchange standard (icar.org, "ADE"), as its
// "location based" API: /locations/<scheme>/<id>/animals, .../milking-visits and so on, page by page.
// The herd is read here, once; a make whose server is nearly that (drivers/fullsense) says what is its own.
#pragma once

#include <memory>

#include "HttpSource.h"
#include "Icar.h"

namespace agrigate {

class IcarSource : public HttpSource {
 protected:
  /** [root]: what stands before "/locations" on this server. */
  IcarSource(const Driver& driver, const Settings& settings, const char* root) : HttpSource(driver, settings), root_(root) {}

  /** Goes on with the address of the farm's lists: here the first farm that the server lists. [optional]:
   *  without one there is nothing to do. */
  virtual void withFarm(std::function<void(const std::string& farm)> then, bool optional);
  /** "/locations/<scheme>/<id>" of an item of the list of farms; "" if it is none. */
  static std::string path(const Json& location);

  /** Every item of a list, page by page; [then]: when it was read to the end, so not for an [optional]
   *  list that is not there, or not whole. [query]: "a=b&c=d". */
  void each(const std::string& list, const std::string& query, std::function<void(const Json& item)> item, std::function<void()> then, bool optional);

  /** The milkings of the last 24 hours; the server is asked for what changed since. [page]: as page().
   *  [machine]: the one that a milking was on; "": none that is wanted. */
  void readMilkings(const std::string& farm, const std::string& page, std::function<std::string(const Json& visit)> machine,
                    std::function<void(const icar::Milkings&)> then, bool optional);

  void readAnimals() override;
  /** Asked with every list of the herd: how long a page may be. */
  virtual const char* page() const { return ""; }
  /** The lists besides the animals and their lactations. */
  virtual std::vector<std::pair<const char*, icar::Read>> lists() const { return icar::kEvents; }
  /** An animal, from its item: for the numbers that a server gives in schemes of its own. */
  virtual Animal animal(const Json& item) const { return icar::animal(item); }

 private:
  void ask(const std::string& list, const std::string& query, int number, std::function<void(const Json&)> item, std::function<void()> then, bool optional);

  const std::string root_;
  std::unique_ptr<icar::Herd> herd_;   // the one being read
};

}  // namespace agrigate
