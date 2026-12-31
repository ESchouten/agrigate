// Another Agrigate: the app on the barn's computer, the buttons on the wall. It
// answers this same API (api/openapi.yaml), so what it knows is taken over as it is, it is
// told at once when something changes there, and what its machines can be told to do is passed on.
#include <cctype>
#include <cstring>

#include "HttpSource.h"
#include "OwnRoutes.h"

namespace agrigate {
namespace {

constexpr int kSeconds = 30, kAnswerMs = 15000;   // what a request that waits for news waits; and what any may take
constexpr int kCommandMs = 330000;   // a robot's first connection takes minutes
constexpr int64_t kPauseMs = 2000, kLongerMs = 15000;
constexpr int kOldest = 3;           // the first generation with machines, animals and events
constexpr int64_t kStepsMs = 3000;   // between looks for the next steps of a route: a step takes two seconds, and its wifi and the robot's Bluetooth share one radio

class AnotherAgrigate : public HttpSource {
 public:
  AnotherAgrigate(const Driver& d, const Settings& s) : HttpSource(d, s), routes_(Json::parse(s.memory)["steps"], Json::parse(s.memory)["took"]) {
    device_ = !routes_.all().items().empty();   // it was, the last time
  }

  bool tells() const override { return true; }

  void refresh() override {
    renew_ = true;   // there too
    HttpSource::refresh();
  }

  void command(const std::shared_ptr<Command>& c) override {
    if (device_ && c->what == "routes/steps" && c->method == "GET") {
      watchers_.push_back({c, now + c->waitMs});
      return showRoutes();
    }
    if (device_ && c->what == "routes/steps/read") c->body = Json::object({{"routes", c->body["routes"]}, {"known", routes_.numbers()}});
    if (!isKey(*c)) return pass(c, c->method == "GET" ? (int)c->waitMs + kAnswerMs : kCommandMs);
    keys_.push_back(c);   // one after the other: a key that goes down after it came up would stay down
    if (keys_.size() == 1) pass(c, kAnswerMs);
  }

  void there(const std::shared_ptr<Command>& c) override {
    aside(request("GET", "/api/" + c->what, "", (int)c->waitMs + kAnswerMs), [this, c](int status, const std::string& body) { handOn(*c, status, body); });
  }
  bool device() const override { return device_; }

 private:
  void login() override {
    if (!settings.password.empty()) headers["Authorization"] = "Bearer " + settings.password;
  }

  // ---- what it knows. Its events are taken over too, so what changed is not one here
  void readMachines() override {
    renew();
    if (!followed_) get("/api", [this](const Json& about) {
      if (about["service"].str() != "agrigate" || about["api"].num(0) < kOldest) return fail(Fault::Unexpected, "the Agrigate there is too old: update it");
      last_ = about["lastEvent"].str();
      device_ = about["device"].isTrue();
      followed_ = true;
    });
    get("/api/machines", [this](const Json& answer) {
      take(answer);
      found.machines = machines;
    });
  }

  void readAnimals() override {
    renew();
    get("/api/animals", [this](const Json& answer) {
      for (const Json& a : answer["animals"].items()) found.animals.push_back(animal(a));
    });
  }

  void renew() {
    if (std::exchange(renew_, false)) post("/api/refresh?wait=10", Json::object({}), [](const Json&) {});
  }

  void take(const Json& answer) {
    machinesTag_ = answer["tag"].str();
    machines.clear();
    std::vector<Place> here;
    alone_ = answer["machines"].items().size() == 1;
    for (const Json& m : answer["machines"].items()) {
      machines.push_back(followed(called(machine(m))));
      if (!m["identifies"].isTrue()) continue;
      Place p;
      p.id = machines.back().id;
      p.name = machines.back().name;
      p.kind = machines.back().kind;
      p.animal = sighting(m["animal"]);
      p.since = timeMs(m["animal"]["since"].str());
      p.visitSince = timeMs(m["visitSince"].str());
      here.push_back(std::move(p));
    }
    places.all = std::move(here);
  }

