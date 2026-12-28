// A source: whatever knows something of the farm (a robot, a gate, the farm's management server, a
// program's file), as its driver sees it. A driver is one class in drivers/<name>/src on one of
//   HttpSource   a server that is asked                            (HttpSource.h)
//   LineSource   a device that tells by itself, on a line that stays open
//   FileSource   a file that a program on this computer keeps
// (a machine that is spoken to only when there is something to say, as a robot over Bluetooth, is a
// Source itself). It says what to ask or send and what the answers mean. When to read, again after
// which failure, opening a line again: that is decided here, once. The host carries the bytes
// (core/agrigate.h).
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Json.h"
#include "Model.h"
#include "Places.h"
#include "Moment.h"
#include "SourceLog.h"

namespace agrigate {

/** What a source may know. Presence: which animal is where. */
enum What { Machines, Animals, Presence, kWhats };
const char* name(What w);

/** Why a source has nothing to say; the API's error codes. */
enum class Fault { None, Unreachable, LoginRejected, Unexpected };
const char* name(Fault f);

/** How reading one of these goes. */
struct Report {
  bool tried = false;      // read once, or failed once
  int64_t updated = 0;     // the last time it went well; what was read then stays until the next
  Fault fault = Fault::None;
  std::string message;     // what is wrong, or what a read that went well had to leave out
};

struct Settings {
  std::string id;   // in the API: as the settings say, else the driver's, with a number when the farm has more of it; its machines' ids are made of it
  std::string address, user, password, name;
  std::string login;                 // what the source gave to keep in the password's place the last time (Source::keepLogin)
  std::map<std::string, std::string> farm;   // what the driver has to be told of the farm, if anything (Driver::farm)
  std::array<bool, kWhats> read{};   // of what the driver reads: what is wanted
  int64_t refreshMs = 300000;        // 0: only when it is asked for
  std::map<std::string, std::string> routes;   // what the farm calls a machine's routes, for those that were given no name there
  std::string memory;                // what the source gave to keep the last time (Source::keep), JSON
  Json stored;                       // and what it had read then (Source::store)
  std::string language;              // of what is said to people: "en" or "nl"
  size_t keepLog = 500;              // entries of its log
  bool device = false;               // the host is a small device: little memory, and an API that others ask
};

/** Something a consumer asks of one machine: what follows its id in the API's path. The source answers
 *  it now or later. */
struct Command {
  std::string machine;   // its id at its source
  std::string method, what;   // "POST", "routes/A/start"; "GET", "panel"
  Json body;             // of a POST that says more: {"name": "Feed alley"}; of a GET the period it is about (RunLog)
  std::string tag;       // of a GET: the answer that is known already (tagged()): another one, or
  int64_t waitMs = 0;    // the same after this long; of a POST: how long the consumer waits for it
  int status = 0;        // of the answer; 0: it is under way
  Json answer;
  void answered(int s, Json a) { status = s; answer = std::move(a); }
  /** [done]: what was done, in a word. */
  void done(const char* done) { answered(200, Json::object({{"done", done}})); }
  void refuse(int s, const char* error, const std::string& message) { answered(s, Json::object({{"error", error}, {"message", message}})); }
};

class Source;

struct Driver {
  const char* id;     // stored in settings: never change it
  const char* name;   // the make, the server software
  std::vector<What> reads;
  const char* over;      // how it is reached: "http", "bluetooth", "udp", "usbpcap" or "file"
  int port;              // for an address without one
  /** What lets Agrigate in: "none"; or as the password a "pin" or a "token" (which may be left out);
   *  or a "user" with a password; or "userOrKey": a password alone is a licence key or a token. */
  const char* login;
  /** What it is itself, one machine whose id is the source's; Unknown: something else, that may know several. */
  Kind machine = Kind::Unknown;
  bool setup = false;    // the server wants a user of Agrigate's own (Source::setup)
  std::unique_ptr<Source> (*make)(const Driver&, const Settings&) = nullptr;
  Json (*bluetooth)() = nullptr;   // how its machines are found and spoken to (core/agrigate.h, "bluetooth")
  const char* home = nullptr;      // a service on the internet: the one address there is of it, so that nobody has to give it
  std::vector<const char*> farm = {};   // what it may have to be told of the farm, when the service does not say so itself: the names in the settings' "farm"
  /** It knows the herd from elsewhere: an animal that another source knows too is that one's, and is completed from here. */
  bool completes = false;
};

/** Every driver in this build (Drivers.cpp). */
const std::vector<const Driver*>& drivers();

template <class T>
std::unique_ptr<Source> make(const Driver& driver, const Settings& settings) {
  return std::make_unique<T>(driver, settings);
}

class Source {
 public:
  /** [asked]: it is read again and again; false: it tells by itself. */
  Source(const Driver& driver, const Settings& settings, bool asked = true);
  virtual ~Source() = default;
  Source(const Source&) = delete;

