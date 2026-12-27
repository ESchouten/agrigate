// One connection with the robot: its conversation (DiscoveryRobot.h) on a thread of its own, as that waits
// for the robot while the farm must not wait for it. The farm hands it bytes and one act at a time, and
// takes what is new.
#pragma once
#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "DiscoveryRobot.h"

namespace discovery {

/** What the robot shows, and what is to be remembered of it. */
struct Seen {
  Status status;
  std::string screen, highlighted;   // its display, and the selected row
  std::optional<Display> display;    // the same as it is drawn, while somebody looks at it
  std::optional<ManualState> manual;
  std::optional<ChargerState> charger;
  int syncPercent = -1, readPercent = -1;
  bool cancellable = false;   // what runs
  std::string images;         // the version of its pictures
  int owed = -1;              // Robot::owed()

  /** The same as long as all of it is. */
  std::string text() const;
};

/** What the robot does with a connection; [done] is what it did, in a word. */
using Act = std::function<Result(Robot&, std::string& done)>;

class Connection : private Transport {
 public:
  /** On a line that is open. [images], [owed]: of the last time (Seen); "" and -1 when there are none. [wake]
   *  is called, on its own thread, when there is something new. */
  Connection(const std::string& pin, Lang lang, const std::string& images, int owed, std::function<void()> wake);
  /** Waits for its thread: what that was doing ends soon. */
  ~Connection() override;

  struct News {
    std::optional<Seen> seen;
    std::vector<Bytes> frames;   // for the robot
    std::vector<Step> steps;
    std::vector<std::pair<int, std::vector<RouteStep>>> routes;   // Robot::onRoute
    struct Ended { Result result; std::string done, why; };
    std::optional<Ended> ended;   // the act
  };
  News news();

  void act(Act act, bool cancellable);
  void cancel() { cancel_ = true; }
  /** Whether somebody looks at its display: only then that is told as it is drawn. */
  void watched(bool on) { watched_ = on; }
  void received(const std::string& data);
  /** The line is gone. */
  void down();
  /** No more acts: it is over() once the last bytes are in the news. */
  void quit();
  bool over() const { return over_; }

 private:
  void write(const Bytes& frame) override;
  void pump(uint32_t ms) override;
  uint32_t now() override;
  bool linkUp() override;
  bool cancelled() override { return cancel_; }

  void run();
  void look();
  /** Changes what both threads share; [out]: for the farm, else for the robot. */
  void tell(const std::function<void()>& change, bool out);

  std::mutex mu_;
  std::condition_variable changed_;
  Bytes inbox_;
  Act act_;
  News news_;
  bool up_ = true, quit_ = false;
  std::atomic<bool> cancellable_{false}, cancel_{false}, over_{false}, watched_{false};

  // its thread's own
  uint8_t images_[9];
  Robot robot_;
  bool acting_ = false, drawn_ = false;   // drawn_: its display was told as it is drawn
  std::string shown_;
  const std::function<void()> wake_;
  std::thread thread_;
};

}  // namespace discovery
