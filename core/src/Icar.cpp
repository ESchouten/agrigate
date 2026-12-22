#include "Icar.h"

#include <algorithm>
#include <cstring>

#include "Moment.h"

namespace agrigate {
namespace icar {
namespace {

bool has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

InseminationType inseminationType(const std::string& t) {
  if (has(t, "Natural") || has(t, "Bull") || t == "Sire") return InseminationType::Bull;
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
  if (has(m, "ctivity") || has(m, "edometer") || has(m, "ensor") || m == "Collar" || m == "EarTag" || m == "Bolus") return HeatMethod::Activity;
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

Production production(const std::string& lactation) {
  if (lactation == "Fresh" || lactation == "Early" || lactation == "Lactating") return Production::Milking;
  if (lactation == "Dry") return Production::Dry;
  return Production::Unknown;
}

Reproduction reproduction(const std::string& r) {
  if (r == "Open" || r == "NotPregnant" || r == "Birthed") return Reproduction::Open;
  if (r == "Inseminated") return Reproduction::Inseminated;
  if (r == "Pregnant" || r == "PregnantMultipleFoetus") return Reproduction::Pregnant;
  if (r == "DoNotBreed") return Reproduction::DoNotBreed;
  return Reproduction::Unknown;
}

bool letter(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
bool digit(char c) { return c >= '0' && c <= '9'; }

/** "FI000013587939", "NL 1234 5678 9", "SE-801-2137-4" */
bool european(const std::string& id) {
  if (id.size() < 10 || !letter(id[0]) || !letter(id[1])) return false;
  return std::count_if(id.begin() + 2, id.end(), digit) >= 8 && std::all_of(id.begin() + 2, id.end(), [](char c) { return digit(c) || c == ' ' || c == '-'; });
}

std::string key(const Json& identifier) { return identifier["scheme"].str() + "\n" + identifier["id"].str(); }

}  // namespace

const std::vector<std::pair<const char*, Read>> kEvents = {
    {"parturitions", [](Herd&, Animal& a, const Json& e) { latest(a.calvingDate, e); }},
    {"inseminations", [](Herd& h, Animal& a, const Json& e) {
       Insemination n;
       n.date = dayOf(e);
       n.sireCode = idOf(e["sireIdentifiers"], "nl.aicode");
       n.sireLifeNumber = idOf(e["sireIdentifiers"], "eu.bovine");
       if (n.sireLifeNumber.empty()) n.sireLifeNumber = lifeNumber(e["sireIdentifiers"]);
       n.sireName = find(h.sireByCode, n.sireCode);
       if (n.sireName.empty()) n.sireName = find(h.sireByLife, n.sireLifeNumber);
       if (n.sireName.empty()) n.sireName = e["sireOfficialName"].str();
       n.type = inseminationType(e["inseminationType"].str());
       if (n.type == InseminationType::Ai && e["doItYourself"].isTrue()) n.type = InseminationType::Diy;
       a.inseminations.push_back(std::move(n));
     }},
    {"pregnancy-checks", [](Herd&, Animal& a, const Json& e) { a.pregnancyChecks.push_back({dayOf(e), checkResult(e["result"].str())}); }},
    {"heats", [](Herd&, Animal& a, const Json& e) { a.heats.push_back({dayOf(e), heatMethod(e["heatDetectionMethod"].str())}); }},
    {"drying-offs", [](Herd&, Animal& a, const Json& e) { latest(a.dryOffDate, e); }},
    // T4C calls it "keep open", and sets the status back to open after a heat while the event stays
    {"do-not-breeds", [](Herd& h, Animal& a, const Json& e) {
       std::string& again = h.breedAgain[a.id];
       latest(e["doNotBreed"].str() == "false" ? again : a.doNotBreedDate, e);
       if (a.doNotBreedDate <= again) a.doNotBreedDate.clear();
     }},
};

void Herd::add(const std::string& id, Animal a) {
  byId[id] = animals.size();
  animals.push_back(std::move(a));
}

void Herd::also(const Json& identifier) { byId.emplace(key(identifier), animals.size() - 1); }

Animal* Herd::animal(const Json& identifier) {
  auto it = byId.find(key(identifier));
  if (it == byId.end()) it = byId.find(identifier["id"].str());
  return it == byId.end() ? nullptr : &animals[it->second];
}

void Herd::young() {
  for (Animal& a : animals) {
    if (a.lactation) continue;
    a.lactation = 0;
    if (a.production != Production::Milking) a.production = Production::Young;
  }
}

const Json& items(const Json& list) { return list["member"].isArray() ? list["member"] : list["data"]; }

std::string idOf(const Json& identifiers, const char* scheme) {
  for (const Json& i : identifiers.items())
    if (i["scheme"].str() == scheme) return i["id"].str();
  return "";
}

std::string lifeNumber(const Json& identifiers) {
  static const char* const kSchemes[] = {"eu.bovine", "eu.animalId", "uk.cts.eartag", "us.bovine", "usa.ain", "ca.bovine", "au.nlis", "nz.digad.birthid", "dk.animalnumber"};
  for (const char* scheme : kSchemes) {
    const std::string id = idOf(identifiers, scheme);
    if (!id.empty()) return lifeNumber(id);
  }
  for (const Json& i : identifiers.items())
    if (european(i["id"].str())) return lifeNumber(i["id"].str());
  return "";
}

std::string lifeNumber(const std::string& typed) {
  std::string o;
  for (char c : typed)
    if (!strchr(" \t\r\n", c)) o += c;
  if (o.size() > 2 && letter(o[0]) && letter(o[1]) && digit(o[2])) o.insert(2, " ");
  return o;
}

Animal animal(const Json& item) {
  Animal a;
  a.id = item["identifier"]["id"].str();
  a.number = item["managementTag"].str();
  a.name = item["name"].str();
  Json own = Json::array();
  own.add(item["identifier"]);
  a.lifeNumber = lifeNumber(own);
  if (a.lifeNumber.empty()) a.lifeNumber = lifeNumber(item["alternativeIdentifiers"]);
  a.responder = idOf(item["alternativeIdentifiers"], "std.iso.11785");
  a.birthDate = day(item["birthDate"].str());
  a.production = production(item["lactationStatus"].str());
  a.reproductionRaw = item["reproductionStatus"].str();
  a.reproduction = reproduction(a.reproductionRaw);
  return a;
}

void Milkings::add(const std::string& machine, const Json& visit) {
  Sum& sum = of_[machine];
  const Json &kg = visit["milkingMilkWeight"], &complete = visit["milkingComplete"];
  sum.kg += kg["value"].num(0) / (kg["unitCode"].str() == "GRM" ? 1000 : 1);
  if (complete.isNull()) sum.unsaid++;
  else (complete.isTrue() ? sum.complete : sum.incomplete)++;
  said_ = said_ || !complete.isNull();
  sum.last = std::max(sum.last, timeMs(visit["milkingStartingDateTime"].str()));
}

void Milkings::put(const std::string& machine, Machine& m) const {
  const auto it = of_.find(machine);
  const Sum sum = it == of_.end() ? Sum() : it->second;
  m.milking = Milking{sum.kg, sum.complete, sum.incomplete};
  if (said_) *m.milking->failed += sum.unsaid;
  else *m.milking->count += sum.unsaid;
  if (!said_ && sum.unsaid) m.milking->failed.reset();
  m.lastVisit = sum.last;
}

std::vector<std::string> Milkings::machines() const {
  std::vector<std::string> all;
  for (const auto& m : of_) all.push_back(m.first);
  return all;
}

void lactation(Herd&, Animal& a, const Json& l) {
  if (l["parity"].num(0) > a.lactation.value_or(-1)) a.lactation = l["parity"].number();
  a.calvingDate = std::max(a.calvingDate, day(l["beginDate"].str()));
}

void gestation(Herd&, Animal& a, const Json& g) {
  if (a.reproduction == Reproduction::Pregnant) a.expectedCalving = std::max(a.expectedCalving, day(g["expectedCalvingDate"].str()));
}

void read(Herd& herd, const Json& item, Read event) {
  if (Animal* a = herd.animal(item["animal"])) event(herd, *a, item);
}

void readAll(Herd& herd, const Json& list, Read event) {
  for (const Json& e : items(list).items()) read(herd, e, event);
}

void count(Animal& a, int64_t now) {
  const int64_t today = timeMs(timeText(now).substr(0, 10));
  const auto days = [today](const std::string& date) -> std::optional<double> {
    if (date.empty()) return std::nullopt;
    return (double)((today - timeMs(date)) / kDayMs);
  };
  std::string insemination, heat;
  double sinceCalving = 0;
  for (const auto& n : a.inseminations) {
    insemination = std::max(insemination, n.date);
    sinceCalving += n.date > a.calvingDate;
  }
  for (const auto& h : a.heats) heat = std::max(heat, h.date);
  a.daysSinceInsemination = days(insemination);
  a.daysSinceHeat = days(heat);
  if (a.reproduction == Reproduction::Pregnant) a.pregnantDays = days(insemination);
  if (a.production == Production::Milking) {
    a.daysInMilk = days(a.calvingDate);
    a.inseminationsThisLactation = sinceCalving;
  }
}

}  // namespace icar
}  // namespace agrigate