  const Driver& driver;
  const Settings settings;

  // ---- what it knows
  std::vector<Machine> machines;
  std::vector<Animal> animals;
  Places places;
  SourceLog log;
  /** What is new of how it goes, into its log. */
  void look() { news = log.look(*this, now) || news; }
  bool reads(What w) const { return settings.read[w]; }
  virtual Report report(What w) const { return reports_[w]; }
  /** Whether it answers, or tells, now. */
  virtual bool online() const { return answers_; }
  /** It tells by itself which animal is where: that goes before what another source is asked for. */
  virtual bool tells() const { return false; }
  /** It was interrupted with its machine not as it was found: it connects again to put that right. */
  virtual bool owes() const { return false; }

  /** Everything it is asked for: again now, and a line that is not there is opened again. */
  virtual void refresh();
  /** Whether everything was read (or failed) since the start and the last refresh(). */
  virtual bool settled() const;
  /** Makes the server's own user for Agrigate, logged in as one who may (setup() below); setUp() is
   *  how that went, once it did. */
  void setUp(const std::string& user, const std::string& password);
  const std::optional<Report>& setUp() const { return setUp_; }
  /** Does what a consumer asks of one of its machines, one that [Machine::can] do something. */
  virtual void command(const std::shared_ptr<Command>& c) { c->refuse(400, "unsupported", "it can only be read"); }
  /** Another Agrigate: has sources of its own, or is a small device with a log (below). [c]: what is asked of those, as it is in the API there. */
  virtual void there(const std::shared_ptr<Command>& c) { c->refuse(404, "notFound", "it is no other Agrigate"); }
  /** It is such a device: GET /api/device there tells what became of it. */
  virtual bool device() const { return false; }

  // ---- the host's side (core/agrigate.h)
  /** The next task as JSON, "" when there is none now. */
  std::string next(int64_t now);
  /** [id]: the request's. */
  void answer(int64_t now, int id, int status, const std::string& body);
  void opened(int64_t now);
  void received(int64_t now, const std::string& data);
  void closed(int64_t now, const std::string& why);
  void stop();
  /** For a source with a thread of its own to call: it has something for the host or a consumer. Not
   *  from the host's calls above, nor while they may wait for that thread. */
  std::function<void()> wake = [] {};
  /** Something changed that a consumer may wait for (the farm tells them, and makes it false). */
  bool news = false;
  /** How many reads went well: what it knows may be something else after each. */
  size_t readings = 0;
  /** Its animals have their official numbers, at least some of them. */
  bool lifeNumbers = false;

 protected:
  /** The time, by the host's clock. */
  int64_t now = 0;
  /** Has the host keep [memory] for the next time (Settings::memory). */
  void keep(Json memory) { kept_ = std::move(memory); }
  /** Has the host keep [login], a secret, in the password's place for the next time (Settings::login); "": what there
   *  was, also the password, is of no use any more. */
  void keepLogin(std::string login) { login_ = std::move(login); }
  /** Has the host store what was read, to be there at once the next time (Settings::stored). */
  void store(Json read) { stored_ = std::move(read); }
  /** On a small device: has the host add [runs] to the log that it answers GET .../runs from. */
  void keepRuns(std::vector<Json> runs) { runs_.insert(runs_.end(), runs.begin(), runs.end()); }
  /** Something of what it reads that is good to know when it does not show what it should: for its log. */
  void note(const std::string& text) { log.note(now, text); news = true; }
  /** What it knows now of its machines, all of them; what changed is an event. */
  void put(std::vector<Machine> now);

  // ---- asking: a read is one or more questions, one at a time
  /** Starts reading [w]: it ends with done() or fail(), now or from an answer. */
  virtual void start(What) {}
  /** The next question of the read that runs, a task for the host; null when it has none. */
  virtual Json question() { return Json(); }
  virtual void answered(int /*status*/, const std::string& /*body*/) {}
  /** The read went well: what it found ([found]) takes the place of what was known. */
  void done(const std::string& leftOut = "");
  void fail(Fault fault, const std::string& why);
  bool reading() const { return job_ != nullptr; }
  /** What the read that runs found so far. */
  struct { std::vector<Machine> machines; std::vector<Animal> animals; } found;
  /** The read ends without a word: it was called off. */
  void drop();
  /** Reads [w] now, or as soon as the read that runs is done. */
  void again(What w);
  /** Reads [w] at [at] already, when it is read by itself and that is later. */
  void sooner(What w, int64_t at);
  /** It said by itself what a read of [w] would find: as good as one. */
  void told(What w);
  /** Asks something next to the read that runs: [request] as question() gives one. */
  void aside(Json request, std::function<void(int status, const std::string& body)> then);
  /** Writes to the source, once and only when it is asked for: see HttpSource. */
  virtual void startSetup(const std::string& /*user*/, const std::string& /*password*/) {}

