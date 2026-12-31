// The Lely Discovery as a source of the farm: one machine, spoken to over Bluetooth, only when there
// is something to say. It takes one connection at a time, so a connection is made for a command or a
// read, serves whatever is asked meanwhile, puts the robot back as it was found and is closed.
//
// The robot's own logic (screens, steps, safety rules) is discovery::Robot, on a thread per connection
// (DiscoveryConnection.h). This hands it the bytes and one act at a time, and shows what it saw. What
// the API gives of it, in words: ../PROTOCOL.md.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <deque>

#include "Bytes.h"
#include "DiscoveryConnection.h"
#include "OwnRoutes.h"
#include "RunLog.h"
#include "Source.h"

using namespace discovery;

namespace agrigate {
namespace {

constexpr int64_t kReadMs = 900000;       // at most this often by itself, also after a failure: nobody else can use it meanwhile
constexpr int64_t kDueMs = 60000;         // but already this long after its next run was due, when it drives,
constexpr int64_t kDrivesMs = 120000;     // and then this often, to see when it is done,
constexpr int64_t kRunMs = 1800000;       // for this long after it was last seen to: it may drive out of reach
constexpr int kTries = 3;                 // Bluetooth sometimes fails once and works the next time
constexpr int64_t kAgainMs = 1000;
constexpr int64_t kPanelMs = 5000;        // the panel stays open this long after somebody looked at it
constexpr int64_t kQuestionMs = 60000;    // after a stop the robot asks something: the connection waits this long for the answer
constexpr int64_t kKeyMs = 1000;          // a key stays down this long after it was last said to be
constexpr int64_t kOwedForMs = 6 * 3600000;   // what the robot is owed after a lost connection is forgotten then: someone may have meant it
constexpr int64_t kSameMs = 2000;         // the time of the next run, by the second of the robot's clock
constexpr int64_t kPassing = 16, kAtOnce = 3;   // steps of its own routes that a small device has room for, and gives in one answer
constexpr int64_t kPassedMs = 20000;      // after the last one it needs that room again
constexpr double kMostChange = 1;         // of how far a step goes, at once, in meters: more is a slip of the finger
constexpr int64_t kRunsMs = 400 * kDayMs;   // its runs are kept for this long: a year, and the month to compare it with
constexpr size_t kNameBytes = 40;         // of a route: four of them are kept in the little memory of the buttons (firmware/)

int64_t steadyMs() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

const struct { const char* name; Key key; } kKeys[] = {
    {"soft1", Key::Soft1}, {"soft2", Key::Soft2}, {"soft3", Key::Soft3}, {"up", Key::Up}, {"startStop", Key::StartStop},
    {"back", Key::Back}, {"down", Key::Down}, {"prog", Key::Prog}, {"enter", Key::Enter}};

using Steps = std::vector<Step>;
/** A connection that is still to be made. */
const Steps kConnecting = {Step::Connect, Step::LogIn, Step::Read};

const char* name(Step s) {
  static const char* const words[] = {"connect", "logIn", "read", "scheduleOff", "menu", "select", "start", "answer", "stop", "manual", "charger", "change", "steps", "home", "scheduleOn"};
  return words[(int)s];
}

const char* name(Result r) {
  static const char* const words[] = {"", "unreachable", "loginRejected", "busy", "unexpected", "noConfirmation", "cancelled"};
  return words[(int)r];
}

Steps operator+(Steps a, const Steps& b) {
  a.insert(a.end(), b.begin(), b.end());
  return a;
}

/** "Connection failed." of "connection failed" */
std::string sentence(std::string said) {
  if (said.empty()) return said;
  said[0] = (char)toupper((unsigned char)said[0]);
  return said.back() == '.' ? said : said + '.';
}

/** "21:00" of "21:00:00" */
std::string minutes(const std::string& time) { return time.size() == 8 && time[2] == ':' && time[5] == ':' ? time.substr(0, 5) : time; }

/** From one time of the day ("21:00:00") to the next [time], in milliseconds; -1 when either is none. */
int64_t until(const std::string& clock, const std::string& time) {
  const auto seconds = [](const std::string& s) {
    int h, m, sec;
    return s.size() == 8 && std::sscanf(s.c_str(), "%2d:%2d:%2d", &h, &m, &sec) == 3 ? h * 3600 + m * 60 + sec : -1;
  };
  static constexpr int kDay = 24 * 3600;
  const int from = seconds(clock), to = seconds(time);
  return from < 0 || to < 0 ? -1 : (to - from + kDay) % kDay * 1000LL;
}

/** A step of its own routes, as the API gives it. */
Json json(const RouteStep& s) {
  static const char* const kinds[] = {"other", "water", "followWall", "alongWall", "straight", "corner", "charger"};
  const auto meters = [](std::optional<double> mm) { return mm ? Json(*mm / 1000) : Json(); };
  return Json::object({{"type", s.type}, {"kind", kinds[(int)s.kind]}, {"side", s.side == 'L' ? Json("left") : s.side == 'R' ? Json("right") : Json()},
                       {"distance", s.distance}, {"untilBump", s.untilBump}, {"angle", s.angle}, {"radius", meters(s.radius)}, {"wall", meters(s.wall)}, {"gyro", s.gyro}, {"back", s.back}});
}

/** A part of a route, for OwnRoutes. */
Json json(const ReadStep& s) {
  Json steps = Json::array();
  if (s.nr) steps.add(json(s.step));
  return Json::object({{"number", s.route}, {"from", std::max(s.nr, 1)}, {"steps", std::move(steps)}, {"last", s.last}});
}

Json bluetooth() {
  return Json::object({{"prefix", kBle.addressPrefix},
                       {"ble", Json::object({{"service", kBle.service}, {"rx", kBle.rx}, {"tx", kBle.tx}})},
                       {"classic", Json::object({{"service", kSppService}})}});
}

class Discovery : public Source {
 public:
  Discovery(const Driver& it, const Settings& s) : Discovery(it, rarely(s), Json::parse(s.memory)) {}
  Discovery(const Driver& it, const Settings& s, const Json& memory) : Source(it, s), routes_(memory["steps"], memory["took"]), runs_(memory["run"]) {
    rest_ = {kReadMs, kReadMs};
    lineWait_ = {kAgainMs, kAgainMs};
    images_ = unhex(memory["lasting"]["images"].str()).value_or("");
    if (const Json& owed = memory["owed"]; !owed.isNull()) {
      owed_ = owed["schedule"].isTrue();
      owedAt_ = (int64_t)owed["at"].num(0);
    }
    Machine m;
    m.id = s.id;
    m.name = s.name;
    m.kind = driver.machine;
    m.can = {"refresh", "start", "stop", "schedule", "answer", "routes", "steps", "change", "runs", "names", "panel", "manual"};
    Driving& d = m.driving.emplace();
    const Json& seen = memory["seen"];   // the last time, until it is read again
    if (!seen["schedule"].isNull()) d.schedule = seen["schedule"].isTrue();
    d.nextRun = seen["nextRun"].str();
    d.nextRunAt = (int64_t)seen["nextRunAt"].num(0);
    m.batteryVolt = seen["batteryVolt"].number();
    report_.updated = (int64_t)seen["at"].num(0);
    number_ = (int)seen["number"].num(0);
    for (const char* id : {"A", "B", "C", "D"}) {
      names_[id] = memory["lasting"]["names"][id].str();
      d.routes.push_back({id, nameOf(id), memory["lasting"]["runs"][id].str()});
    }
    machines.push_back(std::move(m));
  }

