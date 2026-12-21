#include "Farm.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>

namespace agrigate {
namespace {

constexpr int kApi = 3;
constexpr size_t kEventsKept = 1000;
constexpr int64_t kWaitMaxMs = 60000, kSetupMs = 60000;
constexpr int64_t kCommandMs = 300000;   // a manure robot's first connection takes minutes
constexpr int64_t kSlackMs = 15000;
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

/** Without an address it is looked for: in the air, or on this computer. */
bool findsItself(const Driver& d) { return d.over != std::string("http") && d.over != std::string("udp"); }

/** How often a source is read, by its own settings or the farm's: 0 is only when it is asked for. */
int64_t refreshMs(const Json& source, const Json& farm) {
  const Json& given = source["refreshSeconds"].isNull() ? farm["refreshSeconds"] : source["refreshSeconds"];
  const int64_t ms = (int64_t)(given.num(kRefreshMs / 1000) * 1000);
  return ms <= 0 ? 0 : std::max(kRefreshMinMs, ms);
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
    own.id = s["id"].str();
    for (int n = 1; own.id.empty() || farm->source(own.id); n++) own.id = (*driver)->id + (n > 1 ? "-" + std::to_string(n) : "");
    own.refreshMs = refreshMs(s, settings);
    for (const auto& route : s["routes"].members) own.routes[route.first] = route.second.str();
    if (s["memory"].type == Json::Object) own.memory = s["memory"].dump();
    own.language = settings["language"].str();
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
  wait(lock, waitMs, [&] {
    if (stopping_) s.stop();
    const bool waited = !s.settled();
    task = s.next(now);
    now_ = now;
    if (std::exchange(s.news, false) || (waited && s.settled())) news_.notify_all();   // the last: only time passed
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
  return news_.wait_for(lock, std::chrono::milliseconds(std::max<int64_t>(waitMs, 0)), done);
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
    if (!ofMachine && at->place() && at->place()->source != &source) continue;   // another source's word goes first: this one only repeats it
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

const Farm::View* Farm::named(const std::vector<View>& machines, const std::string& key) {
  for (const bool byId : {true, false})
    for (const View& v : machines)
      if (byId ? v.id == key : v.name == key || std::any_of(v.parts.begin(), v.parts.end(), [&key](const Part& p) { return p.id() == key; })) return &v;
  return nullptr;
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
      if (!m.cleaning) m.cleaning = p.machine->cleaning;
      if (m.can.empty()) m.can = p.machine->can;
      if (!m.running) m.running = p.machine->running;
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
      {"state", name(m.state)}, {"stateRaw", known(m.stateRaw)}, {"stateSince", timeJson(m.stateSince)}, {"alarms", alarms},
      {"identifies", place != nullptr}, {"animal", animal}, {"visitSince", timeJson(visitSince)}, {"lastVisit", timeJson(m.lastVisit)},
      {"milking", m.milking ? json(*m.milking) : Json()}, {"cleaning", m.cleaning ? json(*m.cleaning) : Json()}, {"can", can},
      {"running", m.running ? json(*m.running) : Json()}, {"sources", sources}});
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

Json Farm::about() {
  std::string key = std::to_string(seq_);   // what an animal's record and place follow from: the herd is too long to go through at every call
  for (const auto& s : sources_)
    key += "," + std::to_string(s->report(Animals).updated) + "," + std::to_string(s->report(Machines).updated) + (s->online() ? "+" : "-");
  if (std::exchange(herdKey_, key) != key) herdTag_ = read("animals", "").body["tag"];
  return tagged(Json::object({{"service", "agrigate"}, {"api", kApi}, {"name", known(name_)}, {"version", known(version_)}, {"lastEvent", seq_},
                              {"tags", Json::object({{"machines", read("machines", "").body["tag"]}, {"animals", herdTag_}, {"sources", read("sources", "").body["tag"]}})}}));
}

Answer Farm::read(const std::string& what, const std::string& key) const {
  const bool list = key.empty();
  if (what == "machines") {
    const std::vector<View> machines = view();
    if (!list) {
      const View* v = named(machines, key);
      return v ? Answer{200, tagged(machineJson(*v))} : refuse(404, "notFound", "no machine '" + key + "'");
    }
    Json all = Json::array();
    for (const View& v : machines) all.add(machineJson(v));
    return {200, tagged(Json::object({{"machines", all}}))};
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
    if (!list) {
      for (std::string Animal::*field : {&Animal::number, &Animal::responder, &Animal::lifeNumber})   // one's responder can be another's number
        for (const auto& s : sources_)
          for (const Animal& a : s->animals)
            if (a.*field == key) return {200, tagged(one(*s, a))};
      return refuse(404, "notFound", "no animal '" + key + "'");
    }
    Json all = Json::array();
    for (const auto& s : sources_)
      for (const Animal& a : s->animals) all.add(one(*s, a));
    return {200, tagged(Json::object({{"animals", all}}))};
  }
  if (what == "sources") {
    if (list) return {200, tagged(sourcesJson())};
    const Source* s = source(key);
    return s ? Answer{200, tagged(sourceJson(*s))} : refuse(404, "notFound", "no source '" + key + "'");
  }
  return refuse(404, "notFound", "nothing at /api/" + what);
}

Answer Farm::call(const std::string& method, const std::string& target, const std::string& body) {
  const size_t mark = target.find('?');
  std::map<std::string, std::string> query;
  if (mark != std::string::npos)
    for (const std::string& pair : split(target.substr(mark + 1), '&')) {
      const size_t is = pair.find('=');
      query[unescape(pair.substr(0, is))] = is == std::string::npos ? "" : unescape(pair.substr(is + 1));
    }
  std::vector<std::string> path = split(target.substr(0, mark), '/');   // "", "api", what, key, then
  for (std::string& p : path) p = unescape(p);
  if (path.size() > 1 && path.back().empty()) path.pop_back();
  const Answer nothing = refuse(404, "notFound", "nothing at " + method + " " + target.substr(0, mark));
  if (path.size() < 2 || path[1] != "api") return nothing;
  const std::string what = path.size() > 2 ? path[2] : "", key = path.size() > 3 ? path[3] : "";
  std::string then;
  for (size_t i = 4; i < path.size(); i++) then += (i > 4 ? "/" : "") + path[i];
  const bool get = method == "GET", post = method == "POST", list = key.empty();
  if (!get && !post) return nothing;
  const int64_t waitMs = std::min(number(query, "wait") * 1000, kWaitMaxMs);
  const std::string& tag = query["tag"];

  std::unique_lock<std::mutex> lock(mu_);
  if (what == "machines" && !then.empty()) return command(key, method, then, tag, query.count("wait") ? waitMs : -1, lock);
  if (get && then.empty()) {
    if (what.empty()) {
      Json a = about();
      if (!tag.empty())
        wait(lock, waitMs, [&] {
          a = about();
          return stopping_ || a["tag"].str() != tag;
        });
      a.set("time", timeJson(clockMs()));
      return {200, a};
    }
    if (what == "events" && list) return events(number(query, "after"), waitMs, lock);
    if (what == "drivers" && list) {
      Json all = Json::array();
      for (const Driver* d : drivers())
        all.add(Json::object({{"id", d->id}, {"name", d->name}, {"reads", readsJson(d->reads)}, {"over", d->over}, {"port", d->port ? Json(d->port) : Json()},
                              {"address", findsItself(*d) ? "optional" : "required"}, {"login", d->login}, {"setup", d->setup},
                              {"bluetooth", d->bluetooth ? d->bluetooth() : Json()}}));
      return {200, Json::object({{"drivers", all}})};
    }
    if (what == "sources" && tag.empty()) wait(lock, waitMs, [this] { return stopping_ || settled(); });
    Answer a = read(what, key);
    if (!tag.empty())
      wait(lock, waitMs, [&] {
        a = read(what, key);
        return stopping_ || a.status != 200 || a.body["tag"].str() != tag;
      });
    return a;
  }
  if (post && what == "refresh" && list) {
    for (const auto& s : sources_) s->refresh();
    news_.notify_all();
    wait(lock, waitMs, [this] { return stopping_ || settled(); });
    return read("sources", "");
  }
  if (post && what == "sources" && then == "setup") {
    Source* s = source(key);
    return s ? setUp(*s, Json::parse(body), lock) : refuse(404, "notFound", "no source '" + key + "'");
  }
  return nothing;
}

Answer Farm::command(const std::string& machine, const std::string& method, const std::string& what, const std::string& tag, int64_t waitMs,
                     std::unique_lock<std::mutex>& lock) {
  if (stopping_) return refuse(503, "closed", "the farm is closed");
  const std::vector<View> machines = view();
  const View* v = named(machines, machine);
  if (!v) return refuse(404, "notFound", "no machine '" + machine + "'");
  const auto part = std::find_if(v->parts.begin(), v->parts.end(), [](const Part& p) { return p.machine && !p.machine->can.empty(); });
  if (part == v->parts.end()) return refuse(400, "unsupported", v->name + " can only be read");
  const std::string id = v->id;
  Source& s = *source(part->source->settings.id);
  const bool get = method == "GET";
  const auto c = std::make_shared<Command>();
  c->machine = part->machine->id;
  c->method = method;
  c->what = what;
  c->tag = tag;
  c->waitMs = waitMs >= 0 ? waitMs : get ? 0 : kCommandMs;
  s.command(c);
  collect(s);
  news_.notify_all();
  // what is only shown is answered in time by the source; a command that takes longer goes on
  wait(lock, c->waitMs + (get ? kSlackMs : 0), [&] { return stopping_ || c->status; });
  if (get) return c->status ? Answer{c->status, c->answer} : stopping_ ? refuse(503, "closed", "the farm is closed") : refuse(502, "unreachable", "no answer in time");
  if (c->status >= 300) return {c->status, c->answer};
  Json answer = Json::object({{"done", c->answer["done"]}});
  const std::vector<View> after = view();
  if (const View* now = named(after, id)) answer.set("machine", tagged(machineJson(*now)));
  return {c->status ? c->status : 202, answer};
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
