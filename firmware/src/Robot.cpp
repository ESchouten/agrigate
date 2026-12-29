#include "Robot.h"

#include <Arduino.h>
#include <esp_pthread.h>

#include <atomic>
#include <cstring>
#include <mutex>
#include <utility>

#include "BtLink.h"
#include "Bytes.h"
#include "Config.h"
#include "Json.h"
#include "Log.h"
#include "Moment.h"
#include "Runs.h"
#include "Texts.h"
#include "WifiLink.h"

using agrigate::Json;
using agrigate::clockMs;

namespace agrigate {
extern const Driver discovery;
/** The drivers of this device: only the one of its robot. */
const std::vector<const Driver*>& drivers() {
  static const std::vector<const Driver*> all = {&discovery};
  return all;
}
}  // namespace agrigate

namespace robot {

std::function<void()> beat = [] {};

const agrigate::Driver& kind() { return agrigate::discovery; }
bool hasPin() { return kind().login == std::string("pin"); }

static std::mutex mutex;
static std::shared_ptr<agrigate::Farm> farm;   // null while it is off
static std::atomic<bool> running{false};
static std::atomic<bool> line{false};    // there is a connection, or one is being made

static std::shared_ptr<agrigate::Farm> now() {
  std::lock_guard<std::mutex> lock(mutex);
  return farm;
}

// ---- what the core gives to keep: all of it in memory that a crash or restart does not wipe, as it
// holds what the robot is owed; what is lasting in the flash too, that wears when it is written often

struct Kept {
  static constexpr uint32_t kMagic = 0x4b455054;
  uint32_t magic, size, sum;
  char text[1000];

  static uint32_t sumOf(const char* s, size_t n) {   // FNV-1a
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) h = (h ^ (uint8_t)s[i]) * 16777619u;
    return h;
  }
  void set(const std::string& s) {
    magic = 0;
    if (s.size() > sizeof text) return;
    memcpy(text, s.data(), s.size());
    size = s.size();
    sum = sumOf(text, size);
    magic = kMagic;
  }
  std::string get() const { return magic == kMagic && size <= sizeof text && sum == sumOf(text, size) ? std::string(text, size) : ""; }
};
RTC_NOINIT_ATTR static Kept kept;

static void keep(const Json& memory) {
  kept.set(memory.dump());
  configure([&memory](Config& c) { c.memory = memory["lasting"].dump(); });
}

static Json before() {
  const std::string all = kept.get();
  return all.empty() ? Json::object({{"lasting", Json::parse(config().memory)}}) : Json::parse(all);
}

// ---- carrying its bytes, as every host of the core does

static bool open(const Json& line) {
  const Config before = config();
  BtRobot robot{before.address, before.name, 0, before.classic};
  std::string why;
  if (!bt::open(line, robot, why)) {
    say("robot: %s", why.c_str());
    farm->with(0, [&](agrigate::Source& s) { s.closed(clockMs(), why); });
    return false;
  }
  configure([&robot](Config& c) {   // the one it is from now on
    c.address = robot.address;
    c.name = robot.name;
    c.classic = robot.classic;
  });
  farm->with(0, [](agrigate::Source& s) { s.opened(clockMs()); });
  sayMemory("connected");
  return true;
}

/** What it does, into the log as it goes. */
static void log() {
  static std::string what;
  static size_t done = 0;
  static int64_t ended = 0;
  farm->look(0, [](const agrigate::Source& s) {
    const agrigate::Machine& m = s.machines.front();
    if ((m.running ? m.running->what : "") != what) {
      what = m.running ? m.running->what : "";
      done = 0;
      if (m.running) say("robot: %s", what.c_str());
    }
    for (; m.running && done < m.running->done; done++) say("robot:   %s", m.running->steps[done].c_str());
    if (m.lastCommand && std::exchange(ended, m.lastCommand->at) != m.lastCommand->at)
      say("robot: %s: %s", m.lastCommand->what.c_str(), (m.lastCommand->error.empty() ? m.lastCommand->done : m.lastCommand->message).c_str());
  });
}