  Report report(What) const override { return report_; }
  bool online() const override { return report_.tried && report_.fault == Fault::None; }
  bool owes() const override { return owed_ >= 0; }

  void command(const std::shared_ptr<Command>& c) override {
    const size_t slash = c->what.find('/');
    const std::string first = c->what.substr(0, slash), rest = slash == std::string::npos ? "" : c->what.substr(slash + 1);
    const bool on = rest == "on", yes = rest == "yes";
    if (c->method == "GET" && c->what == "runs" && !settings.device) return c->answered(200, Json::object({{"runs", RunLog::within(c->body, were_)}}));
    if (c->method == "GET") return c->what == "panel" || c->what == "routes/steps" ? look(c) : unknown(*c);
    if (c->what == "refresh") return read(c);
    if (c->what == "cancel") return cancel(*c);
    if (c->what == "stop") return stopRoute(c);
    if (first == "routes") return route(c, rest);
    if (first == "schedule" && (on || rest == "off")) return schedule(c, on);
    if (first == "answer" && (yes || rest == "no")) return answer(c, yes);
    if (first == "manual" && (on || rest == "charger" || rest == "off")) return manual(c, rest);
    if (first == "panel") return panel(c, rest);
    unknown(*c);
  }

 protected:
  void start(What) override { read(nullptr); }

  // ---- the line
  Json line() override {
    if (robot_ || !wanted()) return Json();
    Json l = bluetooth();
    l.set("kind", "bluetooth");
    l.set("address", known(settings.address));
    return l;
  }
  void connected() override {
    phase_ = Phase::Greeting;
    greeted_ = 0;
    touched_ = false;
    if (owed_ >= 0 && (now < owedAt_ || now - owedAt_ > kOwedForMs)) owed_ = -1;
    robot_ = std::make_unique<Connection>(settings.password, dutch() ? Lang::Nl : Lang::En, images_, owed_, wake);
    robot_->act([](Robot& r, std::string&) { return r.connect(); }, true);
  }
  void disconnected() override {
    lost_ = robot_ != nullptr;
    if (robot_) robot_->down();
    else missed(sentence(trouble()));
  }
  void incoming(const std::string& data) override {
    if (robot_) robot_->received(data);
  }

  void tick() override {
    if (Driving& d = driving(); d.nextRunAt && due(d.nextRunAt)) {   // what comes after it is not known until it is read
      dueAt_ = d.schedule.value_or(false) ? d.nextRunAt : 0;
      d.nextRun.clear();
      d.nextRunAt = 0;
      news = true;
    }
    const int64_t since = drivesSince(), last = std::max(report_.updated, triedAt_);
    if (since && now - since < kRunMs) sooner(Machines, std::max(since + kDueMs, last + kDrivesMs));
    if (robot_) {
      robot_->watched(opened());
      const bool over = robot_->over();   // before its last news
      hear(robot_->news());
      if (over) {
        robot_.reset();
        seen_.screen.clear();
        seen_.screen.shrink_to_fit();
        seen_.highlighted.clear();
        seen_.highlighted.shrink_to_fit();
        seen_.display.reset();
        if (open()) hangUp();
        // the line was gone with the robot not as it was found: another connection puts it back, now
        if (std::exchange(lost_, false) && !leaving_ && tasks_.empty() && owed_ >= 0) {
          Task t{nullptr, [](Robot&, std::string&) { return Result::Ok; }};
          t.quiet = true;
          t.presses = false;
          tasks_.push_back(std::move(t));
        }
      }
    }
    if (!robot_ && !wanted()) hangUp();   // what the connection was being made for was called off
    if (robot_ && phase_ == Phase::Greeting && !wanted()) robot_->cancel();
    if (robot_ && phase_ == Phase::Ready) {
      if (!open()) {
        leave();
      } else if (!tasks_.empty()) {
        Task& t = tasks_.front();
        plan(t);
        phase_ = Phase::Acting;
        touched_ = touched_ || t.presses;
        seen_.cancellable = t.cancellable;
        robot_->act(t.act, t.cancellable);
      } else if (!wanted() && !touched_) {
        leave();   // whoever stands at the robot may be in its menus, or driving it by hand
      } else if (!wanted()) {
        phase_ = Phase::Leaving;
        robot_->act([](Robot& r, std::string&) { return r.finish(); }, false);
      }
    }
    passOn();
    logRuns();
    showRunning();
    showPanel();
  }

