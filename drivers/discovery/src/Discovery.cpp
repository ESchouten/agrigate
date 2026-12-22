// The Lely Discovery as a source of the farm: one machine, spoken to over Bluetooth, only when there
// is something to say. It takes one connection at a time, so a connection is made for a command or a
// read, serves whatever is asked meanwhile, puts the robot back as it was found and is closed.
//
// The robot's own logic (screens, steps, safety rules) is the blocking discovery::Robot, the same as
// on the buttons. It runs on a thread per connection (Connection); the source hands it the bytes and
// one act at a time, and shows what it saw. What the API gives of it, in words: PROTOCOL.md.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <thread>

#include "DiscoveryRobot.h"
#include "Source.h"

using namespace discovery;

namespace agrigate {
namespace {

constexpr int64_t kReadMs = 900000;       // at most this often by itself, also after a failure: nobody else can use it meanwhile
constexpr int kTries = 3;                 // Bluetooth sometimes fails once and works the next time
constexpr int64_t kAgainMs = 1000;
constexpr int64_t kWatchedMs = 5000;      // the panel stays open this long after it was last asked for
constexpr int64_t kQuestionMs = 60000;    // after a stop the robot asks something: the connection waits this long for the answer
constexpr int64_t kKeyMs = 1000;          // a key stays down this long after it was last said to be
constexpr int64_t kOwedForMs = 6 * 3600000;   // what the robot is owed after a lost connection is forgotten then: someone may have meant it

int64_t steadyMs() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

int64_t clockMs() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

const struct { const char* name; Key key; } kKeys[] = {
    {"soft1", Key::Soft1}, {"soft2", Key::Soft2}, {"soft3", Key::Soft3}, {"up", Key::Up}, {"startStop", Key::StartStop},
    {"back", Key::Back}, {"down", Key::Down}, {"prog", Key::Prog}, {"enter", Key::Enter}};

const char* name(Step s) {
  static const char* const words[] = {"", "linked", "loggedIn", "ready", "scheduleOff", "scheduleOn", "menu",
                                      "selected", "startPressed", "answered", "restored", "syncing", "manual"};
  return words[(int)s];
}

/** What the robot's logic says ("the robot is busy; nothing was pressed") for people: "The robot is busy. Nothing was pressed." */
std::string sentences(const std::string& said) {
  std::string all;
  bool first = true;
  for (const char c : said) {
    if (first && c == ' ') all += c;
    else all += c == ';' ? '.' : first && c >= 'a' && c <= 'z' ? (char)(c - 32) : c;
    first = c == ';' || (first && c == ' ');
  }
  return all.empty() || all.back() == '.' ? all : all + '.';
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

/** The robot as it was last seen. */
struct Seen {
  Status status;
  std::string screen, highlighted;   // its display, and the selected row
  std::optional<ManualState> manual;
  std::optional<ChargerState> charger;
  int progress = -1;
  bool cancellable = false;

  std::string text() const {   // the same as long as it shows the same
    std::string t = screen + '\n' + highlighted + '\n' + std::to_string(progress) + (cancellable ? "c" : "") + (status.stopQuestion ? "?" : "") + (status.driving ? ">" : "");
    if (manual) t += std::to_string(manual->left) + std::to_string(manual->right) + std::to_string(manual->forward);
    if (charger) t += std::to_string(charger->left) + std::to_string(charger->right);
    return t;
  }
};

/** What the robot does with a connection; [done] is what it did, in a word. */
using Act = std::function<Result(discovery::Robot&, std::string& done)>;

/** One connection: the robot's own logic on a thread. Every call here is the farm's, but the
 *  Transport's: those are the robot's. */
class Connection : private Transport {
 public:
  /** [memory]: what an earlier one left to remember. */
  Connection(const std::string& pin, Lang lang, const Json& memory, std::function<void()> wake) : robot_(*this, encryptPin(pin.c_str()), image_), wake_(std::move(wake)) {
    const std::string& image = memory["image"].str();
    if (image.size() == 2 * sizeof image_)
      for (size_t i = 0; i < sizeof image_; i++) image_[i] = (uint8_t)strtol(image.substr(i * 2, 2).c_str(), nullptr, 16);
    const int64_t at = (int64_t)memory["owedAt"].num(0);
    if (!memory["owedPlanning"].isNull() && clockMs() - at >= 0 && clockMs() - at <= kOwedForMs) {
      owed_ = memory["owedPlanning"].isTrue();
      owedAt_ = at;
      robot_.setOwedPlanning(owed_);
    }
    robot_.lang = lang;
    const auto received = onData;   // the robot's own; what it shows then is looked at after it
    onData = [this, received](const uint8_t* data, size_t size) {
      received(data, size);
      look();
    };
    cancelled = [this] { return cancel_.load(); };
    robot_.onStep = [this](Step s) {
      look();
      tell([&] { news_.steps.push_back(name(s)); });
    };
    robot_.onOwed = [this](int) { look(); };   // kept before the key that makes it so is sent
    thread_ = std::thread([this] { run(); });
  }
  /** Not with the farm's lock held, unless it [ended]. */
  ~Connection() override {
    down();   // what it was doing ends soon
    quit();
    thread_.join();
  }

  struct News {
    std::vector<Bytes> frames;   // for the robot
    std::vector<std::string> steps;
    std::optional<Result> result;   // the act is done
    std::string done, why;
    std::optional<Seen> seen;
    Json memory;
  };
  News news() {
    std::lock_guard<std::mutex> lock(mu_);
    return std::exchange(news_, News());
  }
  void act(Act act, bool cancellable) {
    tell([&] {
      act_ = std::move(act);
      cancellable_ = cancellable;
      cancel_ = false;
    }, false);
  }
  void cancel() { cancel_ = true; }
  void received(const std::string& data) { tell([&] { inbox_.insert(inbox_.end(), data.begin(), data.end()); }, false); }
  /** The line is gone: what runs ends soon. */
  void down() { tell([&] { up_ = false; }, false); }
  /** It is over; [ended] once the last bytes are in the news. */
  void quit() { tell([&] { quit_ = true; }, false); }
  bool ended() const { return ended_; }

 private:
  // ---- the robot's line
  bool connect() override { return linkUp(); }   // the host opened it, and closes it
  void disconnect() override {}
  bool linkUp() override {
    std::lock_guard<std::mutex> lock(mu_);
    return up_;
  }
  bool write(const Bytes& frame) override {
    if (!linkUp()) return false;
    tell([&] { news_.frames.push_back(frame); });
    return true;
  }
  uint32_t now() override { return (uint32_t)steadyMs(); }
  void pump(uint32_t ms) override {
    Bytes data;
    {
      std::unique_lock<std::mutex> lock(mu_);
      changed_.wait_for(lock, std::chrono::milliseconds(ms), [this] { return !inbox_.empty() || !up_ || quit_ || act_; });
      data.swap(inbox_);
    }
    if (!data.empty()) onData(data.data(), data.size());
  }

  // ---- its thread
  void run() {
    for (;;) {
      Act act;
      {
        std::lock_guard<std::mutex> lock(mu_);
        if (quit_) break;
        act = std::exchange(act_, nullptr);
      }
      if (!act) {
        robot_.idle(50);
        continue;
      }
      robot_.clearCancel();
      acting_ = true;
      look();   // it can be cancelled from now on
      std::string done;
      const Result r = act(robot_, done);
      acting_ = false;
      look();
      std::string why;
      if (r != Result::Ok) {
        const std::string& more = robot_.lastError();   // the first line: after it is the screen
        why = more.empty() ? resultText(r, robot_.lang) : more.substr(0, more.find('\n'));
      }
      tell([&] {
        news_.result = r;
        news_.done = done;
        news_.why = why;
      });
    }
    robot_.disconnect();
    wake_();
    ended_ = true;
  }

  /** Looks at the robot: what changed is news. */
  void look() {
    Seen s;
    const Screen& screen = robot_.screen;
    s.status = robot_.status();
    s.screen = screen.text();
    if (screen.isManual()) s.manual = screen.manual();
    if (screen.isCharger()) s.charger = screen.charger();
    if (!s.manual && !s.charger) s.highlighted = screen.highlighted();   // there the boxes are settings
    s.progress = robot_.syncPercent();
    s.cancellable = acting_ && cancellable_ && robot_.cancellable();
    if (robot_.owedPlanning() != owed_) {
      owed_ = robot_.owedPlanning();
      owedAt_ = clockMs();
    }
    Json memory = Json::object({});
    if (image_[0]) {
      static const char* const hex = "0123456789abcdef";
      std::string image;
      for (uint8_t b : image_) image += {hex[b >> 4], hex[b & 15]};
      memory.set("image", image);
    }
    if (owed_ >= 0) {
      memory.set("owedPlanning", owed_ != 0);
      memory.set("owedAt", owedAt_);
    }
    const std::string shows = s.text(), keeps = memory.dump();
    if (shows == shows_ && keeps == keeps_) return;
    tell([&] {
      if (shows != shows_) news_.seen = std::move(s);
      if (keeps != keeps_) news_.memory = std::move(memory);
    });
    shows_ = shows;
    keeps_ = keeps;
  }

  /** Changes what both threads share; [out]: there is news for the farm. */
  template <class Change>
  void tell(Change change, bool out = true) {
    {
      std::lock_guard<std::mutex> lock(mu_);
      change();
    }
    if (out) wake_();
    else changed_.notify_all();
  }

  std::mutex mu_;
  std::condition_variable changed_;
  Bytes inbox_;
  Act act_;
  News news_;
  bool up_ = true, quit_ = false;
  std::atomic<bool> cancellable_{false}, cancel_{false}, ended_{false};

  // its thread's
  uint8_t image_[9] = {'D', 'I', 'S', '0', '0', '1', '8', 'T', '4'};   // the set that robots have since years: one with another sends its own, once
  discovery::Robot robot_;
  bool acting_ = false;
  int owed_ = -1;   // the schedule the robot is owed, and since when
  int64_t owedAt_ = 0;
  std::string shows_, keeps_;
  const std::function<void()> wake_;
  std::thread thread_;
};

Json bluetooth() {
  return Json::object({{"prefix", kBle.addressPrefix},
                       {"ble", Json::object({{"service", kBle.service}, {"rx", kBle.rx}, {"tx", kBle.tx}})},
                       {"classic", Json::object({{"service", kSppService}})}});
}

class Discovery : public Source {
 public:
  Discovery(const Driver& d, const Settings& s) : Source(d, rarely(s)), memory_(Json::parse(s.memory)) {
    rest_ = {kReadMs, kReadMs};
    lineWait_ = {kAgainMs, kAgainMs};
    Machine m;
    m.id = s.address.empty() ? s.id : s.address;
    m.name = s.name;
    m.kind = Kind::ManureRobot;
    m.can = {"refresh", "start", "stop", "schedule", "answer", "routes", "panel", "manual"};
    m.cleaning.emplace();
    const Json& seen = memory_["seen"];   // the last time, until it is read again
    if (!seen["schedule"].isNull()) m.cleaning->schedule = seen["schedule"].isTrue();
    m.cleaning->nextRun = minutes(seen["nextRun"].str());
    m.cleaning->nextRunAt = (int64_t)seen["nextRunAt"].num(0);
    m.cleaning->batteryVolt = seen["batteryVolt"].number();
    report_.updated = (int64_t)seen["at"].num(0);
    for (const char* id : {"A", "B", "C", "D"}) {
      const auto named = s.routes.find(id);
      m.cleaning->routes.push_back({id, named == s.routes.end() ? "" : named->second, memory_["runs"][id].str()});
    }
    machines.push_back(m);
  }

  Report report(What) const override { return report_; }
  bool online() const override { return report_.tried && report_.fault == Fault::None; }
  bool isMachine() const override { return true; }

  void command(const std::shared_ptr<Command>& c) override {
    const std::string& what = c->what;
    const size_t slash = what.find('/');
    const std::string first = what.substr(0, slash), rest = slash == std::string::npos ? "" : what.substr(slash + 1);
    if (c->method == "GET") return what == "panel" ? watch(c) : unknown(*c);
    if (what == "refresh") return read(c);
    if (what == "cancel") return cancel(*c);
    if (what == "stop") return stopRoute(c);
    if (first == "routes") return route(c, rest);
    if (first == "panel") return key(c, rest);
    if (first == "manual" && (rest == "on" || rest == "charger" || rest == "off")) return manual(c, rest);
    if (first == "schedule" && (rest == "on" || rest == "off")) {
      const bool on = rest == "on";
      return add({c, [on](discovery::Robot& r, std::string& done) {
        done = on ? "scheduleOn" : "scheduleOff";
        return r.setPlanning(on);
      }});
    }
    if (first == "answer" && (rest == "yes" || rest == "no")) {   // never without the user: yes drives on
      const bool finish = rest == "yes";
      return add({c, [finish](discovery::Robot& r, std::string& done) {
        done = finish ? "continued" : "ended";
        return r.answerStop(finish);
      }, false});
    }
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
    touched_ = false;
    robot_ = std::make_unique<Connection>(settings.password, settings.language == "nl" ? Lang::Nl : Lang::En, memory_, wake);
    robot_->act([](discovery::Robot& r, std::string&) { return r.connect(); }, true);
  }
  void disconnected() override {
    lost_ = robot_ != nullptr;
    if (robot_) robot_->down();
    else missed(trouble());
  }
  void incoming(const std::string& data) override {
    if (robot_) robot_->received(data);
  }

  void tick() override {
    if (robot_) {
      const bool ended = robot_->ended();   // before its last news
      hear(robot_->news());
      if (ended) {
        robot_.reset();
        if (open()) hangUp();
        // the line was gone with the robot not as it was found: another connection puts it back, now
        if (std::exchange(lost_, false) && !leaving_ && tasks_.empty() && !memory_["owedPlanning"].isNull()) {
          Task t{nullptr, [](discovery::Robot&, std::string&) { return Result::Ok; }};
          t.key = true;
          t.presses = false;
          add(std::move(t));
        }
      }
    }
    if (robot_ && phase_ == Phase::Ready) {
      if (!open()) {
        leave();
      } else if (!tasks_.empty()) {
        phase_ = Phase::Acting;
        touched_ = touched_ || tasks_.front().presses;
        seen_.cancellable = tasks_.front().cancellable;
        robot_->act(tasks_.front().act, tasks_.front().cancellable);
      } else if (!wanted() && !touched_) {
        leave();   // whoever stands at the robot may be in its menus, or driving it by hand
      } else if (!wanted()) {
        phase_ = Phase::Leaving;
        robot_->act([](discovery::Robot& r, std::string&) { return r.finish(); }, false);
      }
    }
    showRunning();
    showPanel();
  }

  // ---- the end: the robot is put back first
  void goodbye() override {
    leaving_ = true;
    askedAt_ = stoppedAt_ = 0;
    watchers_.clear();
    if (hold_) hold_->until = 0;
    const bool acting = phase_ == Phase::Acting && !tasks_.empty();
    if (robot_ && (acting || phase_ == Phase::Greeting)) robot_->cancel();
    tasks_.erase(tasks_.begin() + (acting ? 1 : 0), tasks_.end());
  }
  bool left() const override { return !robot_; }

 private:
  struct Task {
    std::shared_ptr<Command> from;   // null: the source's own read, or a held key
    Act act;
    bool cancellable = true;
    std::function<void()> then = nullptr;   // what is known once it went well
    bool key = false;        // nothing to tell of
    bool presses = true;   // keys of the robot: it is put back as it was before it is let go
    std::vector<std::string> steps = {};
  };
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

  bool watched() const { return askedAt_ && now - askedAt_ < kWatchedMs; }
  bool wanted() const { return !tasks_.empty() || watched() || (stoppedAt_ && seen_.status.stopQuestion && now - stoppedAt_ < kQuestionMs); }
  bool connectedNow() const { return robot_ && phase_ != Phase::Greeting && phase_ != Phase::Gone; }
  void add(Task t) { tasks_.push_back(std::move(t)); }

  // ---- commands
  /** What the robot shows once there is a connection. */
  void read(const std::shared_ptr<Command>& c) {
    Task t{c, [](discovery::Robot&, std::string& done) { done = "read"; return Result::Ok; }};
    t.presses = false;
    add(std::move(t));
  }

  void route(const std::shared_ptr<Command>& c, const std::string& what) {
    if (what == "read") {   // looks in the robot's menu, with the schedule off for a moment
      const auto runs = std::make_shared<std::vector<std::string>>();
      return add({c, [runs](discovery::Robot& r, std::string& done) {
        done = "read";
        return r.readRoutes(*runs);
      }, true, [this, runs] {
        std::vector<Route>& routes = machines.front().cleaning->routes;
        for (size_t i = 0; i < routes.size() && i < runs->size(); i++) routes[i].runs = (*runs)[i];
        remember();
      }});
    }
    const char letter = what.empty() ? 0 : (char)toupper((unsigned char)what[0]);
    const std::string then = what.size() > 2 && what[1] == '/' ? what.substr(2) : "";
    if (letter < 'A' || letter > 'D' || (then != "start" && then != "check" && then != "button")) return unknown(*c);
    const bool check = then == "check", button = then == "button";
    add({c, [letter, check, button](discovery::Robot& r, std::string& done) {
      if (button && r.drivingRoute()) {   // a route's button while a route runs is a safety stop
        done = "stopped";
        return r.stopRoute();
      }
      if (button && r.stopQuestion()) {   // it was stopped, and asks
        done = "stopped";
        return Result::Ok;
      }
      done = check ? "checked" : "started";
      return r.startRoute(letter, check);
    }, true, [this] {
      stoppedAt_ = now;
      Machine m = machines.front();
      if (m.state != State::Unknown) return;
      m.state = State::Working;   // it was told to, and shows something in between
      put({std::move(m)});
    }});
  }

  /** A safety stop; a start that did not get to starting is called off. */
  void stopRoute(const std::shared_ptr<Command>& c) {
    bool calledOff = false;
    for (size_t i = tasks_.size(); i-- > 0;) {
      const Task& t = tasks_[i];
      if (!t.from || t.from->what.rfind("routes/", 0) != 0) continue;
      calledOff = true;
      if (i == 0 && phase_ == Phase::Acting) {
        robot_->cancel();
        continue;
      }
      end(t, Result::Cancelled, "", resultText(Result::Cancelled, Lang::En));
      tasks_.erase(tasks_.begin() + (long)i);
    }
    add({c, [calledOff](discovery::Robot& r, std::string& done) {
      done = "stopped";
      const Result result = r.stopQuestion() ? Result::Ok : r.stopRoute();
      return result == Result::Busy && calledOff ? Result::Ok : result;
    }, false, [this] { stoppedAt_ = now; }});
  }

  /** Control by hand, on the robot's own screen for it: the connection stays for as long as the panel is
   *  asked for, and its keys drive. Without that the robot goes back to its routes. */
  void manual(const std::shared_ptr<Command>& c, const std::string& to) {
    if (to == "off")
      return add({c, [](discovery::Robot& r, std::string& done) {
        done = "manualOff";
        return r.inManual() || r.inCharger() ? r.exitManual() : Result::Ok;
      }, false, [this] { askedAt_ = 0; }});
    add({c, [charger = to == "charger"](discovery::Robot& r, std::string& done) {
      done = charger ? "charger" : "manualOn";
      return charger ? r.enterCharger() : r.inManual() ? Result::Ok : r.enterManual();
    }, true, [this] { askedAt_ = now; }});
  }

  void cancel(Command& c) {
    if (tasks_.empty()) return c.refuse(409, "busy", "there is nothing to cancel");
    if (phase_ == Phase::Acting && robot_) {
      if (!tasks_.front().cancellable || !seen_.cancellable) return c.refuse(409, "busy", "it is too late to cancel it");
      robot_->cancel();
    } else {
      end(tasks_.front(), Result::Cancelled, "", "cancelled");
      tasks_.erase(tasks_.begin());
      if (tasks_.empty() && robot_ && phase_ == Phase::Greeting) robot_->cancel();
      else if (tasks_.empty() && !robot_) hangUp();
    }
    c.done("cancelling");
  }

  // ---- the panel
  void watch(const std::shared_ptr<Command>& c) {
    askedAt_ = now;
    if (!panelFault_.empty()) return c->refuse(502, "unreachable", std::exchange(panelFault_, ""));
    watchers_.push_back({c, now + c->waitMs});
    showPanel();
  }

  Json panel() const {
    Json keys = Json::array();
    for (const auto& k : kKeys) keys.add(k.name);
    const auto on = [](int v) { return v < 0 ? Json() : Json(v != 0); };
    const bool there = connectedNow();
    const auto& m = seen_.manual;
    const auto& c = seen_.charger;
    return tagged(Json::object({
        {"connected", there}, {"progress", seen_.progress < 0 || there ? Json() : Json(seen_.progress)}, {"screen", there ? Json(seen_.screen) : Json()},
        {"highlighted", there ? known(seen_.highlighted) : Json()}, {"language", known(seen_.status.language)}, {"keys", keys},
        {"manual", there && m ? Json::object({{"left", on(m->left)}, {"right", on(m->right)}, {"forward", on(m->forward)}}) : Json()},
        {"charger", there && c ? Json::object({{"left", c->left != 0}, {"right", c->right != 0}, {"volt", number(c->volt)}, {"amp", number(c->amp)}}) : Json()}}));
  }
  static Json number(const std::string& shown) { return shown.empty() ? Json() : Json(strtod(shown.c_str(), nullptr)); }

  void showPanel() {
    if (watchers_.empty()) return;
    askedAt_ = now;
    const Json p = panel();
    for (size_t i = watchers_.size(); i-- > 0;) {
      Watcher& w = watchers_[i];
      if (p["tag"].str() == w.from->tag && !due(w.until)) continue;
      w.from->answered(200, p);
      news = true;
      watchers_.erase(watchers_.begin() + (long)i);
    }
  }

  void key(const std::shared_ptr<Command>& c, const std::string& what) {
    const size_t slash = what.find('/');
    const std::string named = what.substr(0, slash), how = slash == std::string::npos ? "" : what.substr(slash + 1);
    const auto k = std::find_if(std::begin(kKeys), std::end(kKeys), [&named](const auto& k) { return named == k.name; });
    if (k == std::end(kKeys) || !(how.empty() || how == "down" || how == "up")) return unknown(*c);
    if (!connectedNow()) return c->refuse(409, "busy", "the panel is not open");
    askedAt_ = now;
    const Key key = k->key;
    if (how.empty()) return add({c, [key](discovery::Robot& r, std::string& done) { done = "pressed"; return r.press(key); }, false, nullptr, true});
    const bool same = hold_ && hold_->key == named && hold_->until > steadyMs();
    if (how == "up" || (hold_ && !same)) {
      if (hold_) hold_->until = 0;
      if (how == "up") return c->done("up");
    }
    if (same) {
      hold_->until = steadyMs() + kKeyMs;
      return c->done("down");
    }
    hold_ = std::make_shared<Hold>();
    hold_->key = named;
    hold_->until = steadyMs() + kKeyMs;
    // held as on the robot itself: in manual control it drives while a key is down
    add({nullptr, [key, hold = hold_](discovery::Robot& r, std::string&) {
      const int64_t start = steadyMs();
      if (start - hold->since > kKeyMs) return Result::Ok;   // something else took its time: too late to press it now
      r.holdBegin(key);
      while ((hold->until > steadyMs() || steadyMs() - start < 80) && r.linked()) r.driveHold(20);   // the robot needs a press of some length
      r.holdEnd();
      return Result::Ok;
    }, false, nullptr, true});
    c->done("down");
  }

  // ---- what the connection says
  void hear(Connection::News n) {
    if (!n.memory.isNull()) {
      for (const char* what : {"runs", "seen"})
        if (!memory_[what].isNull()) n.memory.set(what, memory_[what]);
      memory_ = std::move(n.memory);
      keep(memory_);
    }
    for (const Bytes& f : n.frames)
      if (open()) sendBytes(std::string(f.begin(), f.end()));
    if (!tasks_.empty())
      for (const std::string& s : n.steps)
        if (tasks_.front().steps.empty() || tasks_.front().steps.back() != s) tasks_.front().steps.push_back(s);   // "syncing", again for every part
    if (n.seen) {
      seen_ = std::move(*n.seen);
      if (phase_ == Phase::Ready) look();
    }
    if (!n.result) return;
    const Result r = *n.result;
    switch (phase_) {
      case Phase::Greeting:
        if (r == Result::Ok) {
          report_.tried = true;
          report_.fault = Fault::None;
          report_.message.clear();
          tries_ = 0;
          whys_.clear();
          phase_ = Phase::Ready;
          look();
          return;
        }
        if (r == Result::ConnectFailed) missed(n.why);
        else if (r != Result::Cancelled) giveUp(r == Result::PinRejected ? Fault::LoginRejected : Fault::Unexpected, n.why);
        return leave();
      case Phase::Acting: {
        phase_ = Phase::Ready;
        look();
        if (tasks_.empty()) return;
        const Task t = std::move(tasks_.front());
        tasks_.erase(tasks_.begin());
        if (r == Result::Ok && t.then) t.then();
        return end(t, r, n.done, n.why);
      }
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
    robot_->quit();
    remember();
  }

  /** The machine as the robot shows it now, once nothing runs that changes it for a moment. */
  void look() {
    const Status& s = seen_.status;
    Machine m = machines.front();
    Cleaning& c = *m.cleaning;
    if (s.planning >= 0) c.schedule = s.planning == 1;   // while it drives it does not show it
    if (!s.nextRide.empty() || !s.busy) {
      c.nextRun = minutes(s.nextRide);
      const int64_t wait = until(s.clock, s.nextRide);   // its clock and ours need not agree
      c.nextRunAt = wait < 0 ? 0 : now + wait;
    }
    if (s.batteryMv >= 0) c.batteryVolt = s.batteryMv / 1000.0;
    c.activity = s.action.find_first_not_of("- ") == std::string::npos ? "" : s.action;   // dashes: nothing
    if (!s.language.empty()) c.language = s.language;
    c.route = s.driving ? s.route : "";
    c.finishRoute = s.stopQuestion;
    m.state = s.driving ? State::Working : s.stopQuestion ? State::Assistance : s.busy ? State::Unknown : State::Idle;
    report_.updated = now;
    news = true;
    if (machines.front().state == State::Unknown) machines = {std::move(m)};   // not known before: no event
    else put({std::move(m)});
  }

  /** For the next time: what it showed last, and what its routes are made of. */
  void remember() {
    const Cleaning& c = *machines.front().cleaning;
    Json runs = Json::object({}), all = Json::object({});
    for (const Route& r : c.routes) runs.set(r.id.c_str(), r.runs);
    for (const char* what : {"image", "owedPlanning", "owedAt"})
      if (!memory_[what].isNull()) all.set(what, memory_[what]);
    all.set("runs", runs);
    all.set("seen", Json::object({{"schedule", c.schedule ? Json(*c.schedule) : Json()}, {"nextRun", known(c.nextRun)}, {"nextRunAt", c.nextRunAt}, {"batteryVolt", c.batteryVolt}, {"at", report_.updated}}));
    memory_ = std::move(all);
    keep(memory_);
  }

  void end(const Task& t, Result r, const std::string& done, const std::string& why) {
    news = true;
    if (!t.from) {
      if (t.key) return;
      found.machines = machines;
      if (r == Result::Ok) Source::done();
      else if (r == Result::Cancelled) drop();
      else fail(r == Result::ConnectFailed ? Fault::Unreachable : Fault::Unexpected, sentences(why));
      return;
    }
    switch (r) {
      case Result::Ok: return t.from->done(done.c_str());
      case Result::Busy: return t.from->refuse(409, "busy", sentences(why));
      case Result::Cancelled: return t.from->refuse(409, "cancelled", sentences(why));
      case Result::ConnectFailed: return t.from->refuse(502, "unreachable", sentences(why));
      case Result::PinRejected: return t.from->refuse(502, "loginRejected", sentences(why));
      case Result::StartedNoAnswer: return t.from->refuse(502, "noConfirmation", sentences(why));
      default: return t.from->refuse(502, "unexpected", sentences(why));
    }
  }

  /** No connection, this time. */
  void missed(const std::string& why) {
    if (std::find(whys_.begin(), whys_.end(), why) == whys_.end()) whys_.push_back(why);
    if (++tries_ < kTries) return;
    std::string all;
    for (const std::string& w : whys_) all += (all.empty() ? "" : "; ") + w;
    giveUp(Fault::Unreachable, all);
  }

  void giveUp(Fault fault, const std::string& why) {
    report_.tried = true;
    report_.fault = fault;
    report_.message = sentences(why);
    const Result r = fault == Fault::Unreachable ? Result::ConnectFailed : fault == Fault::LoginRejected ? Result::PinRejected : Result::Unexpected;
    for (const Task& t : std::exchange(tasks_, {})) end(t, r, "", why);
    for (const Watcher& w : watchers_) w.from->refuse(502, agrigate::name(fault), report_.message);
    if (watchers_.empty() && watched()) panelFault_ = report_.message;   // for who asks next
    watchers_.clear();
    whys_.clear();
    tries_ = 0;
    askedAt_ = stoppedAt_ = 0;
    news = true;
  }

  void showRunning() {
    std::optional<Running> now;
    if (!tasks_.empty() && !tasks_.front().key) {
      const Task& t = tasks_.front();
      now.emplace();
      now->what = t.from ? t.from->what : "refresh";
      now->steps = t.steps;
      if (seen_.progress >= 0 && robot_ && phase_ == Phase::Greeting) now->progress = seen_.progress;
      now->cancellable = phase_ != Phase::Acting || !robot_ || (t.cancellable && seen_.cancellable);
    }
    std::optional<Running>& shown = machines.front().running;
    if ((now ? json(*now) : Json()).dump() == (shown ? json(*shown) : Json()).dump()) return;
    shown = std::move(now);
    news = true;
  }

  enum class Phase { Greeting, Ready, Acting, Leaving, Gone };   // of the connection
  struct Watcher {
    std::shared_ptr<Command> from;
    int64_t until;
  };

  std::unique_ptr<Connection> robot_;
  Phase phase_ = Phase::Gone;
  bool lost_ = false, leaving_ = false;
  bool touched_ = false;       // a key of the robot was pressed, by us, since it was connected
  std::vector<Task> tasks_;     // the first is under way once there is a connection
  Seen seen_;
  Report report_;
  Json memory_;
  int tries_ = 0;              // to connect, and what went wrong in them
  std::vector<std::string> whys_;
  std::vector<Watcher> watchers_;
  std::string panelFault_;
  int64_t askedAt_ = 0, stoppedAt_ = 0;   // for the panel; a route was stopped
  std::shared_ptr<Hold> hold_;
};

}  // namespace

extern const Driver discovery;
const Driver discovery = {"discovery", "Lely Discovery", {Machines}, "bluetooth", 0, "pin", false, make<Discovery>, bluetooth};

}  // namespace agrigate