static void carry(void*) {
  esp_pthread_cfg_t cfg = esp_pthread_get_default_config();   // for the thread of the robot's own logic, that the driver starts from here
  cfg.stack_size = 5120;   // a route start takes 2.9 KB, reading the steps of one about 4
  cfg.prio = 2;
  cfg.pin_to_core = 1;   // with this task, away from the drawing
  cfg.thread_name = "robot logic";
  esp_pthread_set_cfg(&cfg);
  for (;;) {
    beat();
    const std::string text = farm->next(0, clockMs(), line ? 10 : 100);
    if (line) {
      const std::string data = bt::read();
      const bool there = bt::up();
      if (!data.empty()) farm->with(0, [&](agrigate::Source& s) { s.received(clockMs(), data); });
      if (!there) {
        line = false;
        bt::close();
        say("robot: the connection is gone");
        farm->with(0, [](agrigate::Source& s) { s.closed(clockMs(), "the connection is gone"); });
      }
    }
    log();
    if (text.empty()) continue;
    const Json task = Json::parse(text);
    const std::string& what = task["do"].str();
    if (what == "open") {
      line = true;
      line = open(task["line"]);
    } else if (what == "send" && line) {
      bt::write(agrigate::unhex(task["hex"].str()).value_or(""));
    } else if (what == "close") {
      if (line) bt::close();
      line = false;
    } else if (what == "keep") {
      keep(task["memory"]);
    } else if (what == "run") {
      runs::add(task["run"]);
    } else if (what == "end") {
      break;
    }
  }
  running = false;
  vTaskDelete(nullptr);
}

// ---- on and off

static std::string id() { return "robot-" + network::name().substr(network::name().size() - 4); }

void on() {
  const Config c = config();
  Json source = Json::object({{"driver", kind().id}, {"id", id()}, {"name", c.name}, {"password", c.pin}, {"memory", before()},
                              {"refreshSeconds", hasPin() && c.pin.empty() ? 0 : 900}});
  Json sources = Json::array();
  sources.add(std::move(source));
  std::string error;
  std::shared_ptr<agrigate::Farm> opened =
      agrigate::Farm::open(Json::object({{"name", network::name()}, {"version", kVersion}, {"device", true}, {"language", c.dutch() ? "nl" : "en"}, {"keepEvents", 10}, {"keepLog", 0}, {"sources", sources}}).dump(), error);
  if (!opened) return say("robot: %s", error.c_str());
  {
    std::lock_guard<std::mutex> lock(mutex);
    farm = opened;
  }
  running = true;
  xTaskCreatePinnedToCore(carry, "robot", 6144, nullptr, 2, nullptr, 1);
}

void off() {
  const auto it = now();
  if (!it) return;
  it->stop();
  while (running) delay(10);
  std::lock_guard<std::mutex> lock(mutex);
  farm = nullptr;
}

void speak() {
  const bool dutch = config().dutch();
  if (std::exchange(tx::dutch, dutch) == dutch) return;
  off();
  on();
}

// ---- asking

void ask(const std::string& method, const std::string& target, const std::string& body, std::function<void(const agrigate::Answer&)> then) {
  const auto it = now();
  if (!it) return then({503, Json::object({{"error", "closed"}, {"message", "The buttons are busy with their settings or an update."}})});
  it->ask(method, target, body, std::move(then));
}

std::string path(const std::string& what) { return "/api/machines/" + id() + "/" + what; }

Seen seen() {
  Seen s;
  if (const auto it = now()) it->look(0, [&s](const agrigate::Source& source) {
    s.machine = source.machines.front();
    s.report = source.report(agrigate::Machines);
  });
  return s;
}

int64_t Seen::age() const {
  const int64_t age = clockMs() - report.updated;
  return !report.updated || age < 0 || age > 30 * agrigate::kDayMs ? -1 : age;   // the clock was set since: it is read again soon
}

int Seen::wait() const {
  const int64_t at = machine.driving ? machine.driving->nextRunAt : 0, wait = at - clockMs();
  return !at || age() < 0 || wait < 0 ? -1 : (int)(wait / 60000);
}

bool owes() {
  bool owes = false;
  if (const auto it = now()) it->look(0, [&owes](const agrigate::Source& source) { owes = source.owes(); });
  return owes;
}
bool connected() { return line; }

uint32_t revision() {
  const auto it = now();
  return it ? it->revision() : 0;
}

}  // namespace robot
