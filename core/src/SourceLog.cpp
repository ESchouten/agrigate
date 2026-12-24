#include "SourceLog.h"

#include <algorithm>
#include <utility>

#include "Source.h"

namespace agrigate {
namespace {

/** Of what it reads, and not of how it is: a cow at a gate, while milking one every few seconds. */
bool frequent(const SourceLog::Entry& e) { return e.event || e.kind == std::string("note"); }

}  // namespace

void SourceLog::add(Entry entry) {
  if (!keep_) return;
  entry.seq = last_ = std::max(last_ + 1, now_);   // rising, also after a restart
  entries_.push_back(std::move(entry));
  if (entries_.size() <= keep_) return;
  // hundreds of cows do not push out why the source was away: that has half of the room for itself
  const bool crowded = (size_t)std::count_if(entries_.begin(), entries_.end(), frequent) > keep_ / 2;
  entries_.erase(std::find_if(entries_.begin(), entries_.end(), [crowded](const Entry& e) { return frequent(e) == crowded; }));
}

bool SourceLog::look(const Source& s, int64_t now) {
  if (!keep_) return false;
  now_ = now;
  const int64_t before = last_;
  const bool online = s.online();
  Report wrong;
  for (const What w : s.driver.reads) {
    if (!s.reads(w)) continue;
    const Report r = s.report(w);
    if (r.fault != Fault::None && wrong.fault == Fault::None) wrong = r;
  }
  if (online && !online_.value_or(false)) {
    online_ = true;
    add({0, now, "online"});
  } else if (!online && wrong.fault != Fault::None && s.settled() && (online_.value_or(true) || wrong.message != trouble_)) {
    online_ = false;
    trouble_ = wrong.message;
    add({0, now, "offline", "", {}, name(wrong.fault), wrong.message});
  }
  if (!online) return last_ != before;
  for (const What w : s.driver.reads) {
    const Report r = s.report(w);
    const bool failed = r.fault != Fault::None;
    if (!s.reads(w) || (!failed && !r.updated)) continue;
    Read read{{}, failed, r.message};
    if (w == Animals) read.count = (double)s.animals.size();
    if (w == Machines && s.driver.machine == Kind::Unknown) read.count = (double)s.machines.size();
    Read& known = reads_[w];
    if (read.count == known.count && read.failed == known.failed && read.message == known.message) continue;
    if (failed) add({0, now, "failed", name(w), {}, name(r.fault), r.message});
    else add({0, now, "read", name(w), read.count, "", r.message});
    known = std::move(read);
  }
  return last_ != before;
}

}  // namespace agrigate