  /** With one machine there, a button on its wall say, the settings here name that, and its routes without a name. */
  Machine called(Machine m) const {
    if (!alone_) return m;
    if (!settings.name.empty()) m.name = settings.name;
    if (m.driving)
      for (Route& r : m.driving->routes)
        if (const auto own = settings.routes.find(r.id); r.name.empty() && own != settings.routes.end()) r.name = own->second;
    return m;
  }

  // ---- what changes there, as it does. One request waits for it: buttons on a wall have room for few
  void tick() override {
    takeRoutes();
    showRoutes();
    if (!online() || !followed_ || asked_ || !due(next_)) return;
    ask("/api?tag=" + escape(tag_) + "&wait=" + std::to_string(kSeconds), kSeconds * 1000 + kAnswerMs, [this, asked = now](const Json& about) {
      const bool news = about["tag"].str() != tag_;
      next_ = news ? now : asked + kPauseMs;   // one that does not wait is not asked again all the time
      tag_ = about["tag"].str();
      if (about["lastEvent"].str() != last_) ask("/api/events?after=" + last_, kAnswerMs, [this](const Json& answer) {
        for (const Json& e : answer["events"].items()) tell(e);
        last_ = answer["last"].str();
      });
      if (about["tags"]["machines"].str() != machinesTag_) ask("/api/machines", kAnswerMs, [this, told = told_](const Json& answer) {
        if (told == told_) take(answer);
        else tag_.clear();   // from before a command's answer, maybe: asked again at once
      });
    });
  }

  /** The next wait starts when all of these are done. What did not come is new still by then. */
  void ask(const std::string& path, int timeoutMs, const std::function<void(const Json&)>& then) {
    asked_++;
    aside(request("GET", path, "", timeoutMs), [this, then](int status, const std::string& body) {
      asked_--;
      bool json = false;
      const Json answer = status == 200 ? Json::parse(body, &json) : Json();
      if (json) {
        then(answer);
        return told(Machines);
      }
      tag_.clear();
      next_ = now + kLongerMs;
      again(Machines);   // that says what is wrong
    });
  }

  void tell(const Json& e) {
    const auto what = event(e["kind"].str());
    if (!what) return;   // of a later generation
    const Machine at = machine(e["machine"]);
    Happening h{*what, timeMs(e["time"].str()), at.id, sighting(e["animal"]), state(e["state"].str())};
    if (!e["alarm"].isNull()) h.alarm = alarm(e["alarm"]);
    // it may be here before the machines as they are after it
    if (std::none_of(machines.begin(), machines.end(), [&at](const Machine& m) { return m.id == at.id; })) machines.push_back(at);
    if (h.event == Event::Identified) {
      Place& p = places.at(at.id, at.kind);
      p.animal = h.animal;
      p.since = h.time;
    }
    places.told.push_back(std::move(h));
  }

  // ---- a robot's own routes, step by step: buttons on a wall have no room to keep them and pass them on once, so they are kept here
  void takeRoutes() {
    const bool reads = device_ && !machines.empty() && machines.front().running && machines.front().running->what.rfind("routes/steps/", 0) == 0;
    if (reads && !takes_) {
      takes_ = true;
      passed_.clear();
      nextSteps_ = 0;
    }
    if (!takes_ || taking_ || !due(nextSteps_)) return;
    taking_ = true;
    aside(request("GET", "/api/machines/" + escape(machines.front().id) + "/routes/steps?tag=" + escape(passed_), "", kAnswerMs), [this, reads](int status, const std::string& body) {
      taking_ = false;
      const Json answer = status == 200 ? Json::parse(body) : Json();
      const Json& parts = answer["routes"];
      if (status == 200) passed_ = answer["tag"].str();
      for (const Json& part : parts.items())
        if (routes_.take(part)) remember();
      nextSteps_ = parts.items().empty() ? now + kStepsMs : now;
      takes_ = reads || !parts.items().empty();   // what was read last comes after it
    });
  }

