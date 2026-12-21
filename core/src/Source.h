// A source: whatever knows something of the farm (a robot, a gate, the farm's management server, a
// program's file), as its driver sees it. A driver is one class in drivers/<name>/src on one of
//   HttpSource   a server that is asked                            (HttpSource.h)
//   LineSource   a device that tells by itself, on a line that stays open
//   FileSource   a file that a program on this computer keeps
// It says what to ask or send and what the answers mean. When to read, again after which failure,
// opening a line again: that is decided here, once. The host carries the bytes (core/agrigate.h).
#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Json.h"
#include "Model.h"
#include "Places.h"
#include "Moment.h"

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
  std::string id;   // in the API: the driver's, with a number when the farm has more of it
  std::string address, user, password, name;
  std::array<bool, kWhats> read{};   // of what the driver reads: what is wanted
  int64_t refreshMs = 300000;
};

class Source;

struct Driver {
  const char* id;     // stored in settings: never change it
  const char* name;   // the make, the server software
  std::vector<What> reads;
  const char* over;      // how it is reached: "http", "udp", "usbpcap" or "file"
  int port = 0;          // for an address without one
  bool setup = false;    // the server wants a user of Agrigate's own (Source::setup)
  std::unique_ptr<Source> (*make)(const Driver&, const Settings&) = nullptr;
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
  bool reads(What w) const { return settings.read[w]; }
  virtual Report report(What w) const { return reports_[w]; }
  /** Whether it answers, or tells, now. */
  virtual bool online() const { return answers_; }
  /** It tells by itself which animal is where: that goes before what another source is asked for. */
  virtual bool tells() const { return false; }
  /** It is one machine itself, not a server that knows several. */
  virtual bool isMachine() const { return false; }

  /** Everything it is asked for: again now, and a line that is not there is opened again. */
  void refresh();
  /** Whether everything was read (or failed) since the start and the last refresh(). */
  virtual bool settled() const;
  /** Makes the server's own user for Agrigate, logged in as one who may (setup() below); setUp() is
   *  how that went, once it did. */
  void setUp(const std::string& user, const std::string& password);
  const std::optional<Report>& setUp() const { return setUp_; }

  // ---- the host's side (core/agrigate.h)
  /** The next task as JSON, "" when there is none now. */
  std::string next(int64_t now);
  void answer(int64_t now, int status, const std::string& body);
  void opened(int64_t now);
  void received(int64_t now, const std::string& data);
  void closed(int64_t now, const std::string& why);
  void stop();

 protected:
  /** The time, by the host's clock. */
  int64_t now = 0;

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
  /** Reads [w] now, or as soon as the read that runs is done. */
  void again(What w);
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
  /** Queue the goodbye, if there is one. */
  virtual void goodbye() {}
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
  bool due(int64_t at) const { return now >= at || at - now > kDayMs; }

 private:
  struct Job {
    What what;            // kWhats: the setup
    int64_t every;
    int64_t at = 0;       // the next time
    bool settled = false;
    bool onceMore = false;   // asked for again while it ran
  };
  /** After a failure: 10 s, then twice as long each time, at most 5 minutes. */
  struct Wait {
    int64_t ms = kFirst;
    int64_t next() { const int64_t w = ms; ms = ms * 2 < kLongest ? ms * 2 : kLongest; return w; }
    void reset() { ms = kFirst; }
    static constexpr int64_t kFirst = 10000, kLongest = 300000;
  };
  void run(Job& job);
  void finish(Report result);
  void compare(const std::vector<Machine>& before);

  std::vector<Job> jobs_;
  Job setup_{kWhats, 0, 0, true};
  Job* job_ = nullptr;     // the read that runs
  bool answers_ = false;
  bool asked_ = false;     // its question is with the host
  int64_t restUntil_ = 0;  // a source that does not answer is left alone until then
  Wait rest_;
  Report reports_[kWhats];
  std::optional<Report> setUp_;
  std::string setupUser_, setupPassword_;

  std::deque<Json> out_;   // to send, or to close
  bool opening_ = false, open_ = false, stopping_ = false;
  int64_t lineAt_ = 0, openedAt_ = 0, received_ = 0, heard_ = 0;
  Wait lineWait_;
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
