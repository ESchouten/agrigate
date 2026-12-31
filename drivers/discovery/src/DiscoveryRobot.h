// The robot: a conversation in steps that wait for what its display shows. It presses the keys of its
// panel, one after the other, and never one that the display does not call for (../PROTOCOL.md, "Safety
// rules"). It lives as long as one connection, blocks, and belongs to one thread: what comes in is
// delivered from Transport::pump().
#pragma once
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "DiscoveryProtocol.h"

namespace discovery {

/** The line to the robot, that somebody else opened and closes. */
class Transport {
 public:
  virtual ~Transport() = default;
  virtual void write(const Bytes& frame) = 0;
  /** Waits up to [ms], and gives onData what came in. */
  virtual void pump(uint32_t ms) = 0;
  /** Milliseconds, from any moment on. */
  virtual uint32_t now() = 0;
  /** False once the line is gone: every wait ends then. */
  virtual bool linkUp() { return true; }
  /** The user called off what runs: asked between two steps, never halfway through one. */
  virtual bool cancelled() { return false; }

  std::function<void(const uint8_t*, size_t)> onData;
};

/** The API's words for how a command ended (api/openapi.yaml, Error). */
enum class Result {
  Ok,
  Unreachable,      // it says nothing (any more)
  LoginRejected,    // it refuses the PIN
  Busy,             // it is not where a command can start: nothing was pressed
  Unexpected,       // a step did not show its screen, also not once more from home; the robot was put back
  NoConfirmation,   // Start was pressed, and the question that belongs to it did not come
  Cancelled,        // before Start: the robot was put back as it was
};

/** What a command is made of; onStep says when one is done. */
enum class Step {
  Connect,       // the line is open
  LogIn,         // the PIN was accepted
  Read,          // it shows its screen; the first time it sends its pictures before that: syncPercent()
  ScheduleOff,   // it only drives by command with the schedule off
  Menu,          // the route menu is open, or the list of its own routes
  Select,        // the route is selected
  Start,         // Start was pressed, and it asks what to do with the schedule after the route
  Answer,        // that was answered, and the route runs; or the user's answer was passed on
  Stop,          // the route that ran was stopped
  Manual,        // it can be driven by hand
  Charger,       // it can be driven onto its charger
  Change,        // a step of one of its own routes was changed
  Steps,         // the steps of its own routes were read: readPercent()
  Home,          // back on the home screen
  ScheduleOn,
};

/** A step of one of its own routes, as its route editor shows it: in meters and degrees (to the right), but for
 *  [radius] and [wall], how far from it, in millimeters. */
struct RouteStep {
  enum class Kind { Other, Water, FollowWall, AlongWall, Straight, Corner, Charger } kind = Kind::Other;
  std::string type;   // as the robot calls it, "WANDVOLG_DST"
  bool untilBump = false;
  char side = 0;      // 'L' or 'R'
  std::optional<double> distance{}, angle{}, radius{}, wall{}, gyro{}, back{};
};
/** One that was read: the [nr]th of a route, from 1. 0: the robot does not have that route (any more). */
struct ReadStep {
  int route, nr;
  bool last;
  RouteStep step{};
};

/** Of what is said to people. */
enum class Lang { Nl, En };

class Robot {
 public:
  /** [encPin]: encryptPin(). [images]: the version of its pictures that is known (9 bytes, "DIS0018T4");
   *  the robot's own takes its place. */
  Robot(Transport& t, Bytes encPin, uint8_t images[9]);

  Result connect();
  /** Before the line is closed: the robot as it was found, on its home screen when it is in one of its menus
   *  and with the schedule as it was, unless setSchedule() or its own question changed that. Presses
   *  nothing while it drives, or on a screen that is not known. */
  Result finish();
  /** Stays there for [ms]: takes what comes in, and says it is alive. */
  void idle(uint32_t ms);
  bool linked() { return t_.linkUp(); }

  Status status() const { return parseStatus(screen); }
  /** [route]: 0 to 3, A to D. [check]: everything but Start, and the robot is put back. */
  Result startRoute(int route, bool check = false);
  /** What its routes are made of. Looks in the route menu, and selects and starts nothing. */
  Result readRoutes(std::vector<std::string>& runs);
  /** The steps of its own routes [wanted], none: all it has. [known]: those that were read before. onRead gives
   *  them one by one, a route that has to be read once more again from its first. Changes nothing of them; the
   *  schedule is off meanwhile. */
  Result readSteps(std::vector<int> wanted, const std::vector<int>& known);
  std::function<void(ReadStep&&)> onRead = [](ReadStep&&) {};
  /** How far the step [nr] of one of its own routes goes: [to] or as near to it as the robot has, in meters. Only when it is
   *  [from] now, as whoever asks for it saw it. The route is read after that, and given to onRead: it has to be so then. */
  Result changeStep(int route, int nr, double from, double to);
  /** How far it is with reading, 0 to 100; -1: it does not. */
  int readPercent() const { return readPercent_; }
  /** A safety stop: one tap on Start/Stop on the driving screen, as on the robot's own panel. It stops at
   *  once and may ask whether to finish the route. That is not answered here: yes drives on. */
  Result stopRoute();
  /** The user's answer to that: yes, or no, which leaves the schedule off. */
  Result answerStop(bool finish);
  Result setSchedule(bool on);

