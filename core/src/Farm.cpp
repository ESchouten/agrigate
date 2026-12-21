#include "Farm.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>

namespace agrigate {
namespace {

constexpr int kApi = 3;
constexpr size_t kEventsKept = 1000;
constexpr int64_t kWaitMaxMs = 60000, kSetupMs = 60000;
constexpr int64_t kRefreshMs = 300000, kRefreshMinMs = 30000;

Answer refuse(int status, const char* error, const std::string& message) {
  return {status, Json::object({{"error", error}, {"message", message}})};
}

std::string unescape(const std::string& text) {   // %20
  std::string o;
  for (size_t i = 0; i < text.size(); i++) {
    char* end;
    const std::string hex = text[i] == '%' ? text.substr(i + 1, 2) : "";
    const long c = strtol(hex.c_str(), &end, 16);
    if (hex.size() == 2 && !*end) { o += (char)c; i += 2; }
    else o += text[i];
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

int64_t number(const std::map<std::string, std::string>& query, const char* key) {
  const auto it = query.find(key);
  return it == query.end() ? 0 : strtoll(it->second.c_str(), nullptr, 10);
}

/** What [read] in a source's settings names: this API's words, or those of settings written before it. */
int whatNamed(const std::string& word) {
  static const std::map<std::string, int> words = {{"machines", Machines}, {"animals", Animals}, {"presence", Presence},
                                                   {"milk", Machines}, {"cow", Animals}, {"identity", Presence}};
  const auto it = words.find(word);
  return it == words.end() ? -1 : it->second;
}

Json readsJson(const std::vector<What>& reads) {
  Json all = Json::array();
  for (What w : reads) all.add(name(w));
  return all;
}

int64_t clockMs() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

}  // namespace

std::unique_ptr<Farm> Farm::open(const std::string& text, std::string& error) {
  bool ok;
  const Json settings = Json::parse(text, &ok);
  if (!ok || settings.type != Json::Object) {
    error = "the settings are not JSON";
    return nullptr;
  }
  auto farm = std::make_unique<Farm>();
  farm->name_ = settings["name"].str();
  farm->version_ = settings["version"].str();
  for (const Json& s : settings["sources"].items) {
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
    own.name = s["name"].str();
    const auto more = std::count_if(farm->sources_.begin(), farm->sources_.end(), [&](const auto& other) { return &other->driver == *driver; });
    own.id = (*driver)->id + (more ? "-" + std::to_string(more + 1) : "");
    own.refreshMs = std::max(kRefreshMinMs, (int64_t)settings["refreshSeconds"].num(kRefreshMs / 1000) * 1000);
    const Json& only = s["read"].isNull() ? s["contracts"] : s["read"];
    for (What w : (*driver)->reads) own.read[w] = only.isNull();
    for (const Json& word : only.items) {
      const int w = whatNamed(word.str());
      if (w < 0 || std::find((*driver)->reads.begin(), (*driver)->reads.end(), w) == (*driver)->reads.end()) {
        error = std::string("'") + (*driver)->id + "' does not read " + word.str() + ": only";
        for (What r : (*driver)->reads) error += std::string(r == (*driver)->reads.front() ? " " : ", ") + name(r);
        return nullptr;
      }
      own.read[w] = true;
    }
    farm->sources_.push_back((*driver)->make(**driver, own));
  }
  return farm;
}

// ---- the host's side

std::string Farm::next(int source, int64_t now, int waitMs) {
  std::unique_lock<std::mutex> lock(mu_);
  if (source < 0 || (size_t)source >= sources_.size()) return "{\"do\":\"end\"}";
  Source& s = *sources_[(size_t)source];
  std::string task;
  wait(lock, waitMs, [&] {
    if (stopping_) s.stop();
    const bool waited = !s.settled();
    task = s.next(now);
    now_ = now;
    if (waited && s.settled()) news_.notify_all();   // only time passed
    collect(s);
    return !task.empty();
  });
  return task;
}

void Farm::with(int source, const std::function<void(Source&)>& what) {
  std::lock_guard<std::mutex> lock(mu_);
  if (source < 0 || (size_t)source >= sources_.size()) return;
  Source& s = *sources_[(size_t)source];
  what(s);
  collect(s);
  news_.notify_all();
}

void Farm::stop() {
  std::lock_guard<std::mutex> lock(mu_);
  stopping_ = true;
  news_.notify_all();
}

bool Farm::wait(std::unique_lock<std::mutex>& lock, int64_t waitMs, const std::function<bool()>& done) {
  return news_.wait_for(lock, std::chrono::milliseconds(std::clamp<int64_t>(waitMs, 0, kWaitMaxMs)), done);
}

void Farm::collect(Source& source) {
  if (source.places.told.empty()) return;
  const std::vector<View> machines = view();
  for (const Happening& h : std::exchange(source.places.told, {})) {
    const auto at = std::find_if(machines.begin(), machines.end(), [&](const View& v) {
      return std::any_of(v.parts.begin(), v.parts.end(), [&](const Part& p) { return p.source == &source && p.id() == h.machine; });
    });
    if (at == machines.end()) continue;
    const bool ofMachine = h.event == Event::StateChanged || h.event == Event::AlarmRaised;
    if (!ofMachine && at->place()->source != &source) continue;   // another source's word goes first: this one only repeats it
    seq_ = std::max(seq_ + 1, now_);   // rising, also after a restart
    events_.push_back({seq_, h, at->json()});
  }
  while (events_.size() > kEventsKept) events_.pop_front();
  news_.notify_all();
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
  // what is a machine itself first: its own address stays the machine's id, whatever a server calls it
  for (const bool itself : {true, false}) {
    for (const auto& s : sources_) {
      if (s->isMachine() != itself) continue;
      std::vector<Part> parts;
      for (const Machine& m : s->machines) parts.push_back({s.get(), &m, nullptr});
      for (const Place& p : s->places.all) {
        const auto same = std::find_if(parts.begin(), parts.end(), [&p](const Part& part) { return part.machine && part.machine->id == p.id; });
        if (same == parts.end()) parts.push_back({s.get(), nullptr, &p});
        else same->place = &p;
      }
      const size_t others = all.size();
      for (const Part& p : parts) {
        std::string name = p.machine ? p.machine->name : p.place->name;
        if (name.empty()) name = s->settings.name;
        const Kind kind = p.machine ? p.machine->kind : p.place->kind;
        const auto same = std::find_if(all.begin(), all.begin() + (long)others, [&](const View& v) { return !name.empty() && v.name == name && v.kind == kind; });
        if (same != all.begin() + (long)others) {
          same->parts.push_back(p);
          continue;
        }
        std::string id = p.id();
        if (std::any_of(all.begin(), all.end(), [&id](const View& v) { return v.id == id; })) id += "@" + s->settings.id;
        all.push_back({id, name.empty() ? id : name, kind, {p}});
      }
    }
  }
  return all;
}

bool Farm::named(const View& v, const std::string& key) {
  return v.id == key || v.name == key || std::any_of(v.parts.begin(), v.parts.end(), [&key](const Part& p) { return p.id() == key; });
}

/** Her herd record: by the responder she was read by, else by her number. */
const Animal* Farm::find(const Sighting& s) const {
  for (std::string Animal::*field : {&Animal::responder, &Animal::number}) {
    const std::string& key = field == &Animal::responder ? s.responder : s.number;
    if (key.empty()) continue;
    for (const auto& source : sources_)
      for (const Animal& a : source->animals)
        if (a.*field == key) return &a;
  }
  return nullptr;
}

/** An animal at a machine: what the machine said of her, completed from her herd record. */
Json Farm::seen(const Sighting& s) const {
  if (s.empty()) return Json();
  const Animal* known = find(s);
  Animal a = known ? *known : Animal();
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
      if (m.stateRaw.empty()) {
        m.state = p.machine->state;
        m.stateRaw = p.machine->stateRaw;
        m.stateSince = p.machine->stateSince;
      }
      m.lastVisit = std::max(m.lastVisit, p.machine->lastVisit);
      m.alarms.insert(m.alarms.end(), p.machine->alarms.begin(), p.machine->alarms.end());
      if (!m.milking) m.milking = p.machine->milking;
      updated = std::max(updated, p.source->report(Machines).updated);
    }
    if (p.place) {
      m.lastVisit = std::max(m.lastVisit, p.place->since);
      updated = std::max(updated, p.source->report(Presence).updated);
    }
    online = online || p.source->online();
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
  Json alarms = Json::array();
  for (const Alarm& a : m.alarms) alarms.add(json(a));
  return Json::object({
      {"id", v.id}, {"name", v.name}, {"kind", name(v.kind)}, {"group", known(m.group)}, {"online", online}, {"updated", timeJson(updated)},
      {"state", name(m.state)}, {"stateRaw", known(m.stateRaw)}, {"stateSince", timeJson(m.stateSince)}, {"alarms", alarms},
      {"identifies", place != nullptr}, {"animal", animal}, {"visitSince", timeJson(visitSince)}, {"lastVisit", timeJson(m.lastVisit)},
      {"milking", m.milking ? json(*m.milking) : Json()}, {"sources", sources}});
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
    const Animal* animal = p && p->place->occupied() ? find(p->place->animal) : nullptr;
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
                       {"address", known(s.settings.address)}, {"online", s.online()}, {"error", error}, {"message", message}, {"reads", reads}});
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

Answer Farm::call(const std::string& method, const std::string& target, const std::string& body) {
  const size_t mark = target.find('?');
  std::map<std::string, std::string> query;
  if (mark != std::string::npos)
    for (const std::string& pair : split(target.substr(mark + 1), '&')) {
      const size_t is = pair.find('=');
      query[unescape(pair.substr(0, is))] = is == std::string::npos ? "" : unescape(pair.substr(is + 1));
    }
  std::vector<std::string> path = split(target.substr(0, mark), '/');   // "", "api", ...
  for (std::string& p : path) p = unescape(p);
  if (path.size() > 1 && path.back().empty()) path.pop_back();
  if (path.size() < 2 || path.size() > 5 || path[1] != "api") return refuse(404, "notFound", "nothing at " + target);
  const std::string what = path.size() > 2 ? path[2] : "", key = path.size() > 3 ? path[3] : "", then = path.size() > 4 ? path[4] : "";
  const int64_t waitMs = number(query, "wait") * 1000;
  const bool get = method == "GET", post = method == "POST", list = key.empty();

  std::unique_lock<std::mutex> lock(mu_);
  if (get && then.empty()) {
    if (what.empty())
      return {200, Json::object({{"service", "agrigate"}, {"api", kApi}, {"name", known(name_)}, {"version", known(version_)}, {"time", timeJson(clockMs())}, {"lastEvent", seq_}})};
    if (what == "machines") {
      Json all = Json::array();
      for (const View& v : view()) {
        if (!list && !named(v, key)) continue;
        if (!list) return {200, machineJson(v)};
        all.add(machineJson(v));
      }
      if (!list) return refuse(404, "notFound", "no machine '" + key + "'");
      return {200, Json::object({{"machines", all}})};
    }
    if (what == "animals") {
      const std::vector<View> machines = view();
      const auto where = whereabouts(machines);
      const auto one = [&where](const Source& s, const Animal& a) {
        Json j = json(a, true), at;
        const auto it = where.find(&a);
        if (it != where.end()) {
          at = it->second->json();
          at.set("since", timeJson(it->second->place()->place->since));
        }
        j.set("at", at);
        j.set("source", s.settings.id);
        return j;
      };
      if (list) {
        Json all = Json::array();
        for (const auto& s : sources_)
          for (const Animal& a : s->animals) all.add(one(*s, a));
        return {200, Json::object({{"animals", all}})};
      }
      for (std::string Animal::*field : {&Animal::number, &Animal::responder, &Animal::lifeNumber})   // one's responder can be another's number
        for (const auto& s : sources_)
          for (const Animal& a : s->animals)
            if (a.*field == key) return {200, one(*s, a)};
      return refuse(404, "notFound", "no animal '" + key + "'");
    }
    if (what == "events" && list) return events(number(query, "after"), waitMs, lock);
    if (what == "sources") {
      wait(lock, waitMs, [this] { return stopping_ || settled(); });
      if (list) return {200, sourcesJson()};
      const Source* s = source(key);
      return s ? Answer{200, sourceJson(*s)} : refuse(404, "notFound", "no source '" + key + "'");
    }
    if (what == "drivers" && list) {
      Json all = Json::array();
      for (const Driver* d : drivers())
        all.add(Json::object({{"id", d->id}, {"name", d->name}, {"reads", readsJson(d->reads)}, {"over", d->over}, {"port", d->port ? Json(d->port) : Json()}, {"setup", d->setup}}));
      return {200, Json::object({{"drivers", all}})};
    }
  }
  if (post && what == "refresh" && list) {
    for (const auto& s : sources_) s->refresh();
    news_.notify_all();
    wait(lock, waitMs, [this] { return stopping_ || settled(); });
    return {200, sourcesJson()};
  }
  if (post && what == "sources" && then == "setup") {
    Source* s = source(key);
    return s ? setUp(*s, Json::parse(body), lock) : refuse(404, "notFound", "no source '" + key + "'");
  }
  return refuse(404, "notFound", "nothing at " + method + " " + target.substr(0, mark));
}

Answer Farm::events(int64_t after, int64_t waitMs, std::unique_lock<std::mutex>& lock) {
  wait(lock, waitMs, [&] { return stopping_ || seq_ > after; });
  Json all = Json::array();
  for (const Told& e : events_)
    if (e.seq > after) all.add(eventJson(e));
  return {200, Json::object({{"events", all}, {"last", seq_}})};
}

Source* Farm::source(const std::string& id) const {
  const auto it = std::find_if(sources_.begin(), sources_.end(), [&id](const auto& s) { return s->settings.id == id; });
  return it == sources_.end() ? nullptr : it->get();
}

Answer Farm::setUp(Source& s, const Json& body, std::unique_lock<std::mutex>& lock) {
  if (!s.driver.setup) return refuse(400, "unsupported", std::string(s.driver.name) + " needs no user of its own");
  if (body["user"].str().empty() || body["password"].str().empty()) return refuse(400, "badRequest", "needs {\"user\", \"password\"}");
  s.setUp(body["user"].str(), body["password"].str());
  news_.notify_all();
  if (!wait(lock, kSetupMs, [&] { return stopping_ || s.setUp(); }) || !s.setUp()) return refuse(504, "unreachable", "the server did not finish in time");
  const Report& r = *s.setUp();
  if (r.fault != Fault::None) return refuse(502, name(r.fault), r.message);
  return {200, Json::object({{"user", body["user"]}})};
}

}  // namespace agrigate