  // ---- the end: the robot is put back first
  void goodbye() override {
    leaving_ = true;
    lookedAt_ = stoppedAt_ = 0;
    watchers_.clear();
    letGo();
    const bool acting = phase_ == Phase::Acting && !tasks_.empty();
    if (robot_ && (acting || phase_ == Phase::Greeting)) robot_->cancel();
    tasks_.erase(tasks_.begin() + (acting ? 1 : 0), tasks_.end());
  }
  bool left() const override { return !robot_; }

 private:
  /** Something the robot has to do; the first one is under way once there is a connection. */
  struct Task {
    std::shared_ptr<Command> from;   // null: the source's own read, or a quiet one
    Act act;
    std::function<Steps()> plan = [] { return Steps(); };   // what it takes, of the robot as it is now
    std::function<void()> then = [] {};   // once it went well
    bool cancellable = true;
    bool quiet = false;      // nothing to tell of: a key, or putting the robot back
    bool presses = true;     // keys of the robot: it is put back as it was before it is let go
    bool opens = false;      // the panel

    bool connects = false;   // a connection had to be made for it
    Steps steps = {};
    size_t done = 0;
  };
  /** A key of the panel that is down. */
  struct Hold {
    std::string key;
    std::atomic<int64_t> until;   // steadyMs()
    const int64_t since = steadyMs();
  };

  static Settings rarely(Settings s) {
    if (s.refreshMs) s.refreshMs = std::max(s.refreshMs, kReadMs);
    return s;
  }
  static void unknown(Command& c) { c.refuse(404, "notFound", "a manure robot has no " + c.what); }
  bool dutch() const { return settings.language == "nl"; }
  const char* tr(const char* nl, const char* en) const { return dutch() ? nl : en; }

  Driving& driving() { return *machines.front().driving; }
  bool asks() const { return !machines.front().asks.empty(); }
  /** The panel is there for as long as somebody looks at it, once it was opened. */
  bool opened() const {
    return (lookedAt_ && now - lookedAt_ < kPanelMs) || std::any_of(tasks_.begin(), tasks_.end(), [](const Task& t) { return t.opens; });
  }
  bool wanted() const { return !tasks_.empty() || opened() || (stoppedAt_ && seen_.status.stopQuestion && now - stoppedAt_ < kQuestionMs); }
  bool ready() const { return robot_ && open() && phase_ != Phase::Greeting && phase_ != Phase::Gone; }

  // ---- commands: what each does, and the steps that takes, of the machine as it was seen last (while a
  // connection is made its screen is still coming)
  Steps toMenu() { return driving().schedule.value_or(true) ? Steps{Step::ScheduleOff, Step::Menu} : Steps{Step::Menu}; }
  Steps backHome() { return driving().schedule.value_or(true) ? Steps{Step::Home, Step::ScheduleOn} : Steps{Step::Home}; }

  /** When it was last seen to drive, or should have begun to by its schedule; 0: it does not. */
  int64_t drivesSince() const {
    return report_.fault == Fault::LoginRejected ? 0 : machines.front().state == State::Working ? report_.updated : dueAt_;
  }

  /** What the robot shows once there is a connection. */
  void read(const std::shared_ptr<Command>& c) {
    Task t{c, [](Robot&, std::string& done) { done = "read"; return Result::Ok; }};
    t.presses = false;
    tasks_.push_back(std::move(t));
  }

  void route(const std::shared_ptr<Command>& c, const std::string& what) {
    if (what == "read") {   // looks in the robot's menu
      const auto runs = std::make_shared<std::vector<std::string>>();
      Task t{c, [runs](Robot& r, std::string& done) {
        done = "read";
        return r.readRoutes(*runs);
      }};
      t.plan = [this] { return toMenu() + backHome(); };
      t.then = [this, runs] {
        std::vector<Route>& routes = driving().routes;
        for (size_t i = 0; i < routes.size() && i < runs->size(); i++) routes[i].runs = (*runs)[i];
        remember();
      };
      return tasks_.push_back(std::move(t));
    }
    if (what == "steps/read") return readSteps(c);
    if (what == "steps/change") return changeStep(c);
    const int number = what.empty() ? -1 : toupper((unsigned char)what[0]) - 'A';
    const std::string then = what.size() > 2 && what[1] == '/' ? what.substr(2) : "";
    const bool check = then == "check", button = then == "button";
    if (number >= 0 && number < (int)driving().routes.size() && then == "name") return nameRoute(c, driving().routes[(size_t)number]);
    if (number < 0 || number > 3 || !(check || button || then == "start")) return unknown(*c);
    Task t{c, [number, check, button](Robot& r, std::string& done) {
      const Status s = r.status();
      done = check ? "checked" : button && (s.driving || s.stopQuestion) ? "stopped" : "started";
      if (button && s.driving) return r.stopRoute();   // a route's button while a route runs is a safety stop
      if (button && s.stopQuestion) return Result::Ok;   // it was stopped, and asks
      return r.startRoute(number, check);
    }};
    t.plan = [this, check, button] {
      if (button && machines.front().state == State::Working) return Steps{Step::Stop};
      if (button && asks()) return Steps{};
      return toMenu() + Steps{Step::Select} + (check ? backHome() : Steps{Step::Start, Step::Answer});
    };
    t.then = [this] {
      stoppedAt_ = now;
      Machine m = machines.front();
      if (m.state != State::Unknown) return;
      m.state = State::Working;   // it was told to, and shows something in between
      put({std::move(m)});
    };
    tasks_.push_back(std::move(t));
  }

