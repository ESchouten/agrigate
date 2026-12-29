// The farm: what its sources know put together, and the API on it (api/openapi.yaml). A machine that
// two sources know, as the settings say, is one machine, an animal that a machine reads carries her herd
// record, and what happens anywhere is one row of events. Safe to use from any thread.
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "Json.h"
#include "Source.h"

namespace agrigate {

struct Answer {
  int status = 200;
  Json body;
};

class Farm {
 public:
  /** The farm that [settings] describe (core/agrigate.h); null, and why in [error], when they are not right. */
  static std::unique_ptr<Farm> open(const std::string& settings, std::string& error);

  // ---- the host's side
  std::string next(int source, int64_t now, int waitMs);
  /** Hands a source what came in from the host. */
  void with(int source, const std::function<void(Source&)>& what);
  /** For a host that shows what a source knows in its own way. */
  void look(int source, const std::function<void(const Source&)>& at);
  void stop();
  /** Bumps whenever any source or command updates (lock-free, for lightweight UI polling). */
  uint32_t revision() const { return rev_.load(std::memory_order_relaxed); }

  // ---- the consumer's
  /** Takes as long as "wait" in [target] says, or a command needs. */
  Answer call(const std::string& method, const std::string& target, const std::string& body);
  /** The same for who cannot wait here: [then] gets the answer, now, or later on a host's thread (in next()). */
  void ask(const std::string& method, const std::string& target, const std::string& body, std::function<void(const Answer&)> then);
  ~Farm();
  /** What a request says after its "?": {"wait": "30"} */
  static std::map<std::string, std::string> query(const std::string& target);

 private:
  /** One machine, with what each source has of it: its state, the animal it has, or both. */
  struct Part {
    Source* source;
    const Machine* machine;
    const Place* place;
    const std::string& id() const { return machine ? machine->id : place->id; }
    /** Whose word goes first on which animal is here: a machine that tells it itself, then a server that answers. */
    int standing() const { return !place ? -1 : !source->online() ? 0 : source->tells() ? 2 : 1; }
  };
  struct View {
    std::string id, name;
    Kind kind;
    std::vector<Part> parts;
    /** The part that says which animal is here; null when none does. */
    const Part* place() const;
    Json json() const { return Json::object({{"id", id}, {"name", name}, {"kind", agrigate::name(kind)}}); }
  };

  /** An event as it is kept; its animal gets her herd record when it is asked for. */
  struct Told {
    int64_t seq;
    Happening what;
    Json machine;
  };

  std::vector<View> view() const;
  /** The one of [machines] that [key] names, by its id or a name that no other has; null when there is none. */
  static const View* named(const std::vector<View>& machines, const std::string& key);
  struct Known {
    const Source* source = nullptr;
    const Animal* animal = nullptr;
  };
  Known find(const Sighting& s) const;
  /** The herd: every animal once, by the source that knows her best. */
  std::vector<Known> herd() const;
  /** [a] with what the sources that complete a herd know more of her. */
  Animal whole(const Known& k) const;
  static bool same(const Known& k, const Animal& more);
  Json seen(const Sighting& s) const;
  Json machineJson(const View& v) const;
  Json eventJson(const Told& e) const;
  /** Where each animal is: at the machine that read her last, as long as it read no other since. */
  std::map<const Animal*, const View*> whereabouts(const std::vector<View>& machines) const;
  static Json sourceJson(const Source& s);
  Json sourcesJson() const;
  bool settled() const;
  Source* source(const std::string& id) const;
  /** What a source told becomes the farm's events. */
  void collect(Source& source);

  /** A request, whose answer may have to wait for something. */
  struct Question {
    /** Its answer, none as long as there is something to wait for; [late]: as it is now, whatever that is. */
    std::function<std::optional<Answer>(bool late)> answer;
    std::chrono::steady_clock::time_point until;
  };
  Question question(const std::string& method, const std::string& target, const std::string& body);
  static Question at(Answer now) { return {[now](bool) { return now; }, {}}; }
  std::optional<Answer> answer(const Question& q) const { return q.answer(stopping_ || std::chrono::steady_clock::now() >= q.until); }
  /** What [look] gives, once that says something else than [tag]. */
  static Question changed(int64_t waitMs, const std::string& tag, std::function<Answer()> look);
  /** The tag of everything it has. */
  Json tags();
  /** What answers here, with those: they are made before it, as a microcontroller has no stack for both at once. */
  Json about(Json tags) const;
  /** The things themselves, as they are now: what a GET without side effects gives. */
  Answer read(const std::string& what, const std::string& key) const;
  Answer events(int64_t after) const;
  Answer log(const Source& s, int64_t after) const;
  Question setUp(Source& s, const Json& body);
  /** [what] of a machine: a command, or (GET) something it shows only while it is asked for. [waitMs] -1:
   *  as long as it takes. */
  Question command(const std::string& machine, const std::string& method, const std::string& what, const Json& body, const std::string& tag, int64_t waitMs);
  Question shown(const std::shared_ptr<Command>& c) const;
  /** Something changed that a question may wait for. */
  void tell();

  std::string name_, version_;
  bool device_ = false;   // a small one, with a log of its own at /api/device
  std::map<std::string, std::string> same_;   // machines that another source knows too, by the id they would have: the one they have
  std::string herdKey_;   // what the herd's tag was made of
  Json herdTag_;
  uint32_t tagsRev_ = ~0u;
  std::string tagsKey_;
  Json machinesTag_, sourcesTag_;
  std::atomic<uint32_t> rev_{0};
  std::mutex mu_;
  std::condition_variable news_;   // for who waits: a host for a task, a consumer for an answer
  std::vector<std::pair<Question, std::function<void(const Answer&)>>> asked_;   // of ask(), without an answer yet
  bool told_ = false;              // and those were not looked at since
  std::vector<std::unique_ptr<Source>> sources_;   // after what a source with a thread of its own wakes
  std::list<Told> events_;
  size_t keep_ = 1000;   // events, the last ones
  int64_t seq_ = 0, now_ = 0;
  bool stopping_ = false;
};

}  // namespace agrigate
