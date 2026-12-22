#include "Commands.h"

#include <Arduino.h>

#include <atomic>
#include <functional>
#include <memory>
#include <utility>

#include "Buttons.h"
#include "Menus.h"
#include "Robot.h"
#include "Screens.h"

using agrigate::Answer;
using agrigate::Cleaning;
using agrigate::Json;
using agrigate::Machine;

namespace commands {

static constexpr uint32_t kIdleMs = 120000;   // a question or driving by hand is over after this long without a button

static bool starts(const std::string& what, const char* with) { return what.rfind(with, 0) == 0; }

static Cleaning cleaning() { return robot::seen().machine.cleaning.value_or(Cleaning()); }

/** Something asked of the robot, and its answer once that is there. */
class Asked {
 public:
  Asked(const char* method, const std::string& what) {
    robot::ask(method, robot::path(what), "", [it = it_](const Answer& a) {
      it->answer = a;
      it->there = true;
    });
  }
  bool there() const { return it_->there; }
  const Answer& answer() const { return it_->answer; }

 private:
  struct It {
    Answer answer;
    std::atomic<bool> there{false};
  };
  std::shared_ptr<It> it_ = std::make_shared<It>();
};

// ---- how it goes

static std::string titleOf(const std::string& what) {
  return starts(what, "routes/") ? std::string(tx->route) + " " + what[7] : starts(what, "schedule/") ? tx->planning : starts(what, "manual/") ? tx->manual : tx->routeStopped;
}

/** Draws how far [what] is: the step that comes after the last one it took. */
static void drawProgress(const std::string& title, const std::string& what, const Machine& m, bool cancelling) {
  const bool route = starts(what, "routes/"), byHand = starts(what, "manual/"), scheduled = !m.cleaning || m.cleaning->schedule.value_or(true);
  std::string last;
  int done = 0;
  if (m.running)
    for (const std::string& s : m.running->steps) {
      last = s;
      done += s != "syncing";
    }
  const char* now = tx->finishing;
  if (last.empty()) now = tx->connecting;
  else if (last == "linked") now = tx->checkingPin;
  else if (last == "loggedIn" || last == "syncing") now = tx->syncing;
  else if (last == "ready" && what == "refresh") now = tx->readingStatus;
  else if (last == "ready" && starts(what, "schedule/")) now = tx->switchingPlanning;
  else if (last == "ready" && (route || byHand) && m.state == agrigate::State::Idle) now = scheduled ? tx->planningOffForNow : tx->openingRouteMenu;
  else if (last == "scheduleOff" && (route || byHand)) now = tx->openingRouteMenu;
  else if (last == "menu") now = byHand ? tx->safetyYes : tx->choosingRoute;
  else if (last == "selected") now = tx->pressingStart;
  else if (last == "startPressed") now = tx->answeringQuestion;
  std::string text = cancelling ? tx->cancelling : now;
  if (last == "syncing" && m.running->progress && !cancelling) text += " " + std::to_string((int)*m.running->progress) + "%";
  screens::progress(title, text, done, route ? scheduled ? 8 : 7 : byHand ? scheduled ? 6 : 5 : starts(what, "schedule/") ? 4 : 3,
                    !cancelling && (!m.running || m.running->cancellable));
}

/** Shows how [what] goes until [over]. */
static void follow(const std::string& title, const std::string& what, const std::function<bool()>& over) {
  std::string shown;
  bool cancel = false, told = false;
  while (!over()) {
    const Machine m = robot::seen().machine;
    if (cancel && !told && m.running && m.running->what == what) {   // something before it, as the robot's own read, just ends
      told = true;
      if (m.running->cancellable) Asked("POST", "cancel");
    }
    const std::string now = (m.running ? json(*m.running).dump() : "") + (cancel ? "c" : "");
    if (shown.empty() || now != shown) drawProgress(title, what, m, cancel);
    shown = now + " ";
    for (int i = 0; i < 5; i++) {
      delay(10);
      buttons::read();
      if (cancel || !buttons::pressed() || (m.running && !m.running->cancellable)) continue;
      cancel = true;
      beep(Tone::Heard);
    }
  }
}

// ---- what came of it

struct Outcome {
  Answer answer;   // of status 0: there is nothing to tell
  uint32_t ms = 0;
  bool good() const { return answer.status == 200; }
};

static uint32_t told = 0;   // of robot::did(): what was on the screen

/** Asks it, and shows how it goes. A PIN that the robot refuses is asked for, once. */
static Outcome run(const std::string& title, const std::string& what) {
  for (bool first = true;; first = false) {
    const uint32_t t0 = millis();
    const Asked asked("POST", what);
    follow(title, what, [&asked] { return asked.there(); });
    told = robot::did().count;
    if (!first || asked.answer().body["error"].str() != "loginRejected") return {asked.answer(), millis() - t0};
    beep(Tone::Wrong);
    if (!menus::pin(tx->pinRejected)) return {{0, {}}};
  }
}

/** Until a button closes the screen, its time is over, or an app tells the robot something else. */
static void stay() {
  for (const uint32_t t0 = millis(); millis() - t0 < screens::kResultMs;) {
    if (buttons::wait(100)) return;
    const auto running = robot::seen().machine.running;
    if ((running && running->what != "refresh") || robot::did().count != told) return;
  }
}

/** "(3,2 s)", on a line of its own */
static std::string took(uint32_t ms) {
  const uint32_t tenths = (ms + 50) / 100;
  return "\n(" + std::to_string(tenths / 10) + (tx == &kNl ? "," : ".") + std::to_string(tenths % 10) + " s)";
}

static void show(const std::string& title, const Outcome& o) {
  if (!o.answer.status) return;
  const Cleaning now = cleaning();
  if (o.good()) {
    const std::string& done = o.answer.body["done"].str();
    std::string heading = tx->robotStatus, detail;
    if (done == "started") heading = title + " " + tx->started + took(o.ms);
    else if (done == "scheduleOn" || done == "scheduleOff") heading = std::string(tx->planningIs) + " " + (done == "scheduleOn" ? tx->planningOnWord : tx->planningOffWord) + took(o.ms);
    else if (done == "stopped") heading = tx->routeStopped;
    else if (done == "continued") heading = tx->routeContinues;
    else if (done == "ended") heading = tx->routeCancelled;
    else if (done == "manualOff") heading = tx->manualDone;
    if (done == "stopped" && now.finishRoute) detail = tx->questionLeftOpen;
    screens::result(title, true, heading, now, detail);
    beep(Tone::Good);
    return stay();
  }
  const std::string &error = o.answer.body["error"].str(), &why = o.answer.body["message"].str();
  if (error == "cancelled") {   // nothing went wrong
    screens::result(title, true, tx->cancelled, now, tx->putBack);
    beep(Tone::Heard);
    return stay();
  }
  std::string heading = tx->unexpected, detail = why;
  if (error == "busy") heading = tx->robotBusy;
  else if (error == "unreachable") heading = tx->noLink, detail = tx->noLinkWhy;
  else if (error == "loginRejected") heading = tx->pinRefused, detail = "";
  else if (error == "noConfirmation") heading = tx->unsure, detail = std::string(tx->checkPlanning) + "\n" + why;
  screens::result(title, false, heading, now, detail);
  beep(Tone::Wrong);
  stay();
}

// ---- the commands

/** After a stop the robot asks whether to finish the route: the person's answer goes to the robot as it is, and
 *  without one the question stays there (Erik 2026-11-11: yes drives on). */
static Outcome finishRoute(const Outcome& stopped) {
  screens::finishRoute();
  beep(Tone::Asks);
  buttons::release();
  for (const uint32_t t0 = millis(); millis() - t0 < kIdleMs && cleaning().finishRoute;) {
    for (int i = 0; i < 10; i++) {
      delay(10);
      buttons::read();
      if (buttons::all[0]->wasReleased()) return run(tx->routeStopped, "answer/yes");
      if (buttons::all[2]->wasReleased()) return run(tx->routeStopped, "answer/no");
      if (buttons::all[1]->wasReleased()) return stopped;
    }
  }
  return stopped;
}

void route(char letter) {
  const std::string title = std::string(tx->route) + " " + letter;
  Outcome o = run(title, std::string("routes/") + letter + "/button");
  const bool asks = o.good() && o.answer.body["done"].str() == "stopped" && cleaning().finishRoute;
  show(o.answer.body["done"].str() == "stopped" ? tx->routeStopped : title, asks ? finishRoute(o) : o);
}

void schedule() {
  if (!cleaning().schedule) {   // not seen yet: what there is to change
    const Outcome o = run(tx->planning, "refresh");
    if (!o.good()) return show(tx->planning, o);
  }
  show(tx->planning, run(tx->planning, cleaning().schedule.value_or(false) ? "schedule/off" : "schedule/on"));
}

bool fromOutside() {
  const auto tells = [](const std::string& what) { return starts(what, "routes/") || starts(what, "schedule/") || starts(what, "answer/") || what == "stop"; };
  const auto running = robot::seen().machine.running;
  const bool now = running && tells(running->what);
  if (now) {
    buttons::wake();
    follow(titleOf(running->what), running->what, [what = running->what] {
      const auto running = robot::seen().machine.running;
      return !running || running->what != what;
    });
    for (int i = 0; i < 50 && robot::did().count == told; i++) delay(10);   // its answer comes right after it
  }
  const robot::Did did = robot::did();
  if (did.count == std::exchange(told, did.count) || !tells(did.what)) return now;
  buttons::wake();
  show(titleOf(did.what), {did.answer, did.ms});
  return true;
}

// ---- driving by hand

/** The robot's panel, kept in sight: as long as it is, the robot stays ours. */
class Panel {
 public:
  /** Whether it shows something else than before. */
  bool changed() {
    if (!asked_->there()) return false;
    const Json now = asked_->answer().body;
    asked_ = std::make_unique<Asked>("GET", "panel?wait=20&tag=" + now["tag"].str());
    const std::string before = manual.dump() + charger.dump();
    connected = now["connected"].isTrue();
    manual = now["manual"];
    charger = now["charger"];
    return manual.dump() + charger.dump() != before;
  }
  bool connected = true;
  Json manual, charger;   // null: that is not what it shows

