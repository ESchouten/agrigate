#include "Icar.h"

#include "Moment.h"

namespace agrigate {
namespace icar {
namespace {

bool has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

InseminationType inseminationType(const std::string& t) {
  if (has(t, "Natural") || t == "Sire") return InseminationType::Bull;
  if (has(t, "mplant") || has(t, "mbryo")) return InseminationType::Embryo;
  if (has(t, "nsemination") || t == "AI") return InseminationType::Ai;
  return InseminationType::Unknown;
}

CheckResult checkResult(const std::string& r) {
  if (r == "Pregnant" || r == "Multiple") return CheckResult::Pregnant;
  if (r == "Empty" || r == "NotPregnant" || r == "Not Pregnant" || r == "Open") return CheckResult::NotPregnant;
  return CheckResult::Unknown;
}

HeatMethod heatMethod(const std::string& m) {
  if (m == "Visual") return HeatMethod::Visual;
  if (has(m, "ctivity") || has(m, "edometer") || has(m, "ensor")) return HeatMethod::Activity;
  return HeatMethod::Unknown;
}

std::string find(const std::map<std::string, std::string>& in, const std::string& key) {
  const auto it = in.find(key);
  return it == in.end() ? "" : it->second;
}

std::string dayOf(const Json& event) { return day(event["eventDateTime"].str()); }

void latest(std::string& date, const Json& event) {
  const std::string d = dayOf(event);
  if (d > date) date = d;
}

}  // namespace

const std::vector<std::pair<const char*, Read>> kEvents = {
    {"parturitions", [](Herd&, Animal& a, const Json& e) { latest(a.calvingDate, e); }},
    {"inseminations", [](Herd& h, Animal& a, const Json& e) {
       Insemination n;
       n.date = dayOf(e);
       n.sireCode = idOf(e["sireIdentifiers"], "nl.aicode");
       n.sireLifeNumber = idOf(e["sireIdentifiers"], "eu.bovine");
       n.sireName = find(h.sireByCode, n.sireCode);
       if (n.sireName.empty()) n.sireName = find(h.sireByLife, n.sireLifeNumber);
       n.type = inseminationType(e["inseminationType"].str());
       a.inseminations.push_back(std::move(n));
     }},
    {"pregnancy-checks", [](Herd&, Animal& a, const Json& e) { a.pregnancyChecks.push_back({dayOf(e), checkResult(e["result"].str())}); }},
    {"heats", [](Herd&, Animal& a, const Json& e) { a.heats.push_back({dayOf(e), heatMethod(e["heatDetectionMethod"].str())}); }},
    {"drying-offs", [](Herd&, Animal& a, const Json& e) { latest(a.dryOffDate, e); }},
    // T4C calls it "keep open", and sets the status back to open after a heat while the event stays
    {"do-not-breeds", [](Herd&, Animal& a, const Json& e) {
       if (e["doNotBreed"].str() != "false") latest(a.doNotBreedDate, e);
     }},
};

void Herd::add(const std::string& id, Animal a) {
  byId[id] = animals.size();
  animals.push_back(std::move(a));
}

Animal* Herd::animal(const Json& identifier) {
  const auto it = byId.find(identifier["id"].str());
  return it == byId.end() ? nullptr : &animals[it->second];
}

const Json& items(const Json& list) { return list["member"].type == Json::Array ? list["member"] : list["data"]; }

std::string idOf(const Json& identifiers, const char* scheme) {
  for (const Json& i : identifiers.items)
    if (i["scheme"].str() == scheme) return i["id"].str();
  return "";
}

void read(Herd& herd, const Json& list, Read event) {
  for (const Json& e : items(list).items)
    if (Animal* a = herd.animal(e["animal"])) event(herd, *a, e);
}

}  // namespace icar
}  // namespace agrigate
