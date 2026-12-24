// What became of a source, for who wants to know why something shows or does not: when it answered and
// when not, what was read of it, every animal it told of, what of it was passed over. Only what is new: the
// same trouble again is no news. The API gives it at /api/sources/{source}/log.
#pragma once

#include <cstdint>
#include <list>
#include <map>
#include <optional>
#include <string>

#include "Places.h"

namespace agrigate {

class Source;

class SourceLog {
 public:
  struct Entry {
    int64_t seq, time;
    const char* kind;          // the API's word; an event has its own
    const char* what = "";     // of a read: "animals"
    std::optional<double> count = {};   // and how many
    const char* error = "";    // the API's word
    std::string message = {};
    std::optional<Happening> event = {};
  };

  /** [keep]: so many entries; 0: none, and nothing is looked at. */
  explicit SourceLog(size_t keep) : keep_(keep) {}

  /** Often: how [source] is at [now]. True when that is something new. */
  bool look(const Source& source, int64_t now);
  /** Something a driver has to say of what it reads. */
  void note(int64_t now, const std::string& text) { add({0, now, "note", "", {}, "", text}); }
  void happened(const Happening& event) { add({0, event.time, name(event.event), "", {}, "", "", event}); }

  bool kept() const { return keep_; }
  /** Oldest first, by their [Entry::seq], which rises as that of the events does. */
  const std::list<Entry>& entries() const { return entries_; }
  int64_t last() const { return last_; }

 private:
  /** What a read said the last time. */
  struct Read {
    std::optional<double> count = {};
    bool failed = false;
    std::string message = {};
  };
  void add(Entry entry);

  const size_t keep_;
  std::list<Entry> entries_;
  int64_t last_ = 0, now_ = 0;
  std::optional<bool> online_;   // none: it had no time to answer yet
  std::string trouble_;          // why it is not
  std::map<int, Read> reads_;
};

}  // namespace agrigate
