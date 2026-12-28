#include "Model.h"

#include <algorithm>

#include "Moment.h"

namespace agrigate {
namespace {

template <class T, size_t N>
const char* word(const char* const (&words)[N], T value) {
  return words[(size_t)value];
}

/** The value that [j] is the word of, the first (Unknown) for another. */
template <class T, size_t N>
void read(const char* const (&words)[N], const Json& j, T& value) {
  const auto it = std::find(std::begin(words), std::end(words), j.str());
  value = it == std::end(words) ? T() : (T)(it - words);
}

std::optional<bool> yesNo(const Json& j) { return j.isNull() ? std::optional<bool>() : j.isTrue(); }

const char* const kKind[] = {"unknown", "milkingRobot", "manureRobot", "feedingRobot", "feedingStation", "gate"};
const char* const kState[] = {"unknown", "idle", "working", "cleaning", "paused", "assistance", "alarm", "emergency", "offline"};
const char* const kSeverity[] = {"unknown", "info", "warning", "error"};
const char* const kProduction[] = {"unknown", "milking", "dry", "young"};
const char* const kReproduction[] = {"unknown", "open", "inseminated", "pregnant", "doNotBreed"};
const char* const kInsemination[] = {"unknown", "ai", "diy", "bull", "embryo"};
const char* const kCheck[] = {"unknown", "pregnant", "notPregnant"};
const char* const kHeat[] = {"unknown", "visual", "activity"};

const std::pair<const char*, std::string Animal::*> kTexts[] = {
    {"id", &Animal::id}, {"number", &Animal::number}, {"name", &Animal::name}, {"lifeNumber", &Animal::lifeNumber}, {"workNumber", &Animal::workNumber},
    {"responder", &Animal::responder}, {"birthDate", &Animal::birthDate}, {"group", &Animal::group}, {"reproductionRaw", &Animal::reproductionRaw},
    {"calvingDate", &Animal::calvingDate}, {"expectedCalving", &Animal::expectedCalving}, {"dryOffDate", &Animal::dryOffDate}, {"doNotBreedDate", &Animal::doNotBreedDate}};
const std::pair<const char*, std::optional<double> Animal::*> kFigures[] = {
    {"lactation", &Animal::lactation}, {"daysInMilk", &Animal::daysInMilk}, {"pregnantDays", &Animal::pregnantDays}, {"daysSinceInsemination", &Animal::daysSinceInsemination},
    {"daysSinceHeat", &Animal::daysSinceHeat}, {"inseminationsThisLactation", &Animal::inseminationsThisLactation}};

template <class Event>
void oldestFirst(std::vector<Event>& events) {
  std::stable_sort(events.begin(), events.end(), [](const Event& a, const Event& b) { return a.date < b.date; });
}

/** Those of a day there is none of yet. */
template <class Event>
void addNew(std::vector<Event>& events, const std::vector<Event>& more) {
  for (const Event& e : more)
    if (std::none_of(events.begin(), events.end(), [&e](const Event& own) { return own.date == e.date; })) events.push_back(e);
}

template <class Event, class Fields>
Json list(const std::vector<Event>& events, Fields fields) {
  Json all = Json::array();
  for (const Event& e : events) all.add(fields(e));
  return all;
}

}  // namespace

const char* name(Kind k) { return word(kKind, k); }
const char* name(State s) { return word(kState, s); }

void Animal::settle() {
  oldestFirst(inseminations);
  oldestFirst(pregnancyChecks);
  oldestFirst(heats);
  // "Do not breed" holds until a calving or an insemination after it, whatever status the server kept
  if (doNotBreedDate < calvingDate || (!inseminations.empty() && doNotBreedDate < inseminations.back().date)) doNotBreedDate.clear();
  if (!doNotBreedDate.empty() && reproduction != Reproduction::Pregnant) reproduction = Reproduction::DoNotBreed;
}

void Animal::complete(const Animal& more) {
  if (production == Production::Unknown) production = more.production;
  if (reproduction == Reproduction::Unknown && more.reproduction != Reproduction::Unknown) {
    reproduction = more.reproduction;
    reproductionRaw = more.reproductionRaw;
  }
  // of an event that is not known here the count of days is the other's too
  const auto newer = [](const auto& own, const auto& others) { return !others.empty() && (own.empty() || own.back().date < others.back().date); };
  if (newer(inseminations, more.inseminations)) {
    daysSinceInsemination = more.daysSinceInsemination;
    inseminationsThisLactation = more.inseminationsThisLactation;
  }
  if (newer(heats, more.heats)) daysSinceHeat = more.daysSinceHeat;
  const bool pregnant = reproduction == Reproduction::Pregnant;   // else what is expected there is not so here
  for (const auto& t : kTexts)
    if ((this->*t.second).empty() && t.second != &Animal::reproductionRaw && (pregnant || t.second != &Animal::expectedCalving)) this->*t.second = more.*t.second;
  for (const auto& f : kFigures)
    if (!(this->*f.second) && (pregnant || f.second != &Animal::pregnantDays)) this->*f.second = more.*f.second;
  for (const Insemination& n : more.inseminations) {
    const auto same = std::find_if(inseminations.begin(), inseminations.end(), [&n](const Insemination& own) { return own.date == n.date; });
    if (same == inseminations.end()) {
      inseminations.push_back(n);
      continue;
    }
    if (same->type == InseminationType::Unknown) same->type = n.type;
    if (!same->sireName.empty() || !same->sireCode.empty() || !same->sireLifeNumber.empty()) continue;   // one bull, by one source
    same->sireName = n.sireName;
    same->sireCode = n.sireCode;
    same->sireLifeNumber = n.sireLifeNumber;
  }
  addNew(pregnancyChecks, more.pregnancyChecks);
  addNew(heats, more.heats);
  settle();
}

Json json(const Alarm& a) {
  return Json::object({{"time", timeJson(a.time)}, {"severity", word(kSeverity, a.severity)}, {"code", known(a.code)}, {"text", known(a.text)}});
}

Json json(const Milking& m) { return Json::object({{"kg", m.kg}, {"count", m.count}, {"failed", m.failed}}); }

Json json(const Driving& d) {
  return Json::object({{"schedule", d.schedule ? Json(*d.schedule) : Json()}, {"nextRun", known(d.nextRun)}, {"nextRunAt", timeJson(d.nextRunAt)}, {"route", known(d.route)}, {"step", d.step ? Json(d.step) : Json()}, {"stepSince", timeJson(d.stepSince)}, {"stepTakes", d.stepTakes},
                       {"routes", list(d.routes, [](const Route& r) { return Json::object({{"id", r.id}, {"name", known(r.name)}, {"runs", known(r.runs)}}); })}});
}

Json json(const Running& r) {
  return Json::object({{"what", r.what}, {"steps", list(r.steps, [](const std::string& s) { return Json(s); })}, {"done", r.done}, {"progress", r.progress}, {"cancellable", r.cancellable}});
}

Json json(const Ended& e) {
  return Json::object({{"what", e.what}, {"done", known(e.done)}, {"error", known(e.error)}, {"message", known(e.message)}, {"at", timeJson(e.at)}});
}

Json json(const Animal& a, bool lists) {
  Json j = Json::object({});
  for (const auto& t : kTexts) j.set(t.first, known(a.*t.second));
  for (const auto& f : kFigures) j.set(f.first, a.*f.second);
  j.set("production", word(kProduction, a.production));
  j.set("reproduction", word(kReproduction, a.reproduction));
  if (!lists) return j;
  j.set("inseminations", list(a.inseminations, [](const Insemination& n) {
    return Json::object({{"date", known(n.date)}, {"type", word(kInsemination, n.type)}, {"sireName", known(n.sireName)},
                         {"sireCode", known(n.sireCode)}, {"sireLifeNumber", known(n.sireLifeNumber)}});
  }));
  j.set("pregnancyChecks", list(a.pregnancyChecks, [](const PregnancyCheck& c) {
    return Json::object({{"date", known(c.date)}, {"result", word(kCheck, c.result)}});
  }));
  j.set("heats", list(a.heats, [](const Heat& h) { return Json::object({{"date", known(h.date)}, {"method", word(kHeat, h.method)}}); }));
  return j;
}

// ---- and back

State state(const std::string& word) {
  State s;
  read(kState, word, s);
  return s;
}

Alarm alarm(const Json& j) {
  Alarm a;
  a.time = timeMs(j["time"].str());
  read(kSeverity, j["severity"], a.severity);
  a.code = j["code"].str();
  a.text = j["text"].str();
  return a;
}

Machine machine(const Json& j) {
  Machine m;
  m.id = j["id"].str();
  m.name = j["name"].str();
  m.group = j["group"].str();
  read(kKind, j["kind"], m.kind);
  read(kState, j["state"], m.state);
  m.stateRaw = j["stateRaw"].str();
  m.language = j["language"].str();
  m.stateSince = timeMs(j["stateSince"].str());
  m.lastVisit = timeMs(j["lastVisit"].str());
  for (const Json& a : j["alarms"].items()) m.alarms.push_back(alarm(a));
  m.asks = j["asks"].str();
  m.batteryVolt = j["batteryVolt"].number();
  if (const Json& k = j["milking"]; !k.isNull()) m.milking = Milking{k["kg"].number(), k["count"].number(), k["failed"].number()};
  if (const Json& k = j["driving"]; !k.isNull()) {
    Driving& d = m.driving.emplace();
    d.schedule = yesNo(k["schedule"]);
    d.nextRun = k["nextRun"].str();
    d.nextRunAt = timeMs(k["nextRunAt"].str());
    d.route = k["route"].str();
    d.step = (int)k["step"].num(0);
    d.stepSince = timeMs(k["stepSince"].str());
    d.stepTakes = k["stepTakes"].number();
    for (const Json& r : k["routes"].items()) d.routes.push_back({r["id"].str(), r["name"].str(), r["runs"].str()});
  }
  for (const Json& word : j["can"].items()) m.can.push_back(word.str());
  if (const Json& k = j["running"]; !k.isNull()) {
    Running& r = m.running.emplace();
    r.what = k["what"].str();
    for (const Json& step : k["steps"].items()) r.steps.push_back(step.str());
    r.done = (size_t)std::max(k["done"].num(0), 0.0);
    r.progress = k["progress"].number();
    r.cancellable = k["cancellable"].isTrue();
  }
  if (const Json& k = j["lastCommand"]; !k.isNull())
    m.lastCommand = Ended{k["what"].str(), k["done"].str(), k["error"].str(), k["message"].str(), timeMs(k["at"].str())};
  m.online = j["online"].isTrue();
  m.updated = timeMs(j["updated"].str());
  return m;
}

Animal animal(const Json& j) {
  Animal a;
  for (const auto& t : kTexts) a.*t.second = j[t.first].str();
  for (const auto& f : kFigures) a.*f.second = j[f.first].number();
  read(kProduction, j["production"], a.production);
  read(kReproduction, j["reproduction"], a.reproduction);
  for (const Json& e : j["inseminations"].items()) {
    a.inseminations.push_back({e["date"].str(), e["sireName"].str(), e["sireCode"].str(), e["sireLifeNumber"].str()});
    read(kInsemination, e["type"], a.inseminations.back().type);
  }
  for (const Json& e : j["pregnancyChecks"].items()) {
    a.pregnancyChecks.push_back({e["date"].str()});
    read(kCheck, e["result"], a.pregnancyChecks.back().result);
  }
  for (const Json& e : j["heats"].items()) {
    a.heats.push_back({e["date"].str()});
    read(kHeat, e["method"], a.heats.back().method);
  }
  return a;
}

}  // namespace agrigate