  // ---- the robot's own routes, step by step
  /** Those of the body, else all. They are there one by one (hear()). */
  void readSteps(const std::shared_ptr<Command>& c) {
    std::vector<int> wanted, known;
    for (const auto& [numbers, to] : {std::pair(c->body["routes"], &wanted), {settings.device ? c->body["known"] : routes_.numbers(), &known}})
      for (const Json& n : numbers.items()) {
        if (!n.isNumber() || n.num(0) < 1 || n.num(0) > 99) return c->refuse(400, "badRequest", tr("Routes hebben een nummer van 1 tot 99.", "Routes have a number from 1 to 99."));
        to->push_back((int)n.num(0));
      }
    Task t{c, [wanted, known](Robot& r, std::string& done) {
      done = "read";
      return r.readSteps(wanted, known);
    }};
    t.plan = [this] { return toMenu() + Steps{Step::Steps} + backHome(); };
    tasks_.push_back(std::move(t));
  }
  /** How far one of them goes. The route is read after that. */
  void changeStep(const std::shared_ptr<Command>& c) {
    const auto whole = [&c](const char* key, int most) {
      const double n = c->body[key].num(0);
      return n >= 1 && n <= most && n == std::floor(n) ? (int)n : 0;
    };
    const int route = whole("route", 99), step = whole("step", 250);
    const double from = c->body["from"].num(0), to = c->body["distance"].num(0);
    if (!route || !step || from <= 0 || to <= 0 || from == to) return c->refuse(400, "badRequest", tr("Hier hoort een route, een stap, hoe ver die nu gaat en hoe ver hij moet gaan.", "This takes a route, a step, how far that goes now and how far it has to go."));
    if (std::abs(to - from) > kMostChange + 0.0005) return c->refuse(400, "badRequest", tr("Een stap kan per keer hooguit 1 meter korter of langer.", "A step can be made at most 1 meter shorter or longer at once."));
    Task t{c, [=](Robot& r, std::string& done) {
      done = "changed";
      return r.changeStep(route, step, from, to);
    }};
    t.plan = [this] { return toMenu() + Steps{Step::Change, Step::Steps} + backHome(); };
    tasks_.push_back(std::move(t));
  }
  bool readsSteps() const { return !tasks_.empty() && tasks_.front().from && tasks_.front().from->what.rfind("routes/steps/", 0) == 0; }

  void take(ReadStep s) {
    if (!settings.device) {
      if (routes_.take(json(s))) remember();
      return;
    }
    if (passing_.size() == kPassing) passing_.pop_front();
    passing_.push_back(std::move(s));
    last_++;
    passedAt_ = now;
  }
  /** A small device has no room to keep them: who asks takes them, as they are read. It stops when nobody does. */
  void passOn() {
    if (passing_.empty()) return;
    if (!readsSteps()) {
      if (now - passedAt_ >= kPassedMs) forget();
    } else if (last_ - taken_ >= kPassing && !untaken_) {
      untaken_ = callOff(0);
    }
  }
  void forget() {
    passing_ = {};
    taken_ = last_;
  }
  /** The next ones after [tag]: that counts them. */
  Json passing(const std::string& tag) const {
    const int64_t first = last_ - (int64_t)passing_.size() + 1, after = tag.empty() ? 0 : std::atoll(tag.c_str()) + 1;
    int64_t at = after < first || after > last_ + 1 ? first : after;   // it may be of before a restart
    Json parts = Json::array();
    for (int n = 0; n < kAtOnce && at <= last_; n++, at++) parts.add(json(passing_[(size_t)(at - first)]));
    return Json::object({{"routes", std::move(parts)}, {"tag", std::to_string(at - 1)}});
  }

  /** The farm's own name for a route, "" for none: kept here, for everyone who asks. The robot knows none. */
  void nameRoute(const std::shared_ptr<Command>& c, Route& route) {
    const Json& given = c->body["name"];
    const std::string& to = given.str();
    if (!given.isText() || to.size() > kNameBytes || std::any_of(to.begin(), to.end(), [](unsigned char ch) { return ch < ' '; }))
      return c->refuse(400, "badRequest", tr("Een naam heeft hooguit 40 tekens.", "A name has at most 40 characters."));
    names_[route.id] = to;
    route.name = nameOf(route.id);
    remember();
    c->done("named");
  }
  std::string nameOf(const std::string& route) const {
    if (const std::string& own = names_.at(route); !own.empty()) return own;
    const auto named = settings.routes.find(route);
    return named == settings.routes.end() ? "" : named->second;
  }