  /** Its robot, with what the buttons do not know of the step that it is at. */
  Machine followed(Machine m) {
    if (!device_ || !alone_ || !m.driving) return m;
    routes_.follow(*m.driving);
    if (!m.driving->stepSince && routes_.learned()) remember();   // once for a run or a connection: these are kept as a whole
    return m;
  }
  void remember() { keep(Json::object({{"steps", routes_.all()}, {"took", routes_.took()}})); }

  void showRoutes() {
    if (watchers_.empty()) return;
    const Json shown = tagged(Json::object({{"routes", routes_.all()}}));
    for (size_t i = watchers_.size(); i-- > 0;) {
      const auto& [c, until] = watchers_[i];
      if (shown["tag"].str() == c->tag && !due(until)) continue;
      c->answered(200, shown);
      news = true;
      watchers_.erase(watchers_.begin() + (long)i);
    }
  }

  // ---- what its machines are told
  static bool isKey(const Command& c) { return c.what.rfind("panel/", 0) == 0 && c.what != "panel/open" && c.what != "panel/close"; }

  void pass(const std::shared_ptr<Command>& c, int timeoutMs) {
    std::string path = "/api/machines/" + escape(c->machine) + "/" + escape(c->what, "/");
    const bool get = c->method == "GET";
    if (get) {
      path += "?wait=" + std::to_string(c->waitMs / 1000) + "&tag=" + escape(c->tag);
      for (const auto& [key, value] : c->body.members()) path += "&" + key + "=" + escape(value.str());
    }
    aside(request(c->method, path, get || c->body.isNull() ? "" : c->body.dump(), timeoutMs), [this, c](int status, const std::string& body) {
      if (!keys_.empty() && keys_.front() == c) {
        keys_.pop_front();
        if (!keys_.empty()) pass(keys_.front(), kAnswerMs);
      }
      if (!handOn(*c, status, body)) return;
      const Json& after = c->answer["machine"];
      for (Machine& m : machines)
        if (m.id == after["id"].str()) m = followed(called(machine(after)));
      if (!isKey(*c)) told_++;
    });
  }

  /** Hands on what came back; false when it was no answer of an Agrigate that lets this one in. */
  bool handOn(Command& c, int status, const std::string& body) const {
    bool json;
    const Json answer = Json::parse(body, &json);
    if (!status) c.refuse(502, "unreachable", "no answer from " + settings.address + ": " + body);
    else if (!json) c.refuse(502, "unexpected", c.method + " " + c.what + ": HTTP " + std::to_string(status));
    else if (status == 401) c.refuse(502, "loginRejected", answer["message"].str());
    else c.answered(status, answer);
    return status && json && status != 401;
  }

  bool followed_ = false;   // from event last_ on
  bool alone_ = false;      // there is one machine there
  bool device_ = false;     // buttons on a wall
  std::string last_, tag_, machinesTag_;   // the last event, and the tags of everything and of the machines
  bool renew_ = false;
  uint32_t told_ = 0;       // commands that were answered, but for the panel's keys
  int asked_ = 0;
  int64_t next_ = 0;        // when the next one that waits may go
  std::deque<std::shared_ptr<Command>> keys_;
  OwnRoutes routes_;
  std::vector<std::pair<std::shared_ptr<Command>, int64_t>> watchers_;   // who waits for them, until then
  bool takes_ = false, taking_ = false;     // they are read there now; the next ones were asked
  std::string passed_;      // the tag of what was taken last
  int64_t nextSteps_ = 0;
};

}  // namespace

extern const Driver another;
const Driver another = {"agrigate", "Agrigate", {Machines, Animals}, "http", 80, "token", Kind::Unknown, false, make<AnotherAgrigate>};

}  // namespace agrigate
