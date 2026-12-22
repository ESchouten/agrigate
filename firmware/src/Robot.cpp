#include "Robot.h"

#include <Arduino.h>
#include <esp_pthread.h>
#include <sys/time.h>

#include <atomic>
#include <cstring>
#include <mutex>

#include "BtLink.h"
#include "Config.h"
#include "Json.h"
#include "Log.h"
#include "WifiLink.h"

using agrigate::Json;

namespace agrigate {
extern const Driver discovery;
/** The drivers of this device: only the one of its robot. */
const std::vector<const Driver*>& drivers() {
  static const std::vector<const Driver*> all = {&discovery};
  return all;
}
}  // namespace agrigate

extern const char* const kVersion;   // main.cpp

namespace robot {

std::function<void()> beat = [] {};

static std::mutex mutex;
static std::shared_ptr<agrigate::Farm> farm;   // null while it is off
static std::atomic<bool> running{false};
static std::atomic<bool> line{false};    // there is a connection, or one is being made

static int64_t clockMs() {
  timeval t;
  gettimeofday(&t, nullptr);
  return t.tv_sec * 1000LL + t.tv_usec / 1000;
}

static std::shared_ptr<agrigate::Farm> now() {
  std::lock_guard<std::mutex> lock(mutex);
  return farm;
}

// ---- what the core gives to keep: all of it in memory that a crash or restart does not wipe, as it
// holds what the robot is owed; what stays true for months in the flash too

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
static std::atomic<bool> owed{false};

static void keep(const Json& memory) {
  kept.set(memory.dump());
  owed = !memory["owedPlanning"].isNull();
  Json lasting = Json::object({});
  for (const char* what : {"image", "runs"})
    if (!memory[what].isNull()) lasting.set(what, memory[what]);
  configure([memory = lasting.dump()](Config& c) { c.memory = memory; });
}

// ---- carrying its bytes, as every host of the core does

static std::string unhex(const std::string& hex) {
  std::string bytes;
  for (size_t i = 0; i + 1 < hex.size(); i += 2) bytes += (char)strtol(hex.substr(i, 2).c_str(), nullptr, 16);
  return bytes;
}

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
  static size_t steps = 0;
  farm->look(0, [](const agrigate::Source& s) {
    const auto& running = s.machines.front().running;
    if ((running ? running->what : "") != what) {
      what = running ? running->what : "";
      steps = 0;
      if (running) say("robot: %s", what.c_str());
    }
    for (; running && steps < running->steps.size(); steps++) say("robot:   %s", running->steps[steps].c_str());
  });
}

static void carry(void*) {
  esp_pthread_cfg_t cfg = esp_pthread_get_default_config();   // for the thread of the robot's own logic, that the driver starts from here
  cfg.stack_size = 5120;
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
      bt::write(unhex(task["hex"].str()));
    } else if (what == "close") {
      if (line) bt::close();
      line = false;
    } else if (what == "keep") {
      keep(task["memory"]);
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
  const std::string memory = kept.get().empty() ? c.memory : kept.get();
  owed = !Json::parse(memory)["owedPlanning"].isNull();
  Json source = Json::object({{"driver", agrigate::discovery.id}, {"id", id()}, {"name", c.name}, {"password", c.pin}, {"memory", Json::parse(memory)},
                              {"refreshSeconds", c.pin.empty() ? 0 : 900}});
  Json sources = Json::array();
  sources.add(std::move(source));
  std::string error;
  std::shared_ptr<agrigate::Farm> opened =
      agrigate::Farm::open(Json::object({{"name", network::name()}, {"version", kVersion}, {"language", c.language}, {"keepEvents", 10}, {"sources", sources}}).dump(), error);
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

Json bluetooth() { return agrigate::discovery.bluetooth(); }

// ---- asking

static Did last;   // with the lock

void ask(const std::string& method, const std::string& target, const std::string& body, std::function<void(const agrigate::Answer&)> then) {
  const auto it = now();
  if (!it) return then({503, Json::object({{"error", "closed"}, {"message", "The buttons are busy with their settings or an update."}})});
  if (method == "GET" || target.find("/panel/") != std::string::npos) return it->ask(method, target, body, std::move(then));
  it->ask(method, target, body, [target, t0 = millis(), then = std::move(then)](const agrigate::Answer& a) {
    if (a.status == 202) return then(a);   // whoever asked did not want to wait for it
    say("%s: %d %s", target.c_str(), a.status, (a.status < 300 ? a.body["done"] : a.body["message"]).str().c_str());
    const size_t machine = target.find('/', strlen("/api/machines/"));   // what follows its id
    {
      std::lock_guard<std::mutex> lock(mutex);
      last = {last.count + 1, machine == std::string::npos ? "" : target.substr(machine + 1), millis() - t0, a};
    }
    then(a);
  });
}

Did did() {
  std::lock_guard<std::mutex> lock(mutex);
  return last;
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
  const int64_t at = machine.cleaning ? machine.cleaning->nextRunAt : 0, wait = at - clockMs();
  return !at || age() < 0 || wait < 0 ? -1 : (int)(wait / 60000);
}

bool owes() { return owed; }
bool connected() { return line; }

}  // namespace robot