  /** A safety stop; a start that did not get to starting is called off. */
  void stopRoute(const std::shared_ptr<Command>& c) {
    bool calledOff = false;
    for (size_t i = tasks_.size(); i-- > 0;) {
      if (!tasks_[i].from || tasks_[i].from->what.rfind("routes/", 0) != 0) continue;
      calledOff = true;
      callOff(i);
    }
    Task t{c, [calledOff](Robot& r, std::string& done) {
      done = "stopped";
      const Result result = r.status().stopQuestion ? Result::Ok : r.stopRoute();
      return result == Result::Busy && calledOff && !r.status().driving ? Result::Ok : result;
    }};
    t.plan = [this] { return asks() ? Steps{} : Steps{Step::Stop}; };
    t.then = [this] { stoppedAt_ = now; };
    t.cancellable = false;
    tasks_.push_back(std::move(t));
  }

  void schedule(const std::shared_ptr<Command>& c, bool on) {
    Task t{c, [on](Robot& r, std::string& done) {
      done = on ? "scheduleOn" : "scheduleOff";
      return r.setSchedule(on);
    }};
    t.plan = [this, on] { return driving().schedule == on ? Steps{} : Steps{on ? Step::ScheduleOn : Step::ScheduleOff}; };
    tasks_.push_back(std::move(t));
  }

  /** What the user answers to "finish the route?"; never without one: yes drives on. */
  void answer(const std::shared_ptr<Command>& c, bool finish) {
    Task t{c, [finish](Robot& r, std::string& done) {
      done = finish ? "continued" : "ended";
      return r.answerStop(finish);
    }};
    t.plan = [] { return Steps{Step::Answer}; };
    t.cancellable = false;
    tasks_.push_back(std::move(t));
  }

  /** Control by hand, on the robot's own screen for it: that opens its panel, whose keys drive. When nobody
   *  looks at that any more the robot goes back to its routes. */
  void manual(const std::shared_ptr<Command>& c, const std::string& to) {
    const bool charger = to == "charger", off = to == "off";
    Task t{c, [charger, off](Robot& r, std::string& done) {
      done = off ? "manualOff" : charger ? "charger" : "manualOn";
      const bool there = r.screen.isManual();
      if (off) return there || r.screen.isCharger() ? r.exitManual() : Result::Ok;
      return charger ? r.enterCharger() : there ? Result::Ok : r.enterManual();
    }};
    t.plan = [this, charger, off] {
      const bool there = ready() && seen_.manual, atCharger = ready() && seen_.charger;
      if (off) return !there && !atCharger ? Steps{} : owed_ == 1 ? Steps{Step::Home, Step::ScheduleOn} : Steps{Step::Home};
      if (atCharger && charger) return Steps{};
      const Steps steps = there ? Steps{} : (asks() ? Steps{Step::Answer, Step::Menu} : toMenu()) + Steps{Step::Manual};
      return charger ? steps + Steps{Step::Charger} : steps;
    };
    t.opens = !off;
    t.cancellable = !off;
    if (off) t.then = [this] { lookedAt_ = 0; };
    tasks_.push_back(std::move(t));
  }

  void cancel(Command& c) {
    if (tasks_.empty() || tasks_.front().quiet) return c.refuse(409, "busy", tr("Er is niets om te annuleren.", "There is nothing to cancel."));
    if (!callOff(0)) return c.refuse(409, "busy", tr("Het is te laat om te annuleren.", "It is too late to cancel."));
    c.done("cancelling");
  }
  /** False when it is too late for that. */
  bool callOff(size_t i) {
    if (i == 0 && phase_ == Phase::Acting) {
      if (!tasks_[0].cancellable || !seen_.cancellable) return false;
      robot_->cancel();
      return true;
    }
    end(i, Result::Cancelled, "", tr("Geannuleerd.", "Cancelled."));
    return true;
  }

  // ---- the panel
  void panel(const std::shared_ptr<Command>& c, const std::string& what) {
    if (what == "open") {
      Task t{c, [](Robot&, std::string& done) { done = "opened"; return Result::Ok; }};
      t.presses = false;
      t.opens = true;
      return tasks_.push_back(std::move(t));
    }
    if (what == "close") {
      letGo();
      lookedAt_ = 0;
      for (size_t i = tasks_.size(); i-- > 0;)
        if (std::exchange(tasks_[i].opens, false)) callOff(i);
      return c->done("closed");
    }
    const size_t slash = what.find('/');
    const std::string named = what.substr(0, slash), how = slash == std::string::npos ? "" : what.substr(slash + 1);
    const auto k = std::find_if(std::begin(kKeys), std::end(kKeys), [&named](const auto& k) { return named == k.name; });
    if (k == std::end(kKeys) || !(how.empty() || how == "down" || how == "up")) return unknown(*c);
    if (!opened() || !ready()) return c->refuse(409, "busy", tr("Het paneel is niet open.", "The panel is not open."));
    lookedAt_ = now;
    if (how.empty()) {
      Task t{c, [key = k->key](Robot& r, std::string& done) {
        done = "pressed";
        r.press(key);
        return Result::Ok;
      }};
      t.quiet = true;
      t.cancellable = false;
      return tasks_.push_back(std::move(t));
    }
    if (how == "down") hold(*k);
    else letGo();
    c->done(how.c_str());
  }

