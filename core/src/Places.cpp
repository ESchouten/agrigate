#include "Places.h"

namespace agrigate {
namespace {

constexpr int64_t kSameMs = 5000;
constexpr size_t kRecentKept = 8;
constexpr int64_t kVisitorWithinMs = 60000;   // the animal of a visit was identified at most this long before or after its start
constexpr int64_t kSettleMs = 10000;          // a start is told this long after it (or at the place's next event)
constexpr int64_t kRefusedWithinMs = 30000;   // a refusal comes at most this long after the animal was identified

bool same(const Sighting& a, const Sighting& b) { return a.responder == b.responder && a.number == b.number; }

}  // namespace

const char* name(Event e) {
  static const char* const words[] = {"identified", "visitStarted", "visitEnded", "refused", "state", "alarm"};
  return words[(int)e];
}

std::optional<Event> event(const std::string& word) {
  for (int i = 0; i <= (int)Event::AlarmRaised; i++)
    if (word == name((Event)i)) return (Event)i;
  return {};
}

Sighting sighting(const Json& animal) { return {animal["number"].str(), animal["name"].str(), animal["responder"].str()}; }

Place& Places::at(const std::string& id, Kind kind) {
  for (Place& p : all)
    if (p.id == id) return p;
  all.emplace_back();
  all.back().id = id;
  all.back().kind = kind;
  return all.back();
}

void Places::identified(Place& p, const Sighting& a, int64_t now) {
  if (p.pendingStart && now - p.pendingStart >= kSettleMs) tellStart(p);
  if (p.occupied() && same(p.animal, a) && now - p.since < kSameMs) return;
  p.animal = a;
  p.since = now;
  p.recent.push_back({now, a});
  if (p.recent.size() > kRecentKept) p.recent.erase(p.recent.begin());
  told.push_back({Event::Identified, now, p.id, a});
  // She walks on through a gate: nobody else tells that she is out.
  if (p.kind == Kind::Gate) told.push_back({Event::VisitEnded, now, p.id, a});
}

void Places::visitStarted(Place& p, int64_t now) {
  if (p.pendingStart && now - p.pendingStart >= kSettleMs) tellStart(p);
  if (p.pendingStart) return;   // the same start again
  p.pendingStart = now;         // told by settle() or the place's next event: an identification may come with it
  if (!p.visitSince) p.visitSince = now;
}

// The animal of a visit is the one identified closest in time to its start (within a minute): a
// robot identifies the cow in its box at the moment the milking starts, a cow walking past (into the
// next robot) some time before or after it.
void Places::tellStart(Place& p) {
  const int64_t start = p.pendingStart;
  p.pendingStart = 0;
  const std::pair<int64_t, Sighting>* best = nullptr;
  int64_t bestGap = kVisitorWithinMs + 1;
  for (const auto& r : p.recent) {
    const int64_t gap = r.first > start ? r.first - start : start - r.first;
    if (gap <= bestGap) { bestGap = gap; best = &r; }   // equal gap: the later one
  }
  if (bestGap > kVisitorWithinMs) best = nullptr;
  if (p.visitSince != start) {
    // A start during a visit is the same visit (a robot: the cups go on again), unless another
    // animal was identified with it: then the end of the visit before was missed.
    if (!best || bestGap > kSameMs || same(best->second, p.visitor)) return;
    p.visitSince = start;
  }
  p.visitor = best ? best->second : Sighting();
  if (best) {
    p.animal = best->second;
    p.since = best->first;
  }
  told.push_back({Event::VisitStarted, start, p.id, p.visitor});
}

void Places::refused(Place& p, const std::string& responder, int64_t now) {
  // A source may send the same record at the end of a visit: only one soon after the animal was
  // identified, without a visit, is a refusal.
  const std::pair<int64_t, Sighting>* id = nullptr;
  for (auto it = p.recent.rbegin(); it != p.recent.rend(); ++it)
    if (it->second.responder == responder) { id = &*it; break; }
  if (!id || now - id->first > kRefusedWithinMs) return;
  const int64_t started = p.pendingStart ? p.pendingStart : p.visitSince;
  if (started && started >= id->first - kVisitorWithinMs) return;   // she is (or was just) being served
  if (p.lastEnd && p.lastEnd >= id->first) return;                // the record of a visit that just ended
  if (same(p.animal, id->second)) p.lastRefusal = now;
  told.push_back({Event::Refused, now, p.id, id->second});
}

void Places::doneWith(Place& p, const Sighting& a, int64_t now) {
  if (!p.occupied() || a.number.empty() || p.animal.number != a.number) return;
  if (p.pendingStart || p.visitSince) return;       // she is served: the place tells the end of that itself
  if (now - p.since <= kRefusedWithinMs) return;    // about her visit before this one, or a refusal may still come
  if (p.lastEnd >= p.since || p.lastRefusal >= p.since) return;   // that she is out was told
  p.lastEnd = now;
  told.push_back({Event::VisitEnded, now, p.id, p.animal});
}

void Places::settle(int64_t now) {
  for (Place& p : all)
    if (p.pendingStart && now - p.pendingStart >= kSettleMs) tellStart(p);
}

void Places::visitEnded(Place& p, int64_t now) {
  if (p.pendingStart) tellStart(p);
  const bool visit = p.visitSince != 0;
  p.visitSince = 0;
  p.lastEnd = now;
  told.push_back({Event::VisitEnded, now, p.id, visit ? p.visitor : Sighting()});
}

}  // namespace agrigate
