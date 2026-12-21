// The farm: what its sources know put together, and the API on it (api/openapi.yaml). Two sources
// that know the same machine give one machine, an animal that a machine reads carries her herd
// record, and what happens anywhere is one row of events. Safe to use from any thread.
#pragma once

#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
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
  void stop();

  // ---- the consumer's
  Answer call(const std::string& method, const std::string& target, const std::string& body);

 private:
  /** One machine, with what each source has of it: its state, the animal it has, or both. */
  struct Part {
    const Source* source;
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
  /** The one of [machines] that [key] names, by its id or name; null when there is none. */
  static const View* named(const std::vector<View>& machines, const std::string& key);
  const Animal* find(const Sighting& s) const;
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

  /** What answers here, and the tag of everything it has. */
  Json about();
  /** The things themselves, as they are now: what a GET without side effects gives. */
  Answer read(const std::string& what, const std::string& key) const;
  Answer events(int64_t after, int64_t waitMs, std::unique_lock<std::mutex>& lock);
  Answer setUp(Source& s, const Json& body, std::unique_lock<std::mutex>& lock);
  /** [what] of a machine: a command, or (GET) something it shows only while it is asked for. [waitMs] -1:
   *  as long as it takes. */
  Answer command(const std::string& machine, const std::string& method, const std::string& what, const std::string& tag, int64_t waitMs,
                 std::unique_lock<std::mutex>& lock);
  /** Waits until [done], at most [waitMs]; false when it took longer or the farm stops. */
  bool wait(std::unique_lock<std::mutex>& lock, int64_t waitMs, const std::function<bool()>& done);

  std::string name_, version_;
  std::string herdKey_;   // what the herd's tag was made of
  Json herdTag_;
  std::mutex mu_;
  std::condition_variable news_;   // for who waits: a host for a task, a consumer for an event
  std::vector<std::unique_ptr<Source>> sources_;   // after what a source with a thread of its own wakes
  std::deque<Told> events_;
  int64_t seq_ = 0, now_ = 0;
  bool stopping_ = false;
};

}  // namespace agrigate
