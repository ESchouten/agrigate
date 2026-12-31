#include "Farm.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <set>

#include "Bytes.h"
#include "Moment.h"
#include "RunLog.h"

namespace agrigate {
namespace {

constexpr int kApi = 3;
constexpr int64_t kWaitMaxS = 60, kSetupMs = 60000;
constexpr int64_t kCommandMs = 300000;   // a manure robot's first connection takes minutes
constexpr int64_t kSlackMs = 15000;
constexpr int64_t kRefreshMs = 300000, kRefreshMinMs = 30000;

Answer refuse(int status, const char* error, const std::string& message) {
  return {status, Json::object({{"error", error}, {"message", message}})};
}

Answer noMachine(const std::string& key) { return refuse(404, "notFound", "no machine with the id '" + key + "', nor just one with that name"); }

std::string unescape(const std::string& text) {   // %20
  std::string o;
  for (size_t i = 0; i < text.size(); i++) {
    const auto c = text[i] == '%' && i + 2 < text.size() ? unhex(text.substr(i + 1, 2)) : std::nullopt;
    o += c ? *c : text.substr(i, 1);
    if (c) i += 2;
  }
  return o;
}

std::vector<std::string> split(const std::string& text, char by) {
  std::vector<std::string> parts(1);
  for (char c : text) {
    if (c == by) parts.emplace_back();
    else parts.back() += c;
  }
  return parts;
}

/** 0 when it is not in the query, nothing when it is no whole number. */
std::optional<int64_t> number(const std::map<std::string, std::string>& query, const char* key) {
  const auto it = query.find(key);
  if (it == query.end()) return 0;
  if (it->second.size() > 18 || it->second.find_first_not_of("0123456789") != std::string::npos) return std::nullopt;
  return strtoll(it->second.c_str(), nullptr, 10);
}

Json wordsJson(const std::vector<const char*>& words) {
  Json all = Json::array();
  for (const char* word : words) all.add(word);
  return all;
}

Json readsJson(const std::vector<What>& reads) {
  Json all = Json::array();
  for (What w : reads) all.add(name(w));
  return all;
}

/** Without an address it is looked for, in the air or on this computer, or it is known. */
bool findsItself(const Driver& d) { return d.home || (d.over != std::string("http") && d.over != std::string("udp")); }

/** How often a source is read, by its own settings or the farm's: 0 is only when it is asked for. */
int64_t refreshMs(const Json& source, const Json& farm) {
  const Json& given = source["refreshSeconds"].isNull() ? farm["refreshSeconds"] : source["refreshSeconds"];
  const int64_t ms = (int64_t)(given.num(kRefreshMs / 1000) * 1000);
  return ms <= 0 ? 0 : std::max(kRefreshMinMs, ms);
}

std::chrono::steady_clock::time_point in(int64_t ms) { return std::chrono::steady_clock::now() + std::chrono::milliseconds(ms); }

}  // namespace

std::unique_ptr<Farm> Farm::open(const std::string& text, std::string& error) {
  bool ok;
  const Json settings = Json::parse(text, &ok);
  if (!ok || !settings.isObject()) {
    error = "the settings are not JSON";
    return nullptr;
  }
  auto farm = std::make_unique<Farm>();
  farm->name_ = settings["name"].str();
  farm->version_ = settings["version"].str();
  farm->device_ = settings["device"].isTrue();
  farm->keep_ = (size_t)std::max(0.0, settings["keepEvents"].num((double)farm->keep_));
  for (const auto& machine : settings["same"].members()) farm->same_[machine.first] = machine.second.str();
  for (const Json& s : settings["sources"].items()) {
    const auto& all = drivers();
    const auto driver = std::find_if(all.begin(), all.end(), [&s](const Driver* d) { return s["driver"].str() == d->id; });
    if (driver == all.end()) {
      error = "no driver '" + s["driver"].str() + "': one of";
      for (const Driver* d : all) error += std::string(d == all.front() ? " " : ", ") + d->id;
      return nullptr;
    }
    Settings own;
    own.address = s["address"].str();
    own.user = s["user"].str();
    own.password = s["password"].str();
    own.login = s["login"].str();
    for (const auto& known : s["farm"].members()) own.farm[known.first] = known.second.str();
    own.name = s["name"].str();
    own.id = s["id"].str();
    if (farm->source(own.id) || own.id.find('.') != std::string::npos) {   // its machines' ids would not be theirs alone
      error = "the id '" + own.id + "' is another source's too, or has a '.' in it";
      return nullptr;
    }
    for (int n = 1; own.id.empty() || farm->source(own.id); n++) own.id = (*driver)->id + (n > 1 ? "-" + std::to_string(n) : "");
    own.refreshMs = refreshMs(s, settings);
    for (const auto& route : s["routes"].members()) own.routes[route.first] = route.second.str();
    if (s["memory"].isObject()) own.memory = s["memory"].dump();
    if (s["stored"].isObject()) own.stored = s["stored"];
    own.language = settings["language"].str();
    own.device = farm->device_;
    own.keepLog = (size_t)std::max(0.0, settings["keepLog"].num((double)own.keepLog));
    const Json& only = s["read"];
    for (What w : (*driver)->reads) own.read[w] = only.isNull();
    for (const Json& word : only.items()) {
      const auto w = std::find_if((*driver)->reads.begin(), (*driver)->reads.end(), [&word](What r) { return word.str() == name(r); });
      if (w == (*driver)->reads.end()) {
        error = std::string("'") + (*driver)->id + "' does not read " + word.str() + ": only";
        for (What r : (*driver)->reads) error += std::string(r == (*driver)->reads.front() ? " " : ", ") + name(r);
        return nullptr;
      }
      own.read[*w] = true;
    }
    farm->sources_.push_back((*driver)->make(**driver, own));
    farm->sources_.back()->wake = [f = farm.get()] {
      std::lock_guard<std::mutex> lock(f->mu_);
      f->news_.notify_all();
    };
  }
  return farm;
}

// ---- the host's side

std::string Farm::next(int source, int64_t now, int waitMs) {
  std::unique_lock<std::mutex> lock(mu_);
  if (source < 0 || (size_t)source >= sources_.size()) return "{\"do\":\"end\"}";
  Source& s = *sources_[(size_t)source];
  std::string task;
  std::function<void(const Answer&)> then;   // one at a time: a microcontroller has little room for all of them at once
  Answer said;
  news_.wait_for(lock, std::chrono::milliseconds(std::max(waitMs, 0)), [&] {
    if (stopping_) s.stop();
    const bool waited = !s.settled();
    task = s.next(now);
    now_ = now;
    if (std::exchange(s.news, false) || (waited && s.settled())) tell();   // the last: only time passed
    collect(s);
    const bool told = std::exchange(told_, false);
    for (size_t i = 0; i < asked_.size();) {
      const Question& q = asked_[i].first;
      std::optional<Answer> a;
      if (told || stopping_ || std::chrono::steady_clock::now() >= q.until) a = answer(q);
      if (!a) {
        i++;
        continue;
      }
      then = std::move(asked_[i].second);
      said = std::move(*a);
      asked_.erase(asked_.begin() + (long)i);
      told_ = told;   // for the others
      break;
    }
    return !task.empty() || then;
  });
  lock.unlock();
  if (then) then(said);
  return task;
}

void Farm::with(int source, const std::function<void(Source&)>& what) {
  std::lock_guard<std::mutex> lock(mu_);
  if (source < 0 || (size_t)source >= sources_.size()) return;
  Source& s = *sources_[(size_t)source];
  what(s);
  collect(s);
  tell();
}

void Farm::look(int source, const std::function<void(const Source&)>& at) {
  std::lock_guard<std::mutex> lock(mu_);
  if (source >= 0 && (size_t)source < sources_.size()) at(*sources_[(size_t)source]);
}

void Farm::stop() {
  std::lock_guard<std::mutex> lock(mu_);
  stopping_ = true;
  tell();
}

Farm::~Farm() {
  stopping_ = true;
  for (const auto& [q, then] : asked_) then(*answer(q));
}

void Farm::tell() {
  told_ = true;
  rev_.fetch_add(1, std::memory_order_relaxed);
  news_.notify_all();
}

void Farm::collect(Source& source) {
  if (source.places.told.empty()) return;
  source.look();   // that it is there comes before what it told
  const std::vector<View> machines = view();
  for (const Happening& h : std::exchange(source.places.told, {})) {
    source.log.happened(h);
    const auto at = std::find_if(machines.begin(), machines.end(), [&](const View& v) {
      return std::any_of(v.parts.begin(), v.parts.end(), [&](const Part& p) { return p.source == &source && p.id() == h.machine; });
    });
    if (at == machines.end()) continue;
    const bool ofMachine = h.event == Event::StateChanged || h.event == Event::AlarmRaised;
    if (const Part* first = at->place(); !ofMachine && first && first->source != &source) {   // another source's word goes first: this one only repeats it,
      const Place& here = source.places.at(h.machine, at->kind);
      if (h.event != Event::Identified || !here.afterwards) continue;
      Places& places = first->source->places;   // but it may know that she is out where that one does not say so
      places.doneWith(places.at(first->id(), at->kind), h.animal, h.time);
      collect(*first->source);
      continue;
    }
    seq_ = std::max(seq_ + 1, now_);   // rising, also after a restart
    events_.push_back({seq_, h, at->json()});
  }
  while (events_.size() > keep_) events_.pop_front();
  tell();
}

// ---- putting together

const Farm::Part* Farm::View::place() const {
  const Part* best = nullptr;
  for (const Part& p : parts)
    if (p.place && (!best || p.standing() > best->standing())) best = &p;
  return best;
}

std::vector<Farm::View> Farm::view() const {
  std::vector<View> all;
  for (const bool itself : {true, false}) {   // what a machine says itself goes before what a server says of it
    for (const auto& s : sources_) {
      if ((s->driver.machine != Kind::Unknown) != itself) continue;
      std::vector<Part> parts;
      for (const Machine& m : s->machines) parts.push_back({s.get(), &m, nullptr});
      for (const Place& p : s->places.all) {
        const auto same = std::find_if(parts.begin(), parts.end(), [&p](const Part& part) { return part.machine && part.machine->id == p.id; });
        if (same == parts.end()) parts.push_back({s.get(), nullptr, &p});
        else same->place = &p;
      }
      for (const Part& p : parts) {
        std::string id = itself ? s->settings.id : s->settings.id + "." + p.id();
        if (const auto known = same_.find(id); known != same_.end()) id = known->second;
        auto v = std::find_if(all.begin(), all.end(), [&id](const View& other) { return other.id == id; });
        if (v == all.end()) v = all.insert(v, {id, "", p.machine ? p.machine->kind : p.place->kind, {}});
        v->parts.push_back(p);
        if (v->name.empty()) v->name = p.machine ? p.machine->name : p.place->name;
        if (v->name.empty() && !s->settings.name.empty()) v->name = s->settings.name + (parts.size() > 1 ? " " + p.id() : "");
      }
    }
  }
  for (View& v : all) {   // that nobody gave a name
    const Driver& driver = v.parts.front().source->driver;
    if (v.name.empty()) v.name = driver.machine == Kind::Unknown ? v.parts.front().id() : driver.name;
  }
  return all;
}

const Farm::View* Farm::named(const std::vector<View>& machines, const std::string& key) {
  const View* found = nullptr;
  for (const View& v : machines) {
    if (v.id == key) return &v;
    if (v.name == key) found = std::count_if(machines.begin(), machines.end(), [&key](const View& other) { return other.name == key; }) == 1 ? &v : nullptr;
  }
  return found;
}

/** Her herd record: by the responder she was read by, else by her number. */
Farm::Known Farm::find(const Sighting& s) const {
  for (std::string Animal::*field : {&Animal::responder, &Animal::number}) {
    const std::string& key = field == &Animal::responder ? s.responder : s.number;
    if (key.empty()) continue;
    for (const bool completes : {false, true})
      for (const auto& source : sources_)
        if (source->driver.completes == completes)
          for (const Animal& a : source->animals)
            if (a.*field == key) return {source.get(), &a};
  }
  return {};
}

/** Whether [more], of a source that completes a herd, is this animal: by their life numbers, or by what the farm calls her in a herd that has none. */
bool Farm::same(const Known& k, const Animal& more) {
  if (k.animal == &more) return false;
  if (k.source->lifeNumbers || k.source->driver.completes) return !more.lifeNumber.empty() && more.lifeNumber == k.animal->lifeNumber;
  return !more.number.empty() && more.number == k.animal->number;
}

std::vector<Farm::Known> Farm::herd() const {
  std::vector<Known> all;
  std::set<std::string> lives, numbers;   // of those that are listed; the numbers of herds without life numbers
  for (const bool completes : {false, true})
    for (const auto& s : sources_) {
      if (s->driver.completes != completes) continue;
      for (const Animal& a : s->animals) {
        if (completes && (lives.count(a.lifeNumber) || numbers.count(a.number))) continue;   // another's, that is completed with this one
        all.push_back({s.get(), &a});
        if (!a.lifeNumber.empty()) lives.insert(a.lifeNumber);
        if (!completes && !s->lifeNumbers && !a.number.empty()) numbers.insert(a.number);
      }
    }
  return all;
}

Animal Farm::whole(const Known& k) const {
  Animal all = *k.animal;
  for (const auto& s : sources_)
    if (s->driver.completes)
      for (const Animal& more : s->animals)
        if (same(k, more)) all.complete(more);
  return all;
}

/** An animal at a machine: what the machine said of her, completed from her herd record. */
Json Farm::seen(const Sighting& s) const {
  if (s.empty()) return Json();
  const Known known = find(s);
  Animal a = known.animal ? whole(known) : Animal();
  if (!s.number.empty()) a.number = s.number;
  if (!s.name.empty()) a.name = s.name;
  if (!s.responder.empty()) a.responder = s.responder;
  return json(a, false);
}

Json Farm::machineJson(const View& v) const {
  const Part* place = v.place();
  Machine m;   // each field from the first source that knows it
  bool online = false;
  int64_t updated = 0;
  Json sources = Json::array();
  for (const Part& p : v.parts) {
    if (p.machine) {
      if (m.group.empty()) m.group = p.machine->group;
      if (m.language.empty()) m.language = p.machine->language;
      if (m.asks.empty()) m.asks = p.machine->asks;
      if (!m.batteryVolt) m.batteryVolt = p.machine->batteryVolt;
      if (m.state == State::Unknown && m.stateRaw.empty()) {
        m.state = p.machine->state;
        m.stateRaw = p.machine->stateRaw;
        m.stateSince = p.machine->stateSince;
      }
      m.lastVisit = std::max(m.lastVisit, p.machine->lastVisit);
      m.alarms.insert(m.alarms.end(), p.machine->alarms.begin(), p.machine->alarms.end());
      if (!m.milking) m.milking = p.machine->milking;
      if (!m.driving) m.driving = p.machine->driving;
      if (m.can.empty()) m.can = p.machine->can;
      if (!m.running) m.running = p.machine->running;
      if (!m.lastCommand) m.lastCommand = p.machine->lastCommand;
      updated = std::max(updated, p.machine->updated.value_or(p.source->report(Machines).updated));
    }
    if (p.place) {
      m.lastVisit = std::max(m.lastVisit, p.place->since);
      updated = std::max(updated, p.source->report(Presence).updated);
    }
    online = online || (p.source->online() && (!p.machine || p.machine->online));
    sources.add(Json::object({{"source", p.source->settings.id}, {"id", p.id()}}));
  }
  Json animal;
  int64_t visitSince = 0;
  if (place) {
    if (place->place->occupied()) {
      animal = seen(place->place->animal);
      animal.set("since", timeJson(place->place->since));
    }
    visitSince = place->place->visitSince;
    if (m.state == State::Unknown && visitSince) m.state = State::Working;
  }
  Json alarms = Json::array(), can = Json::array();
  for (const Alarm& a : m.alarms) alarms.add(json(a));
  for (const std::string& word : m.can) can.add(word);
  return Json::object({
      {"id", v.id}, {"name", v.name}, {"kind", name(v.kind)}, {"group", known(m.group)}, {"online", online}, {"updated", timeJson(updated)},
      {"state", name(m.state)}, {"stateRaw", known(m.stateRaw)}, {"stateSince", timeJson(m.stateSince)}, {"language", known(m.language)},
      {"alarms", std::move(alarms)}, {"asks", known(m.asks)}, {"batteryVolt", m.batteryVolt},
      {"identifies", place != nullptr}, {"animal", std::move(animal)}, {"visitSince", timeJson(visitSince)}, {"lastVisit", timeJson(m.lastVisit)},
      {"milking", m.milking ? json(*m.milking) : Json()}, {"driving", m.driving ? json(*m.driving) : Json()}, {"can", std::move(can)},
      {"running", m.running ? json(*m.running) : Json()}, {"lastCommand", m.lastCommand ? json(*m.lastCommand) : Json()}, {"sources", std::move(sources)}});
}

Json Farm::eventJson(const Told& e) const {
  const bool ofMachine = e.what.event == Event::StateChanged || e.what.event == Event::AlarmRaised;
  return Json::object({{"seq", e.seq}, {"time", timeJson(e.what.time)}, {"kind", agrigate::name(e.what.event)}, {"machine", e.machine},
                       {"animal", seen(e.what.animal)}, {"state", ofMachine ? Json(agrigate::name(e.what.state)) : Json()},
                       {"alarm", e.what.alarm ? json(*e.what.alarm) : Json()}});
}

std::map<const Animal*, const Farm::View*> Farm::whereabouts(const std::vector<View>& machines) const {
  std::map<const Animal*, const View*> all;
  for (const View& v : machines) {
    const Part* p = v.place();
    const Animal* animal = p && p->place->occupied() ? find(p->place->animal).animal : nullptr;
    if (!animal) continue;
    const View*& at = all[animal];
    if (!at || p->place->since > at->place()->place->since) at = &v;
  }
  return all;
}

Json Farm::sourceJson(const Source& s) {
  Json reads = Json::object({}), error, message;
  for (What w : s.driver.reads) {
    if (!s.reads(w)) continue;
    const Report r = s.report(w);
    const Json why = r.fault == Fault::None ? Json() : Json(name(r.fault));
    if (error.isNull() && !why.isNull()) {
      error = why;
      message = known(r.message);
    }
    reads.set(name(w), Json::object({{"updated", timeJson(r.updated)}, {"error", why}, {"message", known(r.message)}}));
  }
  return Json::object({{"id", s.settings.id}, {"name", known(s.settings.name)}, {"driver", s.driver.id}, {"make", s.driver.name},
                       {"address", known(s.settings.address)}, {"online", s.online()}, {"device", s.device()}, {"error", error}, {"message", message}, {"reads", reads}});
}

Answer Farm::log(const Source& s, int64_t after) const {
  const std::vector<View> machines = view();
  Json all = Json::array();
  for (const SourceLog::Entry& e : s.log.entries()) {
    if (e.seq <= after) continue;
    Json machine, j;
    if (e.event)
      for (const View& v : machines)
        if (std::any_of(v.parts.begin(), v.parts.end(), [&](const Part& p) { return p.source == &s && p.id() == e.event->machine; })) machine = v.json();
    if (e.event) j = eventJson({e.seq, *e.event, std::move(machine)});
    else j = Json::object({{"seq", e.seq}, {"time", timeJson(e.time)}, {"kind", e.kind}, {"machine", Json()}, {"animal", Json()}, {"state", Json()}, {"alarm", Json()}});
    j.set("what", known(e.what));
    j.set("count", e.count);
    j.set("error", known(e.error));
    j.set("message", known(e.message));
    all.add(std::move(j));
  }
  return {200, Json::object({{"entries", std::move(all)}, {"last", s.log.last()}})};
}

Json Farm::sourcesJson() const {
  Json all = Json::array();
  for (const auto& s : sources_) all.add(sourceJson(*s));
  return Json::object({{"sources", all}});
}

bool Farm::settled() const {
  return std::all_of(sources_.begin(), sources_.end(), [](const auto& s) { return s->settled(); });
}

// ---- the API

Json Farm::tags() {
  std::string key = std::to_string(seq_);   // what an animal's record and place follow from: the herd is too long to go through at every call
  for (const auto& s : sources_)
    key += "," + std::to_string(s->report(Animals).updated) + "," + std::to_string(s->readings) + "," + std::to_string(s->report(Machines).updated) + (s->online() ? "+" : "-");
  const auto tag = [this](const char* what) { return Json(read(what, "").body["tag"]); };   // one answer in memory at a time
  if (std::exchange(herdKey_, key) != key) herdTag_ = tag("animals");
  const uint32_t rev = rev_.load(std::memory_order_relaxed);
  if (tagsRev_ != rev || tagsKey_ != key) {
    tagsRev_ = rev;
    tagsKey_ = key;
    machinesTag_ = tag("machines");
    sourcesTag_ = tag("sources");
  }
  return Json::object({{"machines", machinesTag_}, {"animals", herdTag_}, {"sources", sourcesTag_}});
}

Json Farm::about(Json tags) const {
  return tagged(Json::object({{"service", "agrigate"}, {"api", kApi}, {"name", known(name_)}, {"version", known(version_)}, {"device", device_}, {"lastEvent", seq_}, {"tags", std::move(tags)}}));
}

Answer Farm::read(const std::string& what, const std::string& key) const {
  const bool list = key.empty();
  if (what == "machines") {
    const std::vector<View> machines = view();
    if (!list) {
      const View* v = named(machines, key);
      return v ? Answer{200, tagged(machineJson(*v))} : noMachine(key);
    }
    Json all = Json::array();
    for (const View& v : machines) all.add(machineJson(v));
    return {200, tagged(Json::object({{"machines", std::move(all)}}))};
  }
  if (what == "animals") {
    const std::vector<View> machines = view();
    const auto where = whereabouts(machines);
    const auto one = [&](const Known& k) {
      Json j = json(whole(k), true), at;
      const auto it = where.find(k.animal);
      if (it != where.end()) {
        at = it->second->json();
        at.set("since", timeJson(it->second->place()->place->since));
      }
      j.set("at", at);
      j.set("source", k.source->settings.id);
      return j;
    };
    if (!list) {
      for (std::string Animal::*field : {&Animal::number, &Animal::responder, &Animal::lifeNumber})   // one's responder can be another's number
        for (const Known& k : herd())
          if (k.animal->*field == key) return {200, tagged(one(k))};
      return refuse(404, "notFound", "no animal '" + key + "'");
    }
    Json all = Json::array();
    for (const Known& k : herd()) all.add(one(k));
    return {200, tagged(Json::object({{"animals", std::move(all)}}))};
  }
  if (what == "sources") {
    if (list) return {200, tagged(sourcesJson())};
    const Source* s = source(key);
    return s ? Answer{200, tagged(sourceJson(*s))} : refuse(404, "notFound", "no source '" + key + "'");
  }
  return refuse(404, "notFound", "nothing at /api/" + what);
}

Answer Farm::call(const std::string& method, const std::string& target, const std::string& body) {
  std::unique_lock<std::mutex> lock(mu_);
  const Question q = question(method, target, body);
  for (;;) {
    if (std::optional<Answer> a = answer(q)) return *a;
    news_.wait_until(lock, q.until);
  }
}

void Farm::ask(const std::string& method, const std::string& target, const std::string& body, std::function<void(const Answer&)> then) {
  std::optional<Answer> a;
  {
    std::lock_guard<std::mutex> lock(mu_);
    Question q = question(method, target, body);
    a = answer(q);
    if (!a) asked_.emplace_back(std::move(q), std::move(then));
  }
  if (a) then(*a);
}

std::map<std::string, std::string> Farm::query(const std::string& target) {
  std::map<std::string, std::string> all;
  const size_t mark = target.find('?');
  if (mark == std::string::npos) return all;
  for (const std::string& pair : split(target.substr(mark + 1), '&')) {
    const size_t is = pair.find('=');
    all[unescape(pair.substr(0, is))] = is == std::string::npos ? "" : unescape(pair.substr(is + 1));
  }
  return all;
}

Farm::Question Farm::question(const std::string& method, const std::string& target, const std::string& body) {
  const size_t mark = target.find('?');
  std::map<std::string, std::string> query = Farm::query(target);
  std::vector<std::string> path = split(target.substr(0, mark), '/');   // "", "api", what, key, then
  for (std::string& p : path) p = unescape(p);
  if (path.size() > 1 && path.back().empty()) path.pop_back();
  const auto nothing = [&] { return at(refuse(404, "notFound", "nothing at " + method + " " + target.substr(0, mark))); };
  if (path.size() < 2 || path[1] != "api") return nothing();
  const std::string what = path.size() > 2 ? path[2] : "", key = path.size() > 3 ? path[3] : "";
  std::string then;
  for (size_t i = 4; i < path.size(); i++) then += (i > 4 ? "/" : "") + path[i];
  const bool get = method == "GET", post = method == "POST", list = key.empty();
  const std::optional<int64_t> wait = number(query, "wait"), after = number(query, "after");
  if (!wait || !after) return at(refuse(400, "badRequest", std::string(wait ? "'after'" : "'wait'") + " has to be a whole number"));
  const int64_t waitMs = std::min(*wait, kWaitMaxS) * 1000;
  const std::string& tag = query["tag"];
  const auto whenRead = [&] {   // every source was read, or failed
    return Question{[this, key](bool late) { return late || settled() ? std::optional<Answer>(read("sources", key)) : std::nullopt; }, in(waitMs)};
  };

  if (what == "machines" && !then.empty() && (get || post)) {
    const std::optional<Json> period = RunLog::period(query);
    if (!period) return at(refuse(400, "badRequest", "'from' and 'to' have to be times: 2026-12-01T00:00:00Z"));
    return command(key, method, then, get ? *period : Json::parse(body), tag, query.count("wait") ? waitMs : -1);
  }
  if (get && then.empty()) {
    if (what.empty())
      return changed(waitMs, tag, [this] {
        Json a = about(tags());
        a.set("time", timeJson(clockMs()));
        return Answer{200, std::move(a)};
      });
    if (what == "events" && list)
      return {[this, after = *after](bool late) { return late || seq_ > after ? std::optional<Answer>(events(after)) : std::nullopt; }, in(waitMs)};
    if (what == "drivers" && list) {
      Json all = Json::array();
      for (const Driver* d : drivers())
        all.add(Json::object({{"id", d->id}, {"name", d->name}, {"reads", readsJson(d->reads)}, {"over", d->over}, {"port", d->port ? Json(d->port) : Json()},
                              {"address", findsItself(*d) ? "optional" : "required"}, {"login", d->login}, {"machine", d->machine == Kind::Unknown ? Json() : Json(name(d->machine))}, {"setup", d->setup},
                              {"bluetooth", d->bluetooth ? d->bluetooth() : Json()}, {"home", d->home ? Json(d->home) : Json()}, {"farm", wordsJson(d->farm)}}));
      return at({200, Json::object({{"drivers", all}})});
    }
    if (what == "sources" && tag.empty()) return whenRead();
    return changed(waitMs, tag, [this, what, key] { return read(what, key); });
  }
  if (post && what == "refresh" && list) {
    for (const auto& s : sources_) s->refresh();
    tell();
    return whenRead();
  }
  if (get && what == "sources" && then == "log") {
    const Source* s = source(key);
    if (!s || !s->log.kept()) return at(refuse(404, "notFound", s ? "no log is kept here" : "no source '" + key + "'"));
    return {[this, s, after = *after](bool late) { return late || s->log.last() > after ? std::optional<Answer>(log(*s, after)) : std::nullopt; }, in(waitMs)};
  }
  if (get && what == "sources" && (then == "device" || (then + "/").rfind("sources/", 0) == 0)) {
    Source* s = source(key);
    if (!s) return at(refuse(404, "notFound", "no source '" + key + "'"));
    size_t rest = 0;   // of the target, after /api/sources/{source}/
    for (int i = 0; i < 4; i++) rest = target.find('/', rest) + 1;
    const auto c = std::make_shared<Command>();
    c->method = method;
    c->what = target.substr(rest);
    c->waitMs = waitMs;
    s->there(c);
    tell();
    return shown(c);
  }
  if (post && what == "sources" && then == "setup") {
    Source* s = source(key);
    return s ? setUp(*s, Json::parse(body)) : at(refuse(404, "notFound", "no source '" + key + "'"));
  }
  return nothing();
}

Farm::Question Farm::changed(int64_t waitMs, const std::string& tag, std::function<Answer()> look) {
  return {[tag, look = std::move(look)](bool late) -> std::optional<Answer> {
    Answer a = look();
    if (!late && !tag.empty() && a.status == 200 && a.body["tag"].str() == tag) return std::nullopt;
    return a;
  }, in(waitMs)};
}

/** What a source answers in time by itself; given once, and not kept: it can be large. */
Farm::Question Farm::shown(const std::shared_ptr<Command>& c) const {
  return {[this, c](bool late) -> std::optional<Answer> {
    if (c->status) return Answer{c->status, std::move(c->answer)};
    if (!late) return std::nullopt;
    return stopping_ ? refuse(503, "closed", "the farm is closed") : refuse(502, "unreachable", "no answer in time");
  }, in(c->waitMs + kSlackMs)};
}

Farm::Question Farm::command(const std::string& machine, const std::string& method, const std::string& what, const Json& body, const std::string& tag, int64_t waitMs) {
  if (stopping_) return at(refuse(503, "closed", "the farm is closed"));
  const std::vector<View> machines = view();
  const View* v = named(machines, machine);
  if (!v) return at(noMachine(machine));
  const auto part = std::find_if(v->parts.begin(), v->parts.end(), [](const Part& p) { return p.machine && !p.machine->can.empty(); });
  if (part == v->parts.end()) return at(refuse(400, "unsupported", v->name + " can only be read"));
  Source& s = *part->source;
  const bool get = method == "GET";
  const auto c = std::make_shared<Command>();
  c->machine = part->machine->id;
  c->method = method;
  c->what = what;
  c->body = body;
  c->tag = tag;
  c->waitMs = waitMs >= 0 ? waitMs : get ? 0 : kCommandMs;
  const std::string id = v->id;
  s.command(c);
  collect(s);
  tell();
  if (get) return shown(c);
  return {[this, c, id](bool late) -> std::optional<Answer> {   // one that takes longer goes on
    if (!c->status && !late) return std::nullopt;
    if (c->status >= 300) return Answer{c->status, c->answer};
    Json answer = Json::object({{"done", c->answer["done"]}});
    const std::vector<View> after = view();
    if (const View* now = named(after, id)) answer.set("machine", tagged(machineJson(*now)));
    return Answer{c->status ? c->status : 202, std::move(answer)};
  }, in(c->waitMs)};
}

Answer Farm::events(int64_t after) const {
  Json all = Json::array();
  for (const Told& e : events_)
    if (e.seq > after) all.add(eventJson(e));
  return {200, Json::object({{"events", all}, {"last", seq_}})};
}

Source* Farm::source(const std::string& id) const {
  const auto it = std::find_if(sources_.begin(), sources_.end(), [&id](const auto& s) { return s->settings.id == id; });
  return it == sources_.end() ? nullptr : it->get();
}

Farm::Question Farm::setUp(Source& s, const Json& body) {
  if (!s.driver.setup) return at(refuse(400, "unsupported", std::string(s.driver.name) + " needs no user of its own"));
  const std::string user = body["user"].str(), password = body["password"].str();
  if (user.empty() || password.empty()) return at(refuse(400, "badRequest", "needs {\"user\", \"password\"}"));
  s.setUp(user, password);
  tell();
  return {[&s, user](bool late) -> std::optional<Answer> {
    if (!s.setUp()) return late ? std::optional<Answer>(refuse(502, "unreachable", "the server did not finish in time")) : std::nullopt;
    const Report& r = *s.setUp();
    return r.fault == Fault::None ? Answer{200, Json::object({{"user", user}})} : refuse(502, name(r.fault), r.message);
  }, in(kSetupMs)};
}

}  // namespace agrigate
