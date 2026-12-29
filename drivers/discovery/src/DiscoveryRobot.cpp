#include "DiscoveryRobot.h"

#include <cstring>
#include <utility>

namespace discovery {
namespace {

/** A screen that is not known and asks nothing: a notice, a submenu somebody left open. Esc leads back from it.
 *  Never a driving screen, or one with answers on the bottom row (a question, the charger's L and R). */
bool escapable(const Screen& s) {
  return !s.lines().empty() && !s.isHome() && !s.isRouteMenu() && !s.isMainMenu() && !s.isManual() && !s.isDriving() && !s.isQuestion() && !s.isStopQuestion();
}

bool isHome(const Screen& s) { return s.isHome(); }

}  // namespace

Robot::Robot(Transport& t, Bytes encPin, uint8_t images[9]) : t_(t), pin_(std::move(encPin)), version_(images) {
  t_.onData = [this](const uint8_t* d, size_t n) { onBytes(d, n); };
}

Result Robot::fail(Result r, const char* nl, const char* en) {
  const auto say = [this](const char* nl, const char* en) { why_ = lang == Lang::En ? en : nl; };
  if (!t_.linkUp() && (r == Result::Busy || r == Result::Unexpected)) {   // that is why it did not show it
    say("De verbinding met de robot viel weg.", "The connection with the robot was lost.");
    return Result::Unreachable;
  }
  say(nl, en);
  return r;
}

// ---- what comes in

void Robot::onBytes(const uint8_t* d, size_t n) {
  heard_ = true;
  heardAt_ = t_.now();
  for (const Message& m : parser_.feed(d, n)) {
    if (m.id == 2001) {
      named_ = true;
    } else if (m.id == 2020) {
      granted_ = !m.payload.empty() && m.payload[0] == 1;
    } else if (m.id == 1536 && m.payload.size() % 16 == 0) {
      for (size_t o = 0; o < m.payload.size(); o += 16) {
        const uint32_t id = m.payload[o] | m.payload[o + 1] << 8;
        if ((id & 0xF00) == 0x300) onCan(&m.payload[o + 4]);
      }
    }
  }
}

void Robot::onCan(const uint8_t d[8]) {
  const uint8_t k = d[0], s = d[1];
  if (k == 2 && s == 0) {
    t_.write(reconnect());
  } else if (k == 5 && s == 0) {             // which pictures of it are known
    t_.write(imageVersion(version_));
  } else if (k == 5 && s == 4) {             // the version it has itself, in two parts
    if (d[2] == 0) memcpy(version_, d + 3, 5);
    if (d[2] == 1) memcpy(version_ + 5, d + 3, 4);
  } else if (k == 5 && s == 2) {             // how many it will send (d[2] == 1), or that there are no more
    if (d[2] == 1) images_ = d[3];
    t_.write(canReady());
  } else if (k == 5 && s == 6) {             // the next one, by its number
    image_ = d[2];
  } else if (k == 3 && s == 20 && d[2] == 0 && d[3] == 0) {
    t_.write(contrast());
  } else if (k == 3) {
    screen.feed(d);
  }
}

// ---- waiting, and pressing keys

void Robot::keepAlive() {
  if (!connected_ || t_.now() - aliveAt_ < 1000) return;
  aliveAt_ = t_.now();
  t_.write(alive());
  t_.write(aliveWithLevel(1));
}

bool Robot::waitUntil(const Pred& p, uint32_t ms) {
  const uint32_t start = t_.now();
  while (!p(screen)) {
    if (t_.now() - start >= ms || !t_.linkUp() || (connecting_ && cancelNow())) return false;
    keepAlive();
    t_.pump(20);
  }
  return true;
}

void Robot::idle(uint32_t ms) {
  waitUntil([](const Screen&) { return false; }, ms);
}

void Robot::settle(const Pred& expected) {
  const uint32_t start = t_.now();
  uint32_t since = start, v = screen.version();
  const uint32_t quiet = editing_ ? 300 : 400;   // a value on the page of a step blinks every 400 ms; the parts of a page are never more than 245 ms apart (real robot)
  while (t_.now() - start < 4000 && t_.linkUp()) {
    if (!patient_ && expected && expected(screen) && screen.drawn()) return;
    keepAlive();
    t_.pump(20);
    if (screen.version() != v) {
      v = screen.version();
      since = t_.now();
    } else if (t_.now() - since >= quiet) {
      return;
    }
  }
}

void Robot::owe(int schedule) {
  if (schedule == owed_) return;
  owed_ = schedule;
  onOwed();
}

/** Nothing is owed any more once it is back as it was found. */
void Robot::track() {
  if (!t_.linkUp()) return;   // what the last key did was not seen
  if (scheduleAtConnect_ >= 0 && screen.isHome() && screen.schedule() == scheduleAtConnect_) owe(-1);
}

// The robot sends a new screen in pieces and ignores keys until it is done, so after every key comes the
// expected screen, and then the end of its drawing. Now and then it does not react to a key at all: then
// the same one goes once more, but only when nothing changed on the screen.
bool Robot::tap(Key k, const Pred& until, uint32_t ms) {
  // said before it is sent: when the line is gone right after, the next connection still knows
  if (scheduleAtConnect_ >= 0 && !screen.isDriving()) owe(scheduleAtConnect_);
  struct Track { Robot* r; ~Track() { r->track(); } } after{this};
  for (int attempt = 0; attempt < 2; attempt++) {
    const uint32_t v = screen.version();
    t_.write(key(Press::Down, k));
    t_.pump(80);
    t_.write(key(Press::Up, k));
    waitUntil(until, ms);
    settle(until);
    if (until(screen)) return true;
    if (screen.version() != v) return false;   // it did react, but not as expected
    patient_ = true;
  }
  return false;
}

void Robot::press(Key k) {
  tap(k, [](const Screen&) { return false; }, 300);
}

void Robot::holdBegin(Key k) {
  holdEnd();
  t_.write(key(Press::Down, k));
  held_ = k;
  repeatedAt_ = t_.now();
}

void Robot::driveHold(uint32_t ms) {
  const uint32_t start = t_.now();
  do {
    if (held_ && t_.now() - repeatedAt_ >= 100) {
      repeatedAt_ = t_.now();
      t_.write(key(Press::Repeat, *held_));
    }
    keepAlive();
    t_.pump(10);
  } while (t_.now() - start < ms && t_.linkUp());
}

void Robot::holdEnd() {
  if (held_) t_.write(key(Press::Up, *held_));
  held_.reset();
}

// ---- there and back

Result Robot::connect() {
  connecting_ = true;
  struct Done { bool& f; ~Done() { f = false; } } done{connecting_};
  const auto cancelled = [this] { return fail(Result::Cancelled, "Geannuleerd.", "Cancelled."); };
  if (cancelNow()) return cancelled();
  onStep(Step::Connect);
  t_.write(computerType());
  t_.write(getNodeSetting());
  waitUntil([this](const Screen&) { return named_; }, 300);   // it answers with its name; without that it goes on
  if (cancel_) return cancelled();
  t_.write(askPermission(pin_));
  // Now and then a line comes up on which it says nothing. It is not waited for long: a new one nearly always works.
  waitUntil([this](const Screen&) { return granted_ >= 0; }, 3000);
  if (cancel_) return cancelled();
  if (granted_ == 0) return fail(Result::LoginRejected, "De robot weigert de pincode.", "The robot rejects the PIN.");
  if (granted_ < 0) return fail(Result::Unreachable, "De robot antwoordt niet op de pincode.", "The robot does not answer to the PIN.");
  onStep(Step::LogIn);
  t_.write(connectWithLevel(1));
  t_.write(connectPanel());
  heard_ = false;
  waitUntil([this](const Screen&) { return heard_; }, 5000);
  if (cancel_) return cancelled();
  if (!heard_) return fail(Result::Unreachable, "De robot zegt niets na de pincode.", "The robot says nothing after the PIN.");
  connected_ = true;
  aliveAt_ = t_.now() - 1000;
  // Of a robot whose pictures are not known they come first (about 75 s over Bluetooth LE, longer on a slow
  // line): it is waited for as long as it sends, up to 4 minutes.
  const auto shown = [](const Screen& s) { return s.isHome() || s.isRouteMenu() || !s.lines().empty(); };
  const auto first = [shown](const Screen& s) { return s.isSplash() || shown(s); };
  const uint32_t start = heardAt_ = t_.now();
  bool ok = false;
  while (!ok && t_.linkUp() && !cancel_ && t_.now() - heardAt_ < 10000 && t_.now() - start < 240000) ok = waitUntil(first, 1000);
  if (ok && screen.isSplash()) {   // for a second, unless Esc skips it
    t_.write(key(Press::Down, Key::Back));
    t_.pump(80);
    t_.write(key(Press::Up, Key::Back));
    ok = waitUntil(shown, 10000);
  }
  if (cancel_) return cancelled();
  if (!ok) return fail(Result::Unexpected, "De robot laat geen scherm zien.", "The robot shows no screen.");
  settle(isHome);
  changing_ = owed_ >= 0 && inRoute();   // the line went while a step was being changed there: Esc may lead to its question
  // A notice at login ("route is not according to its specifications"): Esc, as somebody at the panel does
  for (int i = 0; i < 3 && escapable(screen); i++) tap(Key::Back, [](const Screen& s) { return !escapable(s); });
  if (screen.isMainMenu() && !cancel_) goHome();   // left open, or where those Escs ended: home, where the schedule shows
  if (!screen.isHome() && !screen.isRouteMenu()) {
    waitUntil(isHome, 1000);
    settle(isHome);
  }
  scheduleAtConnect_ = screen.isRouteMenu() ? 0 : screen.schedule();   // that menu only opens with it off
  if (owed_ >= 0) payBack();
  onStep(Step::Read);
  return Result::Ok;
}

/** An earlier connection was lost while the robot was away from how it was found. */
void Robot::payBack() {
  const int want = scheduleAtConnect_ = owed_;
  if (screen.isManual() || screen.isCharger()) exitManual();
  editing_ = changing_ || inEditor();
  if (editing_ || screen.isRouteMenu() || screen.isMainMenu()) goHome();
  if (screen.isHome() && screen.schedule() >= 0 && screen.schedule() != want) switchSchedule(want == 1);
  track();
}

Result Robot::finish() {
  if (!connected_ || !t_.linkUp()) return Result::Ok;
  holdEnd();
  // Out of the charger's screen only when a key from here led there: a robot that was found on it may be on its way.
  if (screen.isManual() || (screen.isCharger() && owed_ >= 0)) exitManual();
  if ((editing_ && inEditor()) || screen.isRouteMenu() || screen.isMainMenu()) goHome();
  if (scheduleAtConnect_ < 0 || !screen.isHome()) return Result::Ok;
  if (screen.schedule() >= 0 && screen.schedule() != scheduleAtConnect_) return switchSchedule(scheduleAtConnect_ == 1);
  track();
  return Result::Ok;
}

/** From the main menu: up to its first row (Work), then Enter. One key at a time. */
void Robot::mainMenuToHome() {
  const int row = screen.highlightedRow();
  if (row == screen.topRow()) tap(Key::Enter, isHome);
  else tap(Key::Up, [row](const Screen& s) { return s.highlightedRow() >= 0 && s.highlightedRow() != row; });
}

Result Robot::goHome() {
  // a screen that is still being drawn can look like another one
  if (!screen.isHome() && !screen.drawn() && !screen.isDriving() && !screen.isStopQuestion()) settle();
  for (int i = 0, escapes = 0; i < 12; i++) {
    if (screen.isHome()) {
      editing_ = changing_ = false;
      return !status().driving ? Result::Ok : fail(Result::Busy, "De robot rijdt een rit van zijn tijdpad. Er is niets ingedrukt.", "The robot is driving a run of its schedule. Nothing was pressed.");
    }
    if (screen.isMainMenu()) {
      mainMenuToHome();
    } else if (editing_ && inEditor()) {
      tap(Key::Back, [was = screen.text()](const Screen& s) { return s.text() != was && !s.lines().empty(); });
    } else if (changing_ && (screen.isQuestion() || screen.isStopQuestion())) {   // whether to keep a change that did not get to its end: no
      tap(Key::Soft3, [](const Screen& s) { return !s.isQuestion() && !s.isStopQuestion(); });
    } else if (screen.isManual()) {   // it stands still there: no key is held
      holdEnd();
      tap(Key::Back, [](const Screen& s) { return !s.isManual(); });
    } else if (escapable(screen) && escapes++ < 6) {
      tap(Key::Back, [](const Screen& s) { return !escapable(s); });
    } else if (screen.isRouteMenu()) {
      tap(Key::Back, isHome);
    } else {
      return fail(Result::Busy, "De robot is bezig of staat niet op zijn beginscherm. Er is niets ingedrukt.", "The robot is busy, or not on its home screen. Nothing was pressed.");
    }
  }
  return screen.isHome() ? Result::Ok : fail(Result::Unexpected, "Het beginscherm kwam niet.", "The home screen did not come.");
}

Result Robot::restore(bool wasOn) {
  const Result r = goHome();
  if (r != Result::Ok) return r;
  onStep(Step::Home);
  return wasOn ? switchSchedule(true) : Result::Ok;
}

Result Robot::putBack(bool wasOn) {
  const Result r = restore(wasOn);
  return r == Result::Ok ? fail(Result::Cancelled, "Geannuleerd. De robot staat weer zoals eerst.", "Cancelled. The robot is as it was before.") : r;
}

Result Robot::failBack(Result r, bool wasOn) {
  const std::string why = why_;
  restore(wasOn);
  why_ = why;
  return r;
}

/** A step that finds a screen it did not expect (a key the robot missed, a notice, a key on its panel) does not
 *  end the action: the robot goes back as it was before it ([wasOn], -1: only home), then all of it once more. Never
 *  once Start was pressed for a route. */
Result Robot::again(const std::function<Result()>& action, int wasOn) {
  const Result r = action();
  if (r != Result::Unexpected || committed_ || cancel_) return r;
  const std::string why = why_;
  if ((wasOn < 0 ? goHome() : restore(wasOn == 1)) == Result::Ok) return action();
  why_ = why;
  return r;
}

// ---- the schedule

Result Robot::setSchedule(bool on) {
  if (cancelNow()) return fail(Result::Cancelled, "Geannuleerd.", "Cancelled.");
  const int before = scheduleAtConnect_;
  scheduleAtConnect_ = on;   // the user's choice: how it is left from now on, also when the line is gone halfway
  const Result r = again([&] { return switchSchedule(on); });
  if (r != Result::Ok) {
    scheduleAtConnect_ = before;
    if (owed_ >= 0) owe(before);
  }
  track();
  return r;
}

Result Robot::switchSchedule(bool on) {
  const Result r = goHome();
  if (r != Result::Ok) return r;
  if (screen.schedule() == on) return Result::Ok;
  if (!tap(Key::StartStop, [on](const Screen& s) { return s.schedule() == on; }))
    return on ? fail(Result::Unexpected, "Het tijdpad ging niet aan.", "The schedule did not go on.") : fail(Result::Unexpected, "Het tijdpad ging niet uit.", "The schedule did not go off.");
  onStep(on ? Step::ScheduleOn : Step::ScheduleOff);
  return Result::Ok;
}

// ---- routes

/** From wherever the robot is: home, the schedule off, Enter. */
Result Robot::toRouteMenu(bool wasOn) {
  Result r = goHome();
  if (r != Result::Ok) return r;
  if (cancelNow()) return putBack(wasOn);
  if (screen.schedule() == 1 && (r = switchSchedule(false)) != Result::Ok) return r;
  if (cancelNow()) return putBack(wasOn);
  if (!tap(Key::Enter, [](const Screen& s) { return s.isRouteMenu(); })) return failBack(fail(Result::Unexpected, "Het routemenu kwam niet.", "The route menu did not come."), wasOn);
  onStep(Step::Menu);
  return Result::Ok;
}

Result Robot::readRoutes(std::vector<std::string>& runs) {
  const Result r = goHome();
  if (r != Result::Ok) return r;
  const bool wasOn = screen.schedule() == 1;
  return again([&] {
    const Result r = toRouteMenu(wasOn);
    if (r != Result::Ok) return r;
    runs = screen.routeContents();
    return restore(wasOn);
  }, wasOn);
}

Result Robot::startRoute(int route, bool check) {
  const Result r = goHome();
  if (r != Result::Ok) return r;
  const bool wasOn = screen.schedule() == 1;
  return again([&] { return this->route(route, check, wasOn); }, wasOn);
}

Result Robot::select(int route) {
  waitUntil([](const Screen& s) { return s.highlightedRow() >= 0; }, 2000);   // that may come after the text
  for (int i = 0; i < 6; i++) {
    if (cancelNow()) return fail(Result::Cancelled, "Geannuleerd. De robot staat weer zoals eerst.", "Cancelled. The robot is as it was before.");
    const int at = routeOf(screen.highlighted());
    if (at < 0) break;
    if (at == route) return Result::Ok;
    const int next = at < route ? at + 1 : at - 1;
    tap(at < route ? Key::Down : Key::Up, [next](const Screen& s) { return routeOf(s.highlighted()) == next; });
  }
  return fail(Result::Unexpected, "De route kon niet gekozen worden.", "The route could not be selected.");
}

Result Robot::route(int route, bool check, bool wasOn) {
  Result r = toRouteMenu(wasOn);
  if (r != Result::Ok) return r;
  r = select(route);
  if (r != Result::Ok) return failBack(r, wasOn);
  if (cancelNow()) return putBack(wasOn);   // the last moment for it: from Start on the route runs, and only a stop ends it
  committed_ = !check;
  onStep(Step::Select);
  if (check) return restore(wasOn);
  if (!tap(Key::StartStop, [](const Screen& s) { return s.isQuestion(); }))   // it may run or not: nothing more is pressed
    return fail(Result::NoConfirmation, "Na Start kwam de vraag over het tijdpad niet. Het tijdpad staat nu uit.", "The question about the schedule did not come after Start. The schedule is off now.");
  onStep(Step::Start);
  if (!tap(wasOn ? Key::Soft1 : Key::Soft3, [](const Screen& s) { return !s.isQuestion(); }))   // on after this route: yes or no
    return fail(Result::Unexpected, "De vraag over het tijdpad bleef staan.", "The question about the schedule stayed.");
  owe(-1);   // the robot itself sees to its schedule now
  onStep(Step::Answer);
  return Result::Ok;
}

Result Robot::stopRoute() {
  if (screen.isHome() && status().driving)   // what Start/Stop does to such a run is not known: there it switches the schedule
    return fail(Result::Busy, "De robot rijdt een rit van zijn tijdpad. Er is niets ingedrukt: stop hem bij de robot zelf.", "The robot is driving a run of its schedule. Nothing was pressed: stop it at the robot itself.");
  if (!screen.isDriving()) return fail(Result::Busy, "De robot rijdt geen route. Er is niets ingedrukt.", "The robot is not driving a route. Nothing was pressed.");
  if (!tap(Key::StartStop, [](const Screen& s) { return !s.isDriving(); })) return fail(Result::Unexpected, "De robot rijdt nog na Stop.", "The robot still drives after Stop.");
  onStep(Step::Stop);
  return Result::Ok;
}

Result Robot::answerStop(bool finish) {
  if (!screen.isStopQuestion()) return fail(Result::Busy, "De robot vraagt niets. Er is niets ingedrukt.", "The robot asks nothing. Nothing was pressed.");
  if (!tap(finish ? Key::Soft1 : Key::Soft3, [](const Screen& s) { return !s.isStopQuestion(); }))
    return fail(Result::Unexpected, "De vraag van de robot bleef staan.", "The robot's question stayed.");
  scheduleAtConnect_ = -1;   // up to the robot: a no leaves it off
  owe(-1);
  onStep(Step::Answer);
  return Result::Ok;
}

// ---- by hand

Result Robot::enterManual() {
  if (screen.isStopQuestion()) {   // that route is over
    const Result r = answerStop(false);
    if (r != Result::Ok) return r;
  }
  const Result r = goHome();
  if (r != Result::Ok) return r;
  const bool wasOn = screen.schedule() == 1;
  return again([&] {
    manualWasOn_ = false;   // until it is there, the schedule is put back here
    const Result r = toRouteMenu(wasOn);
    if (r != Result::Ok) return r;
    if (cancelNow()) return putBack(wasOn);
    if (!tap(Key::Enter, [](const Screen& s) { return s.isQuestion(); })) return failBack(fail(Result::Unexpected, "De veiligheidsvraag kwam niet.", "The safety question did not come."), wasOn);
    if (cancelNow()) {
      tap(Key::Soft3, [](const Screen& s) { return s.isRouteMenu(); });   // no
      return putBack(wasOn);
    }
    const bool there = tap(Key::Soft1, [](const Screen& s) { return s.isManual(); });   // yes
    manualWasOn_ = wasOn;
    if (!there) {
      const Result r = fail(Result::Unexpected, "De handbediening kwam niet.", "Manual control did not come.");
      const std::string why = why_;
      exitManual();
      why_ = why;
      return r;
    }
    onStep(Step::Manual);
    return Result::Ok;
  }, wasOn);
}

Result Robot::enterCharger() {
  if (screen.isCharger()) return Result::Ok;
  if (!screen.isManual()) {
    const Result r = enterManual();
    if (r != Result::Ok) return r;
  }
  if (!tap(Key::Enter, [](const Screen& s) { return s.isCharger(); })) {
    exitManual();
    return fail(Result::Unexpected, "Het scherm van de lader kwam niet.", "The charger's screen did not come.");
  }
  onStep(Step::Charger);
  return Result::Ok;
}

Result Robot::exitManual() {
  holdEnd();
  for (int i = 0; i < 8 && !screen.isHome(); i++) {
    if (screen.isMainMenu()) {
      mainMenuToHome();
      continue;
    }
    // from the charger's screen to that of driving by hand, to the route menu, and home
    tap(Key::Back, [charger = screen.isCharger(), manual = screen.isManual()](const Screen& s) {
      return s.isHome() || s.isMainMenu() || ((charger || manual) && s.isRouteMenu()) || (charger && s.isManual());
    });
  }
  if (!screen.isHome()) return fail(Result::Unexpected, "Het beginscherm kwam niet.", "The home screen did not come.");
  onStep(Step::Home);
  return std::exchange(manualWasOn_, false) ? switchSchedule(true) : Result::Ok;
}

}  // namespace discovery