  /** Control by hand: home, route menu, safety question, yes. Whoever asks for it sees the robot. There its
   *  keys are the robot's own: Soft1 and Soft3 switch the left and right motor, Soft2 turns the direction, and
   *  it drives while Start/Stop is held. After a stop, the question whether to finish the route gets a no. */
  Result enterManual();
  /** From there onto the charger: Soft1 and Soft3 choose its side, Start/Stop starts the approach. */
  Result enterCharger();
  /** Out of either: home, with the schedule as it was. */
  Result exitManual();

  /** One key of the panel, tapped or held. A key that is held is repeated for as long as driveHold() is
   *  called, and comes up with holdEnd(). */
  void press(Key k);
  void holdBegin(Key k);
  void driveHold(uint32_t ms);
  void holdEnd();

  /** Whether a command can still be called off: not once Start was pressed, or a route is being changed. Before every command: clearCancel(). */
  bool cancellable() const { return !committed_; }
  void clearCancel() { cancel_ = committed_ = false; }

  /** The state its schedule has to go back to (1 or 0, -1: nothing is owed) while it is away from how it was
   *  found: off for a route, in a menu, driven by hand. finish() pays it back. When the line is gone before
   *  that, the next connection gets it with setOwed(), and puts the robot back before anything else, unless it
   *  drives or shows something that is not known. onOwed comes before the key is pressed that makes it so. */
  int owed() const { return owed_; }
  void setOwed(int schedule) { owed_ = schedule; }
  std::function<void()> onOwed = [] {};

  std::function<void(Step)> onStep = [](Step) {};
  /** How far it is with sending its pictures, 0 to 100; -1: it does not. */
  int syncPercent() const { return image_ < 0 || images_ <= 0 ? -1 : image_ >= images_ ? 100 : image_ * 100 / images_; }

  Lang lang = Lang::Nl;
  /** Why the last command that did not end Ok did so: a sentence. */
  const std::string& why() const { return why_; }

  Screen screen;

 private:
  using Pred = std::function<bool(const Screen&)>;
  bool waitUntil(const Pred& p, uint32_t ms);
  bool tap(Key k, const Pred& until, uint32_t ms = 4000);
  /** Waits until it is done drawing: at once when [expected] is there with its last piece (Screen::drawn),
   *  else when nothing changed for 400 ms. Once it ignored a key, always the latter. */
  void settle(const Pred& expected = nullptr);

  Result goHome();
  void mainMenuToHome();
  Result switchSchedule(bool on);      // setSchedule(), but finish() still knows how it was
  Result toRouteMenu(bool wasOn);
  Result select(int route);
  Result route(int route, bool check, bool wasOn);
  Result restore(bool wasOn);          // home, and the schedule back on
  Result putBack(bool wasOn);          // that, for who called it off
  Result failBack(Result r, bool wasOn);   // that, after what went wrong
  Result again(const std::function<Result()>& action, int wasOn = -1);
  // DiscoveryRoutes.cpp
  bool inEditor() const;
  bool inRoute() const;
  bool isFree();
  bool toRow(int nr);
  bool tapOnce(Key k, const Pred& until, uint32_t ms);
  Result toRouteList();
  bool nextRoute(bool down);
  Result listRoutes(std::vector<int>& all);
  Result lost(int route, const std::string& nl, const std::string& en);
  Result openRoute(int route, bool& there);
  std::optional<bool> nextStep();
  bool openStep(RouteStep& step);
  Result readRoute(int route, bool& there, const std::function<void(const ReadStep&)>& at);
  Result toStep(int route, int nr, RouteStep& step);
  bool setDistance(RouteStep& step, double to);
  bool keepStep();

  Result fail(Result r, const char* nl, const char* en);

  bool cancelNow() { return cancel_ = cancel_ || t_.cancelled(); }
  void owe(int schedule);
  void track();
  void payBack();
  void onBytes(const uint8_t* d, size_t n);
  void onCan(const uint8_t d[8]);
  void keepAlive();

  Transport& t_;
  const Bytes pin_;
  uint8_t* const version_;
  Parser parser_;
  std::string why_;
  bool named_ = false;         // it answered with its name
  int granted_ = -1;           // the PIN: 1 yes, 0 no, -1 no answer yet
  bool connecting_ = false;    // a cancel ends every wait: nothing is pressed yet
  bool connected_ = false;
  bool cancel_ = false, committed_ = false;
  bool patient_ = false;       // it ignored a key: settle()
  int scheduleAtConnect_ = -1;   // 1 / 0, or as the user set it since; -1 is not known, or up to the robot
  bool manualWasOn_ = false;   // the schedule, before it was driven by hand
  int owed_ = -1;
  bool editing_ = false;       // in the menu Routes, where it was led from here
  bool changing_ = false;      // a step of a route there may have been changed, and not be kept yet
  int readPercent_ = -1;
  uint32_t freeUntil_ = 0;     // isFree()
  std::set<std::string> passed_;   // names of steps that are not the last one of a route
  std::optional<Key> held_;
  uint32_t repeatedAt_ = 0, aliveAt_ = 0, heardAt_ = 0;
  bool heard_ = false;
  int images_ = 0, image_ = -1;   // its pictures: how many, and the one that comes now
};

}  // namespace discovery