  /** Held as on the robot itself, where it drives while a key is down: until it is let go, or not said to be
   *  down again in time. */
  template <class Named>
  void hold(const Named& k) {
    if (hold_ && hold_->key == k.name && hold_->until > steadyMs()) {
      hold_->until = steadyMs() + kKeyMs;
      return;
    }
    letGo();
    hold_ = std::make_shared<Hold>();
    hold_->key = k.name;
    hold_->until = steadyMs() + kKeyMs;
    Task t{nullptr, [key = k.key, hold = hold_](Robot& r, std::string&) {
      const int64_t start = steadyMs();
      if (start - hold->since > kKeyMs) return Result::Ok;   // something else took its time: too late to press it now
      r.holdBegin(key);
      while ((hold->until > steadyMs() || steadyMs() - start < 80) && r.linked()) r.driveHold(20);   // the robot needs a press of some length
      r.holdEnd();
      return Result::Ok;
    }};
    t.quiet = true;
    t.cancellable = false;
    tasks_.push_back(std::move(t));
  }
  void letGo() {
    if (hold_) hold_->until = 0;
  }

  /** What the panel shows, or its routes are: as soon as that is something else than who asks knows, or in time. */
  void look(const std::shared_ptr<Command>& c) {
    watchers_.push_back({c, now + c->waitMs});
    showPanel();
  }

  void showPanel() {
    if (watchers_.empty()) return;
    const auto steps = [](const Watcher& w) { return w.from->what == "routes/steps"; };
    if (opened() && !std::all_of(watchers_.begin(), watchers_.end(), steps)) lookedAt_ = now;
    const Json shown = panel(), read = !settings.device && std::any_of(watchers_.begin(), watchers_.end(), steps) ? tagged(Json::object({{"routes", routes_.all()}})) : Json();
    for (size_t i = watchers_.size(); i-- > 0;) {
      Watcher& w = watchers_[i];
      const bool passes = settings.device && steps(w);
      const Json p = passes ? passing(w.from->tag) : steps(w) ? read : shown;
      if (p["tag"].str() == w.from->tag && !due(w.until)) continue;
      if (passes) {
        taken_ = std::max(taken_, (int64_t)std::atoll(p["tag"].str().c_str()));   // a tag is text: num() is 0 of it
        passedAt_ = now;
      }
      w.from->answered(200, p);
      news = true;
      watchers_.erase(watchers_.begin() + (long)i);
    }
  }

  Json panel() const {
    const bool there = ready();   // whatever for: what it shows while a route is started, too
    Json keys = Json::array();
    for (const auto& k : kKeys) keys.add(k.name);
    const auto on = [](int v) { return v < 0 ? Json() : Json(v != 0); };
    const auto number = [](const std::string& shown) { return shown.empty() ? Json() : Json(toNumber(shown)); };
    const auto& m = seen_.manual;
    const auto& c = seen_.charger;
    const auto areas = [](const std::vector<Display::Area>& all) {
      Json out = Json::array();
      for (const auto& a : all) out.add(Json::object({{"x", a.x}, {"y", a.y}, {"width", a.w}, {"height", a.h}}));
      return out;
    };
    Json display;
    if (there && seen_.display) {
      Json texts = Json::array(), pictures = Json::array();
      for (const auto& t : seen_.display->texts) texts.add(Json::object({{"x", t.x}, {"y", t.y}, {"text", t.text}}));
      for (const auto& p : seen_.display->pictures) pictures.add(Json::object({{"x", p.x}, {"y", p.y}, {"number", p.number}}));
      display = Json::object({{"width", Display::kWidth}, {"height", Display::kHeight}, {"texts", texts}, {"inverted", areas(seen_.display->inverted)}, {"frames", areas(seen_.display->frames)}, {"pictures", pictures}});
    }
    return tagged(Json::object({
        {"state", !opened() ? "closed" : there ? "open" : "opening"}, {"screen", there ? Json(seen_.screen) : Json()}, {"highlighted", there ? known(seen_.highlighted) : Json()}, {"display", display},
        {"language", known(seen_.status.language)}, {"keys", keys},
        {"manual", there && m ? Json::object({{"left", on(m->left)}, {"right", on(m->right)}, {"forward", on(m->forward)}}) : Json()},
        {"charger", there && c ? Json::object({{"left", c->left != 0}, {"right", c->right != 0}, {"volt", number(c->volt)}, {"amp", number(c->amp)}}) : Json()}}));
  }

  // ---- what the connection says
  void hear(Connection::News n) {
    if (n.seen) {   // before the frames: what it is owed is kept before the key goes that makes it so
      seen_ = std::move(*n.seen);
      if (seen_.images != images_ || seen_.owed != owed_) {
        images_ = seen_.images;
        if (std::exchange(owed_, seen_.owed) != owed_) owedAt_ = now;
        remember();
      }
      if (phase_ == Phase::Ready) look();
    }
    for (const Bytes& f : n.frames)
      if (open()) sendBytes(std::string(f.begin(), f.end()));
    for (const Step s : n.steps) took(s);
    for (ReadStep& s : n.read) take(std::move(s));
    if (!n.ended) return;
    if (std::exchange(untaken_, false) && n.ended->result == Result::Cancelled) {
      forget();
      n.ended = {{Result::Unexpected, "", tr("Het lezen is gestopt: de app haalde de routes niet op.", "It stopped reading: the app did not take the routes.")}};
    }
    const auto& [r, done, why] = *n.ended;
    switch (phase_) {
      case Phase::Greeting:
        if (r == Result::Ok) {
          report_.tried = true;
          report_.fault = Fault::None;
          report_.message.clear();
          tries_ = 0;
          whys_.clear();
          phase_ = Phase::Ready;
          return look(true);
        }
        if (r == Result::Unreachable) missed(why);
        else if (r != Result::Cancelled) giveUp(r, why);
        return leave();
      case Phase::Acting:
        phase_ = Phase::Ready;
        look();
        if (tasks_.empty()) return;
        if (r == Result::Ok) {
          if (tasks_.front().opens) lookedAt_ = now;
          tasks_.front().then();
        }
        return end(0, r, done, why);
      case Phase::Leaving:
        phase_ = Phase::Ready;
        if (!wanted()) leave();   // else it goes on
        return;
      default: return;
    }
  }