  // ---- a line that stays open
  /** The line to have now, as the host opens it; null: none. */
  virtual Json line() { return Json(); }
  /** It is open: queue what starts the conversation. */
  virtual void connected() {}
  virtual void disconnected() {}
  /** A message from the source. */
  virtual void incoming(const std::string&) {}
  /** Often (several times a second): queue what has to be sent now. */
  virtual void tick() {}
  /** The end: queue the goodbye, if there is one. A source that takes its time to leave goes on until
   *  it [left]. */
  virtual void goodbye() {}
  virtual bool left() const { return true; }
  /** The line is not needed now: closed, until line() gives one again. */
  void hangUp();
  /** A line that carries nothing for this long is gone: opened again. 0: silence means nothing. */
  virtual int64_t silentMs() const { return 0; }
  void sendText(const std::string& text) { out_.push_back(Json::object({{"do", "send"}, {"text", text}})); }
  void sendBytes(const std::string& bytes);
  bool open() const { return open_; }
  int64_t openedAt() const { return openedAt_; }
  /** The source itself said something: for a driver to call, as a line may carry more than that. */
  void heard() { heard_ = now; }
  int64_t heardAt() const { return heard_; }
  const std::string& trouble() const { return trouble_; }

  /** A moment that was planned has come (also when the computer's clock was set back since). */
  bool due(int64_t at) const { return at != kNever && (now >= at || at - now > kDayMs); }

  /** After a failure: [first], then twice as long each time, at most [longest]. */
  struct Wait {
    int64_t first = 10000, longest = 300000, ms = first;
    int64_t next() { const int64_t w = ms; ms = std::min(ms * 2, longest); return w; }
    void reset() { ms = first; }
  };
  Wait rest_, lineWait_;   // a source that does not answer is left alone; a line that is gone is opened again

 private:
  static constexpr int64_t kNever = -1;
  struct Job {
    What what;            // kWhats: the setup
    int64_t every;
    int64_t at = 0;       // the next time
    bool settled = false;
    bool onceMore = false;   // asked for again while it ran
  };
  void run(Job& job);
  void finish(Report result);

  std::vector<Job> jobs_;
  Job setup_{kWhats, 0, 0, true};
  Job* job_ = nullptr;     // the read that runs
  bool answers_ = false;
  bool asked_ = false;     // its question is with the host
  int64_t restUntil_ = 0;
  Report reports_[kWhats];
  std::optional<Report> setUp_;
  std::string setupUser_, setupPassword_;

  std::vector<Json> asides_;   // asked next to the read, not yet with the host; then by their id:
  std::map<int, std::function<void(int, const std::string&)>> asideThen_;
  int asideId_ = 0;
  Json kept_, stored_;     // for the host to keep, not yet with it
  std::optional<std::string> login_;
  std::vector<Json> runs_;
  std::vector<Json> out_;   // to send, or to close
  bool opening_ = false, open_ = false, stopping_ = false;
  int64_t lineAt_ = 0, openedAt_ = 0, received_ = 0, heard_ = 0;
  std::string trouble_;    // why the line is not there
};

/** A device that tells by itself. What it tells is there as soon as it said it; it is online as long
 *  as it keeps telling. */
class LineSource : public Source {
 public:
  LineSource(const Driver& driver, const Settings& settings) : Source(driver, settings, false) {}
  Report report(What w) const override;
  /** It said something, or had its time to. */
  bool settled() const override { return heardAt() || !trouble().empty() || (open() && now - openedAt() > kSilentMs / 2); }
  bool online() const override { return heardAt() && now - heardAt() < kSilentMs; }
  bool tells() const override { return true; }

 protected:
  static constexpr int64_t kSilentMs = 10000;
};

/** A file that a program on this computer keeps ([file]: where on a drive), read whole. */
class FileSource : public Source {
 public:
  FileSource(const Driver& driver, const Settings& settings, const char* file) : Source(driver, atMostHourly(settings)), file_(file) {}

 protected:
  /** Its content: fill [found] and done(), or fail(). */
  virtual void read(const std::string& content) = 0;

 private:
  static Settings atMostHourly(Settings s);
  Json question() override;
  void answered(int status, const std::string& body) override;
  const char* const file_;
};

}  // namespace agrigate
