#include "Runs.h"

#include <FS.h>   // LittleFS.h includes it in a way that the library finder does not see
#include <LittleFS.h>

#include <algorithm>
#include <cstdio>
#include <mutex>
#include <string_view>

#include "Config.h"
#include "Log.h"
#include "Moment.h"

namespace runs {

constexpr int kMonths = 24;   // so long they are kept: there is room for 40 runs a day
constexpr size_t kLine = 256, kBegin = 10;   // {"begin":"2026-12-01T05:00:00.000Z",..

/** The files, only while something is done with them: the memory that takes is needed by who comes after. */
struct Files {
  std::lock_guard<std::mutex> lock;
  Files() : lock(mutex) {
    if (!LittleFS.begin(true, "/littlefs", 1)) say("no room for the runs");
  }
  ~Files() { LittleFS.end(); }
  static std::mutex mutex;
};
std::mutex Files::mutex;

/** Of "2026-12-01T..", counted from the year 0. */
static int month(const std::string& time) {
  int y = 0, m = 1;
  sscanf(time.c_str(), "%d-%d", &y, &m);
  return y * 12 + m - 1;
}

static std::string file(int month) {
  char name[48];
  snprintf(name, sizeof name, "/%s-%04d-%02d", config().address.c_str(), month / 12, month % 12 + 1);
  return name;
}

void add(const agrigate::Json& run) {
  const Files files;
  const int now = month(run["begin"].str());
  LittleFS.remove(file(now - kMonths).c_str());
  File f = LittleFS.open(file(now).c_str(), "a");
  f.setBufferSize(kLine);
  if (!f.print((run.dump() + '\n').c_str())) say("a run could not be kept");
}

void read(const agrigate::Json& period, const std::function<bool(const std::string&)>& to) {
  const std::string from = period["from"].str(), before = period["to"].isNull() ? agrigate::timeText(agrigate::clockMs()) : period["to"].str();
  const Files files;
  const int last = month(before);
  for (int m = std::max(month(from), last - kMonths); m <= last; m++) {
    if (!LittleFS.exists(file(m).c_str())) continue;
    File f = LittleFS.open(file(m).c_str(), "r");
    f.setBufferSize(kLine);
    while (f.available()) {
      char b[kLine];
      const std::string_view line(b, f.readBytesUntil('\n', b, sizeof b));
      const std::string_view begin = line.substr(std::min(kBegin, line.size()), before.size());
      if (begin >= from && begin < before && !to(std::string(line))) return;
    }
  }
}

}  // namespace runs