  void leave() {
    if (phase_ == Phase::Gone) return;
    phase_ = Phase::Gone;
    driving().stepSince = 0;   // it is not seen to end
    news = true;
    robot_->quit();
    remember();
  }

  /** The machine as the robot shows it now, once nothing runs that changes it for a moment. [first]: of this connection. */
  void look(bool first = false) {
    const Status& s = seen_.status;
    Machine m = machines.front();
    Driving& d = *m.driving;
    if (s.schedule >= 0) d.schedule = s.schedule == 1;   // while it drives it does not show it
    if (!s.nextRun.empty() || !s.busy) {
      d.nextRun = minutes(s.nextRun);
      const int64_t wait = until(s.clock, s.nextRun), at = wait < 0 ? 0 : now + wait;   // its clock and ours need not agree
      if (std::abs(at - d.nextRunAt) > kSameMs) d.nextRunAt = at;
    }
    if (s.batteryMv >= 0) m.batteryVolt = s.batteryMv / 1000.0;
    m.stateRaw = s.action.find_first_not_of("- ") == std::string::npos ? "" : s.action;   // dashes: nothing
    if (!s.language.empty()) m.language = s.language;
    m.asks = s.stopQuestion ? "finishRoute" : "";
    const std::string route = s.route.substr(std::min(s.route.find_first_not_of('0'), s.route.size()));   // "01" on its home screen, "1" on the other
    const int step = s.driving ? std::max(s.step, 0) : 0;
    const bool same = !first && s.driving && d.route == route;
    if (!same || step != d.step) d.stepSince = same && d.step && step == d.step + 1 ? now : 0;
    d.route = s.driving ? route : "";
    d.step = step;
    d.stepTakes.reset();
    if (!settings.device) routes_.follow(d);   // else whoever has room for its routes does it
    if (s.number >= 0 && s.batteryMv >= 0) {   // that is written last
      if (s.number < number_) note(tr("Het ritnummer van de robot begon opnieuw: hij is waarschijnlijk uit en weer aan geweest.", "The number of the robot's runs began anew: it was probably switched off and on again."));
      number_ = s.number;
    }
    m.state = s.driving ? State::Working : s.stopQuestion ? State::Assistance : s.busy ? State::Unknown : State::Idle;
    if (s.stopQuestion) runs_.stopped(now);
    else if (s.number >= 0 && s.driving) runs_.drives(now, s.number, route);
    else if (s.number >= 0 && s.batteryMv >= 0) runs_.stands(now, s.number, d.schedule.value_or(false) ? d.nextRunAt : 0, route);   // that is written last
    report_.updated = now;
    dueAt_ = 0;
    news = true;
    if (machines.front().state == State::Unknown) machines = {std::move(m)};   // not known before: no event
    else put({std::move(m)});
  }

  /** For the next time. */
  void remember() {
    const Driving& d = driving();
    Json runs = Json::object({}), names = Json::object({});
    for (const Route& r : d.routes)
      if (!r.runs.empty()) runs.set(r.id, r.runs);
    for (const auto& [route, name] : names_)
      if (!name.empty()) names.set(route, name);
    Json memory = Json::object({
        {"lasting", Json::object({{"images", hex(images_)}, {"runs", runs}, {"names", names}})},
        {"owed", owed_ < 0 ? Json() : Json::object({{"schedule", owed_ == 1}, {"at", owedAt_}})},
        {"seen", Json::object({{"schedule", d.schedule ? Json(*d.schedule) : Json()}, {"nextRun", known(d.nextRun)}, {"nextRunAt", d.nextRunAt}, {"batteryVolt", machines.front().batteryVolt}, {"at", report_.updated}, {"number", number_}})}});
    memory.set("run", runs_.memory());
    if (!routes_.all().items().empty()) memory.set("steps", routes_.all());
    if (Json took = routes_.took(); !took.isNull()) memory.set("took", std::move(took));
    keep(std::move(memory));
  }

  /** Those that are over now, to where they are kept. */
  void logRuns() {
    std::vector<Json> over = runs_.over(now);
    if (over.empty()) return;
    remember();   // without them
    if (settings.device) return keepRuns(std::move(over));
    were_ = RunLog::within(Json::object({{"from", timeText(now - kRunsMs)}}), were_);
    for (Json& run : over) were_.add(std::move(run));
    store(Json::object({{"runs", were_}}));
  }