 private:
  std::unique_ptr<Asked> asked_ = std::make_unique<Asked>("GET", "panel");
};

/** Left and right a tap each for a motor, middle for the direction, or held to drive. Right held: onto the
 *  charger, where left and right choose its side and middle held approaches it. Left held, or two minutes
 *  without a button: done. */
static Outcome drive() {
  Panel panel;
  uint32_t since[3] = {0, 0, 0};   // a button is down
  uint32_t used = millis(), told = 0, gone = 0;
  bool driving = false;
  const auto draw = [&] {
    if (!panel.charger.isNull()) screens::charger(panel.charger, driving);
    else if (!panel.manual.isNull()) screens::manual(panel.manual, driving);
  };
  for (;; delay(10)) {
    buttons::read();
    const uint32_t now = millis();
    for (int i = 0; i < 3; i++)
      if (buttons::all[i]->wasPressed()) since[i] = used = now;
    // It drives for as long as it is told so again and again (every key is let go after a second without),
    // and for two minutes at most.
    const bool held = since[1] && buttons::all[1]->isPressed() && now - since[1] >= screens::kDriveAfterMs && now - since[1] < kIdleMs;
    if (held && now - told >= 300) {
      Asked("POST", "panel/startStop/down");
      told = now;
    }
    if (held != driving) {
      if (!held) Asked("POST", "panel/startStop/up");   // before anything else
      driving = held;
      if (!held) since[1] = 0, used = now;
      draw();
    }
    if (panel.changed()) draw();
    if (!panel.manual.isNull() || !panel.charger.isNull()) gone = 0;
    else if (!gone) gone = now | 1;
    if (gone && now - gone > 1500) return panel.connected ? run(tx->manual, "manual/off") : Outcome{{502, Json::object({{"error", "unreachable"}})}};
    if (driving) continue;
    if (now - used > kIdleMs || buttons::held(0, since[0])) return run(tx->manual, "manual/off");
    const bool charger = !panel.charger.isNull();
    if (!charger && buttons::held(2, since[2])) {
      screens::busy(tx->charger, tx->pleaseWait);
      const Asked asked("POST", "manual/charger");
      while (!asked.there()) delay(10);
      if (asked.answer().status != 200) {
        run(tx->manual, "manual/off");
        return {asked.answer()};
      }
      since[2] = 0;
      used = millis();
    }
    for (int i = 0; i < 3; i++) {
      if (!since[i] || !buttons::all[i]->wasReleased()) continue;
      since[i] = 0;
      if (!charger || i != 1) Asked("POST", "panel/soft" + std::to_string(i + 1));
    }
  }
}

void manual() {
  const Outcome on = run(tx->manual, "manual/on");
  show(tx->manual, on.good() ? drive() : on);
}

}  // namespace commands
