#include "Model.h"

#include <algorithm>

#include "Moment.h"

namespace agrigate {
namespace {

template <class T, size_t N>
const char* word(const char* const (&words)[N], T value) {
  return words[(size_t)value];
}

const char* const kSeverity[] = {"unknown", "info", "warning", "error"};
const char* const kProduction[] = {"unknown", "milking", "dry", "young"};
const char* const kReproduction[] = {"unknown", "open", "inseminated", "pregnant", "doNotBreed"};
const char* const kInsemination[] = {"unknown", "ai", "diy", "bull", "embryo"};
const char* const kCheck[] = {"unknown", "pregnant", "notPregnant"};
const char* const kHeat[] = {"unknown", "visual", "activity"};

template <class Event>
void oldestFirst(std::vector<Event>& events) {
  std::stable_sort(events.begin(), events.end(), [](const Event& a, const Event& b) { return a.date < b.date; });
}

template <class Event, class Fields>
Json list(const std::vector<Event>& events, Fields fields) {
  Json all = Json::array();
  for (const Event& e : events) all.add(fields(e));
  return all;
}

}  // namespace

const char* name(Kind k) {
  static const char* const words[] = {"unknown", "milkingRobot", "manureRobot", "feedingRobot", "feedingStation", "gate"};
  return word(words, k);
}

const char* name(State s) {
  static const char* const words[] = {"unknown", "idle", "working", "cleaning", "paused", "assistance", "alarm", "emergency", "offline"};
  return word(words, s);
}

void Animal::settle() {
  oldestFirst(inseminations);
  oldestFirst(pregnancyChecks);
  oldestFirst(heats);
  // "Do not breed" holds until a calving or an insemination after it, whatever status the server kept
  if (doNotBreedDate < calvingDate || (!inseminations.empty() && doNotBreedDate < inseminations.back().date)) doNotBreedDate.clear();
  if (!doNotBreedDate.empty() && reproduction != Reproduction::Pregnant) reproduction = Reproduction::DoNotBreed;
}

Json json(const Alarm& a) {
  return Json::object({{"time", timeJson(a.time)}, {"severity", word(kSeverity, a.severity)}, {"code", known(a.code)}, {"text", known(a.text)}});
}

Json json(const Milking& m) { return Json::object({{"kg", m.kg}, {"count", m.count}, {"failed", m.failed}}); }

Json json(const Animal& a, bool lists) {
  Json j = Json::object({
      {"id", known(a.id)}, {"number", known(a.number)}, {"name", known(a.name)}, {"lifeNumber", known(a.lifeNumber)},
      {"workNumber", known(a.workNumber)}, {"responder", known(a.responder)}, {"birthDate", known(a.birthDate)}, {"group", known(a.group)},
      {"production", word(kProduction, a.production)}, {"reproduction", word(kReproduction, a.reproduction)},
      {"reproductionRaw", known(a.reproductionRaw)}, {"lactation", a.lactation}, {"daysInMilk", a.daysInMilk},
      {"calvingDate", known(a.calvingDate)}, {"pregnantDays", a.pregnantDays}, {"expectedCalving", known(a.expectedCalving)},
      {"dryOffDate", known(a.dryOffDate)}, {"daysSinceInsemination", a.daysSinceInsemination}, {"daysSinceHeat", a.daysSinceHeat},
      {"inseminationsThisLactation", a.inseminationsThisLactation}, {"doNotBreedDate", known(a.doNotBreedDate)}});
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

}  // namespace agrigate
