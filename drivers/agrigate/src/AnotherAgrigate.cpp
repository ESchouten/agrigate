// Another Agrigate: the farm service on the barn's computer, a button on the wall, the app on a
// desktop. It answers this same API (api/openapi.yaml), so what it knows is taken over as it is, it is
// told at once when something changes there, and what its machines can be told to do is passed on.
#include <cctype>
#include <cstring>

#include "HttpSource.h"

namespace agrigate {
namespace {

constexpr int kSeconds = 30, kAnswerMs = 15000;   // what a request that waits for news waits; and what any may take
constexpr int kCommandMs = 330000;   // a robot's first connection takes minutes
constexpr int64_t kPauseMs = 2000, kLongerMs = 15000;
constexpr int kOldest = 3;           // the first generation with machines, animals and events

std::string escape(const std::string& text) {   // the path of a command too: its slashes stay
  static const char* const hex = "0123456789ABCDEF";
  std::string o;
  for (unsigned char c : text) {
    if (isalnum(c) || strchr("-._/", c)) o += (char)c;
    else (o += '%') += {hex[c >> 4], hex[c & 15]};
  }
  return o;
}

class AnotherAgrigate : public HttpSource {
 public:
  using HttpSource::HttpSource;

  bool tells() const override { return true; }

  void refresh() override {
    renew_ = true;   // there too
    HttpSource::refresh();
  }

  void command(const std::shared_ptr<Command>& c) override {
    if (!isKey(*c)) return pass(c, c->method == "GET" ? (int)c->waitMs + kAnswerMs : kCommandMs);
    keys_.push_back(c);   // one after the other: a key that goes down after it came up would stay down
    if (keys_.size() == 1) pass(c, kAnswerMs);
  }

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
    tag_ = answer["tag"].str();
    machines.clear();
    std::vector<Place> here;
    alone_ = answer["machines"].items().size() == 1;
    for (const Json& m : answer["machines"].items()) {
      machines.push_back(called(machine(m)));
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

  /** With one machine there, a button on its wall say, the settings here name that and its routes. */
  Machine called(Machine m) const {
    if (!alone_) return m;
    if (!settings.name.empty()) m.name = settings.name;
    if (m.cleaning)
      for (Route& r : m.cleaning->routes)
        if (const auto own = settings.routes.find(r.id); own != settings.routes.end() && !own->second.empty()) r.name = own->second;
    return m;
  }

  // ---- what changes there, as it does: two requests that wait for it
  void tick() override {
    if (!online() || !followed_) return;
    listen(changes_, "/api/machines?tag=" + escape(tag_), [this, told = told_](const Json& answer) {
      if (answer["tag"].str() == tag_) return false;
      if (told != told_) return true;   // from before a command's answer, maybe: asked again at once
      take(answer);
      return true;
    });
    listen(events_, "/api/events?after=" + last_, [this](const Json& answer) {
      for (const Json& e : answer["events"].items()) tell(e);
      last_ = answer["last"].str();
      return !answer["events"].items().empty();
    });
  }

  struct Listening {
    bool asked = false;
    int64_t at = 0;   // the next time
  };
  /** [news]: takes an answer, and says whether it was news. */
  void listen(Listening& l, const std::string& path, const std::function<bool(const Json&)>& news) {
    if (l.asked || !due(l.at)) return;
    l.asked = true;
    // one that does not wait is not asked again all the time
    aside(request("GET", path + "&wait=" + std::to_string(kSeconds), "", kSeconds * 1000 + kAnswerMs), [this, &l, news, asked = now](int status, const std::string& body) {
      l.asked = false;
      bool json = false;
      const Json answer = status == 200 ? Json::parse(body, &json) : Json();
      if (json) {
        l.at = news(answer) ? now : asked + kPauseMs;
        return told(Machines);
      }
      l.at = now + kLongerMs;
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

  // ---- what its machines are told
  static bool isKey(const Command& c) { return c.what.rfind("panel/", 0) == 0 && c.what != "panel/open" && c.what != "panel/close"; }

  void pass(const std::shared_ptr<Command>& c, int timeoutMs) {
    std::string path = "/api/machines/" + escape(c->machine) + "/" + escape(c->what);
    if (c->method == "GET") path += "?wait=" + std::to_string(c->waitMs / 1000) + "&tag=" + escape(c->tag);
    aside(request(c->method, path, "", timeoutMs), [this, c](int status, const std::string& body) {
      if (!keys_.empty() && keys_.front() == c) {
        keys_.pop_front();
        if (!keys_.empty()) pass(keys_.front(), kAnswerMs);
      }
      bool json;
      const Json answer = Json::parse(body, &json);
      if (!status) return c->refuse(502, "unreachable", "no answer from " + settings.address + ": " + body);
      if (!json) return c->refuse(502, "unexpected", c->method + " " + c->what + ": HTTP " + std::to_string(status));
      if (status == 401) return c->refuse(502, "loginRejected", answer["message"].str());
      const Json& after = answer["machine"];
      for (Machine& m : machines)
        if (m.id == after["id"].str()) m = called(machine(after));
      if (!isKey(*c)) told_++;
      c->answered(status, answer);
    });
  }

  bool followed_ = false;   // from event last_ on
  bool alone_ = false;      // there is one machine there
  std::string last_, tag_;
  bool renew_ = false;
  uint32_t told_ = 0;       // commands that were answered, but for the panel's keys
  Listening changes_, events_;
  std::deque<std::shared_ptr<Command>> keys_;
};

}  // namespace

extern const Driver another;
const Driver another = {"agrigate", "Agrigate", {Machines, Animals}, "http", 80, "token", false, make<AnotherAgrigate>};

}  // namespace agrigate
