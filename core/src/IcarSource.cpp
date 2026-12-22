#include "IcarSource.h"

namespace agrigate {
namespace {

constexpr int kPages = 1000;   // of one list: more is a server that does not stop

/** [query] with its [key] set to [value]. */
std::string with(std::string query, const std::string& key, const std::string& value) {
  const size_t at = ("&" + query).find("&" + key + "=");
  if (at == std::string::npos) return query + (query.empty() ? "" : "&") + key + "=" + value;
  const size_t from = at + key.size() + 1;
  return query.replace(from, std::min(query.find('&', from), query.size()) - from, value);
}

/** What asks for the page after this one; "" after the last. The server's link to it, of which only the
 *  query is taken: it goes to the server and the farm that were asked. Without a link the page after its
 *  number, that a server may count from 0. [number]: how many were read. */
std::string following(const Json& view, const std::string& query, int number) {
  const std::string& link = view["next"].str();
  const size_t mark = link.find('?');
  if (mark != std::string::npos) {
    std::string next;
    for (char c : link.substr(mark + 1)) next += c == ' ' ? std::string("%20") : std::string(1, c);
    return next;
  }
  const int current = (int)view["currentPage"].num(-1);
  if (current < 0 || number >= view["totalPages"].num(0)) return "";
  return with(query, "currentPage", std::to_string(current + 1));
}

}  // namespace

void IcarSource::withFarm(std::function<void(const std::string&)> then, bool optional) {
  get(root_ + "/locations", [this, then, optional](const Json& answer) {
    const std::string farm = path(icar::items(answer).at(0));
    if (!farm.empty()) return then(root_ + farm + "/");
    if (!optional) fail(Fault::Unexpected, "ICAR: the server lists no farm");
  }, optional);
}

std::string IcarSource::path(const Json& location) {
  const Json& id = location["identifier"];
  return id["id"].str().empty() ? "" : "/locations/" + escape(id["scheme"].str()) + "/" + escape(id["id"].str());
}

void IcarSource::each(const std::string& list, const std::string& query, std::function<void(const Json&)> item, std::function<void()> then, bool optional) {
  ask(list, query, 1, std::move(item), std::move(then), optional);
}

void IcarSource::ask(const std::string& list, const std::string& query, int number, std::function<void(const Json&)> item, std::function<void()> then, bool optional) {
  get(list + (query.empty() ? "" : "?") + query, [=](const Json& answer) {
    const Json& items = icar::items(answer);
    for (const Json& i : items.items()) item(i);
    const std::string next = items.items().empty() ? "" : following(answer["view"], query, number);
    if (next.empty()) return then();
    if (number == kPages || next == query) return fail(Fault::Unexpected, "GET " + list + ": there is no end to its pages");
    ask(list, next, number + 1, item, then, optional);
  }, optional);
}

void IcarSource::readMilkings(const std::string& farm, const std::string& page, std::function<std::string(const Json&)> machine,
                              std::function<void(const icar::Milkings&)> then, bool optional) {
  const int64_t from = now - kDayMs;
  const auto milkings = std::make_shared<icar::Milkings>();
  each(farm + "milking-visits", page + "&meta-modified-from=" + timeText(from).substr(0, 19) + "Z", [from, machine, milkings](const Json& v) {
    if (timeMs(v["milkingStartingDateTime"].str()) < from) return;   // changed lately, milked before
    const std::string on = machine(v);
    if (!on.empty()) milkings->add(on, v);
  }, [then, milkings] { then(*milkings); }, optional);
}

// The animals, then what the other lists know of them. What is counted from those is counted again after
// each: any of them may be missing.
void IcarSource::readAnimals() {
  withFarm([this](const std::string& farm) {
    herd_ = std::make_unique<icar::Herd>(found.animals);
    each(farm + "animals", page(), [this](const Json& a) {
      if (a["status"].str() == "Dead" || a["status"].str() == "OffFarm") return;
      herd_->add(a["identifier"]["id"].str(), animal(a));
      herd_->also(a["identifier"]);
      for (const Json& i : a["alternativeIdentifiers"].items()) herd_->also(i);
    }, [this, farm] {
      const auto count = [this] { for (Animal& a : found.animals) icar::count(a, now); };
      for (const auto& list : lists()) {
        const icar::Read event = list.second;
        each(farm + list.first, page(), [this, event](const Json& e) { icar::read(*herd_, e, event); }, count, true);
      }
      const auto any = std::make_shared<bool>(false);
      each(farm + "lactations", page(), [this, any](const Json& l) {
        *any = true;
        icar::read(*herd_, l, icar::lactation);
      }, [this, any, count] {
        if (*any) herd_->young();
        count();
      }, true);
    }, false);
  }, false);
}

}  // namespace agrigate
