#include "Source.h"

#include <algorithm>
#include <utility>

#include "Bytes.h"

namespace agrigate {
namespace {

constexpr int64_t kPresenceMs = 5000;    // which animal is where is about now
constexpr int64_t kHourMs = 3600000;     // a file is read whole, on Windows from a snapshot of its drive
constexpr int64_t kSoonMs = 60000;       // a read that did not go well while the source answers: again after this

}  // namespace

const char* name(What w) {
  static const char* const words[] = {"machines", "animals", "presence"};
  return w < kWhats ? words[w] : "setup";
}

const char* name(Fault f) {
  static const char* const words[] = {"", "unreachable", "loginRejected", "unexpected"};
  return words[(int)f];
}

Source::Source(const Driver& d, const Settings& s, bool asked) : driver(d), settings(s), log(s.keepLog) {
  if (!asked) return;
  // which animal is where first: it is about now, and the shortest
  for (What w : {Presence, Machines, Animals}) {
    if (!s.read[w]) continue;
    const bool never = !s.refreshMs;   // not by itself
    jobs_.push_back({w, w == Presence ? std::min(kPresenceMs, s.refreshMs) : s.refreshMs, never ? kNever : 0, never});
  }
}

// ---- reading

void Source::refresh() {
  restUntil_ = lineAt_ = 0;
  for (Job& j : jobs_) {
    j.settled = false;
    again(j.what);
  }
}

bool Source::settled() const {
  return std::all_of(jobs_.begin(), jobs_.end(), [](const Job& j) { return j.settled; });
}

void Source::again(What w) {
  for (Job& j : jobs_) {
    if (j.what != w) continue;
    j.at = 0;
    j.onceMore = &j == job_;
  }
}

void Source::sooner(What w, int64_t at) {
  for (Job& j : jobs_) {
    if (j.what != w || !j.every || j.at <= at) continue;
    j.at = at;
    restUntil_ = std::min(restUntil_, at);
  }
}

void Source::told(What w) {
  reports_[w].updated = now;
  for (Job& j : jobs_)
    if (j.what == w && j.every) j.at = now + j.every;
}

void Source::setUp(const std::string& user, const std::string& password) {
  setupUser_ = user;
  setupPassword_ = password;
  setUp_.reset();
  setup_.settled = false;
}

void Source::run(Job& job) {
  job_ = &job;
  found = {};
  if (&job == &setup_) startSetup(setupUser_, setupPassword_);
  else start(job.what);
}

void Source::done(const std::string& leftOut) {
  Report r;
  r.updated = now;
  r.message = leftOut;
  finish(std::move(r));
}

void Source::fail(Fault fault, const std::string& why) {
  Report r;
  r.fault = fault;
  r.message = why;
  finish(std::move(r));
}

void Source::drop() {
  if (!job_) return;
  news = job_->settled = true;
  job_->at = job_->every ? now + job_->every : kNever;
  job_ = nullptr;
}

void Source::finish(Report result) {
  if (!job_) return;
  Job& job = *job_;
  job_ = nullptr;
  result.tried = true;
  news = true;
  if (&job == &setup_) {
    job.settled = true;
    setUp_ = std::move(result);
    return;
  }
  const bool there = result.fault == Fault::None || result.fault == Fault::Unexpected;   // it answers, and lets Agrigate in
  answers_ = there;
  job.settled = !(there && job.onceMore);
  if (!there) {   // nothing else is tried either, until then
    restUntil_ = now + rest_.next();
    job.at = job.every ? restUntil_ : kNever;
  } else {
    rest_.reset();
    job.at = job.onceMore ? 0 : !job.every ? kNever : now + (result.fault == Fault::None ? job.every : std::min(job.every, kSoonMs));
  }
  job.onceMore = false;
  Report& report = reports_[job.what];
  if (result.fault != Fault::None) result.updated = report.updated;
  report = result;
  for (Job& other : jobs_) {   // the others: the same trouble, or not any more
    Report& r = reports_[other.what];
    if (&other == &job) continue;
    if (!there) {
      r.tried = other.settled = true;
      r.fault = result.fault;
      r.message = result.message;
    } else if (r.fault == Fault::Unreachable || r.fault == Fault::LoginRejected) {
      r.fault = Fault::None;
      r.message.clear();
    }
  }
  if (result.fault != Fault::None) return;
  readings++;
  if (job.what == Machines) {
    put(std::move(found.machines));
  } else if (job.what == Animals) {
    animals = std::move(found.animals);
    for (Animal& a : animals) a.settle();
    lifeNumbers = std::any_of(animals.begin(), animals.end(), [](const Animal& a) { return !a.lifeNumber.empty(); });
  }
}

/** A machine seen for the first time is only noted. */
void Source::put(std::vector<Machine> all) {
  const std::vector<Machine> before = std::exchange(machines, std::move(all));
  for (const Machine& m : machines) {
    const auto old = std::find_if(before.begin(), before.end(), [&m](const Machine& b) { return b.id == m.id; });
    if (old == before.end()) continue;
    if (m.state != old->state) places.told.push_back({Event::StateChanged, now, m.id, {}, m.state});
    for (const Alarm& a : m.alarms)
      if (std::none_of(old->alarms.begin(), old->alarms.end(), [&a](const Alarm& b) { return b.code == a.code && b.time == a.time; }))
        places.told.push_back({Event::AlarmRaised, now, m.id, {}, m.state, a});
  }
}

// ---- the host

std::string Source::next(int64_t at) {
  now = at;
  if (!stopping_ || !left()) tick();
  if (!stopping_) look();
  if (login_) return Json::object({{"do", "login"}, {"login", *std::exchange(login_, std::nullopt)}}).dump();
  if (!stored_.isNull()) return Json::object({{"do", "store"}, {"stored", std::exchange(stored_, Json())}}).dump();
  if (!kept_.isNull()) return Json::object({{"do", "keep"}, {"memory", std::exchange(kept_, Json())}}).dump();
  if (!runs_.empty()) {
    const std::string task = Json::object({{"do", "run"}, {"run", std::move(runs_.front())}}).dump();
    runs_.erase(runs_.begin());
    return task;
  }
  if (!out_.empty()) {
    const std::string task = out_.front().dump();
    out_.erase(out_.begin());
    return task;
  }
  if (stopping_) {
    if (!left()) return "";
    if (!open_ && !opening_) return "{\"do\":\"end\"}";
    open_ = opening_ = false;
    return "{\"do\":\"close\"}";
  }
  if (!asides_.empty()) {
    const std::string task = asides_.front().dump();
    asides_.erase(asides_.begin());
    return task;
  }
  if (open_ && silentMs() && now - std::max(received_, openedAt_) > silentMs()) {
    closed(now, "silent");
    return "{\"do\":\"close\"}";
  }
  if (!open_ && !opening_ && due(lineAt_)) {
    const Json l = line();
    if (!l.isNull()) {
      opening_ = true;
      return Json::object({{"do", "open"}, {"line", l}}).dump();
    }
  }
  if (asked_) return "";
  if (!job_ && !setup_.settled) run(setup_);
  while (!job_ && due(restUntil_)) {
    const auto j = std::find_if(jobs_.begin(), jobs_.end(), [this](const Job& j) { return due(j.at); });
    if (j == jobs_.end()) break;
    run(*j);
  }
  if (!job_) return "";
  const Json q = question();
  asked_ = !q.isNull();
  return asked_ ? q.dump() : "";
}

void Source::aside(Json request, std::function<void(int, const std::string&)> then) {
  request.set("id", ++asideId_);
  asides_.push_back(std::move(request));
  asideThen_[asideId_] = std::move(then);
}

void Source::answer(int64_t at, int id, int status, const std::string& body) {
  now = at;
  if (id) {
    const auto it = asideThen_.find(id);
    if (it == asideThen_.end()) return;
    const auto then = std::move(it->second);
    asideThen_.erase(it);
    return then(status, body);
  }
  if (!asked_) return;
  asked_ = false;
  if (job_) answered(status, body);
}

void Source::opened(int64_t at) {
  now = at;
  if (!std::exchange(opening_, false) || stopping_) return;   // not wanted any more
  open_ = true;
  openedAt_ = now;
  connected();
}

void Source::received(int64_t at, const std::string& data) {
  now = received_ = at;
  trouble_.clear();
  lineWait_.reset();
  incoming(data);
}

void Source::closed(int64_t at, const std::string& why) {
  now = at;
  trouble_ = why;
  if (!open_ && !opening_) return;
  opening_ = open_ = false;
  lineAt_ = now + lineWait_.next();
  out_.clear();
  disconnected();
}

void Source::stop() {
  if (stopping_) return;
  stopping_ = true;
  out_.clear();
  if (open_) goodbye();
}

void Source::hangUp() {
  if (open_ || opening_) out_.push_back(Json::object({{"do", "close"}}));
  open_ = opening_ = false;
  lineAt_ = 0;
}

void Source::sendBytes(const std::string& bytes) {
  out_.push_back(Json::object({{"do", "send"}, {"hex", hex(bytes)}}));
}

// ---- a device that tells by itself

Report LineSource::report(What) const {
  Report r;
  r.tried = true;
  r.updated = heardAt();
  if (online()) return r;
  r.fault = Fault::Unreachable;
  r.message = "no message from " + (settings.address.empty() ? std::string(driver.name) : settings.address) + (trouble().empty() ? "" : ": " + trouble());
  return r;
}

// ---- a file

Settings FileSource::atMostHourly(Settings s) {
  s.refreshMs = std::max(s.refreshMs, kHourMs);
  return s;
}

Json FileSource::question() { return Json::object({{"do", "file"}, {"address", settings.address}, {"file", file_}}); }

void FileSource::answered(int status, const std::string& body) {
  if (status) read(body);
  else fail(Fault::Unreachable, body);
}

}  // namespace agrigate