  /** The task [i] is over: what it did, or why not. */
  void end(size_t i, Result r, const std::string& done, const std::string& why) {
    const Task t = std::move(tasks_[i]);
    tasks_.erase(tasks_.begin() + (long)i);
    news = true;
    if (t.from) {
      if (r == Result::Ok) t.from->done(done.c_str());
      else t.from->refuse(r == Result::Busy || r == Result::Cancelled ? 409 : 502, name(r), why);
      if (!t.quiet) machines.front().lastCommand = Ended{t.from->what, r == Result::Ok ? done : "", name(r), r == Result::Ok ? "" : why, now};
    } else if (!t.quiet) {   // the source's own read
      triedAt_ = now;
      found.machines = machines;
      if (r == Result::Ok) Source::done();
      else if (r == Result::Cancelled) drop();
      else fail(Fault::Unreachable, why);   // whatever it was (report_ tells): it is left alone as long
    }
  }

  /** No connection, this time. */
  void missed(const std::string& why) {
    if (std::find(whys_.begin(), whys_.end(), why) == whys_.end()) whys_.push_back(why);
    if (++tries_ < kTries) return;
    std::string all;
    for (const std::string& w : whys_) all += (all.empty() ? "" : " ") + w;
    giveUp(Result::Unreachable, all);
  }

  void giveUp(Result r, const std::string& why) {
    if (r == Result::Unreachable) runs_.away(now);
    report_.tried = true;
    report_.fault = r == Result::Unreachable ? Fault::Unreachable : r == Result::LoginRejected ? Fault::LoginRejected : Fault::Unexpected;
    report_.message = why;
    while (!tasks_.empty()) end(0, r, "", why);
    whys_.clear();
    tries_ = 0;
    lookedAt_ = stoppedAt_ = 0;
    news = true;
  }

  // ---- what it is doing
  /** Of the first task, as far as that is known before it began. */
  void plan(Task& t) {
    t.connects = t.connects || !ready();
    t.steps = (t.connects ? kConnecting : Steps{}) + t.plan();
    t.done = !t.connects ? 0 : ready() ? kConnecting.size() : phase_ == Phase::Greeting ? greeted_ : 0;
  }

  void took(Step s) {
    if (phase_ == Phase::Greeting) greeted_ = std::max(greeted_, std::min((size_t)s + 1, kConnecting.size()));
    if (phase_ != Phase::Acting || tasks_.empty()) return;
    Task& t = tasks_.front();
    const auto step = std::find(t.steps.begin(), t.steps.end(), s);
    if (step != t.steps.end()) t.done = (size_t)(step - t.steps.begin()) + 1;   // one it took before, when it does it all once more
  }

  void showRunning() {
    std::optional<Running> running;
    if (!tasks_.empty() && !tasks_.front().quiet) {
      Task& t = tasks_.front();
      if (phase_ != Phase::Acting) plan(t);
      running.emplace();
      running->what = t.from ? t.from->what : "refresh";
      for (const Step s : t.steps) running->steps.push_back(name(s));
      running->done = t.done;
      if (robot_ && phase_ == Phase::Greeting && seen_.syncPercent >= 0) running->progress = seen_.syncPercent;
      if (robot_ && phase_ == Phase::Acting && seen_.readPercent >= 0) running->progress = seen_.readPercent;
      running->cancellable = phase_ != Phase::Acting || (t.cancellable && seen_.cancellable);
    }
    std::optional<Running>& shown = machines.front().running;
    const auto same = [](const std::optional<Running>& a, const std::optional<Running>& b) {
      if (a.has_value() != b.has_value()) return false;
      return !a || (a->what == b->what && a->steps == b->steps && a->done == b->done && a->progress == b->progress && a->cancellable == b->cancellable);
    };
    if (same(running, shown)) return;
    shown = std::move(running);
    news = true;
  }

  enum class Phase { Greeting, Ready, Acting, Leaving, Gone };   // of the connection
  struct Watcher {
    std::shared_ptr<Command> from;
    int64_t until;
  };

  std::unique_ptr<Connection> robot_;
  Phase phase_ = Phase::Gone;
  size_t greeted_ = 0;         // so many of kConnecting were taken
  bool lost_ = false, leaving_ = false;
  bool touched_ = false;       // a key of the robot was pressed, by us, since it was connected
  std::vector<Task> tasks_;
  Seen seen_;
  Report report_;
  int tries_ = 0;              // to connect, and what went wrong in them
  std::vector<std::string> whys_;
  std::vector<Watcher> watchers_;
  int64_t lookedAt_ = 0, stoppedAt_ = 0;   // at the panel that was opened; a route was stopped
  int64_t dueAt_ = 0, triedAt_ = 0;        // a run that should have begun since it was last seen; the source's own read, however that went
  std::shared_ptr<Hold> hold_;
  std::map<std::string, std::string> names_;   // that the routes were given
  // of its own routes; or on a small device the last steps of them, the number of the last one, of the last that was taken, and when one came or went
  OwnRoutes routes_;
  std::deque<ReadStep> passing_;
  int number_ = 0;             // of its last run
  int64_t last_ = 0, taken_ = 0, passedAt_ = 0;
  bool untaken_ = false;       // reading them was called off as nobody takes them
  RunLog runs_;
  Json were_ = RunLog::within(Json(), settings.stored["runs"]);   // its runs that are over, but on a small device
  // to remember: the version of its pictures, and the schedule that the robot is owed (Robot::owed()) and since when
  std::string images_;
  int owed_ = -1;
  int64_t owedAt_ = 0;
};

}  // namespace

extern const Driver discovery;
const Driver discovery = {"discovery", "Lely Discovery", {Machines}, "bluetooth", 0, "pin", Kind::ManureRobot, false, make<Discovery>, bluetooth};

}  // namespace agrigate
