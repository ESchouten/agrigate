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
  return starts(what, "routes/") ? std::string(tx->route) + " " + what[7] : starts(what, "manual/") ? tx->manual : starts(what, "schedule/") || what == "refresh" ? tx->planning : tx->route;
}

/** Whether a button can still take [what] back: never a stop, which is what somebody in a hurry presses twice. */
static bool cancellable(const std::string& what, const Machine& m) { return what != "stop" && (!m.running || m.running->cancellable); }

/** Draws how far [what] is: the step that comes after the last one it took. */
static void drawProgress(const std::string& what, const Machine& m, bool cancelling) {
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
  screens::progress(what == "stop" ? tx->stopping : titleOf(what), text, done, route ? scheduled ? 8 : 7 : byHand ? scheduled ? 6 : 5 : starts(what, "schedule/") ? 4 : 3,
                    !cancelling && cancellable(what, m), what == "stop");
}

/** Shows how [what] goes until [over]. */
static void follow(const std::string& what, const std::function<bool()>& over) {
  std::string shown;
  bool cancel = false, told = false;
  while (!over()) {
    const Machine m = robot::seen().machine;
    if (cancel && !told && m.running && m.running->what == what) {   // something before it, as the robot's own read, just ends
      told = true;
      if (m.running->cancellable) Asked("POST", "cancel");
    }
    const std::string now = (m.running ? json(*m.running).dump() : "") + (cancel ? "c" : "");
    if (shown.empty() || now != shown) drawProgress(what, m, cancel);
    shown = now + " ";
    for (int i = 0; i < 5; i++) {
      delay(10);
      buttons::read();
      if (cancel || !buttons::pressed() || !cancellable(what, m)) continue;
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
static Outcome run(const std::string& what) {
  for (bool first = true;; first = false) {
    const uint32_t t0 = millis();
    const Asked asked("POST", what);
    follow(what, [&asked] { return asked.there(); });
    told = robot::did().count;
    if (!first || asked.answer().body["error"].str() != "loginRejected") return {asked.answer(), millis() - t0};
    beep(Tone::Wrong);
    if (!menus::pin(tx->pinRejected)) return {{0, {}}};
  }
}

static screens::Note last;
static uint32_t lastAt = 0;

screens::Note news() {
  if (millis() - lastAt > (last.good ? buttons::kNewsMs : 3600000)) last = {};
  return last;
}

static void note(const std::string& text, bool good) {
  last = {text, good};
  lastAt = millis();
}

/** "0,8 s" */
static std::string seconds(uint32_t ms) {
  const uint32_t tenths = (ms + 50) / 100;
  return std::to_string(tenths / 10) + (tx == &kNl ? "," : ".") + std::to_string(tenths % 10) + " s";
}

/** Until a button closes the screen, its time is over, or an app tells the robot something else. */
static void stay() {
  for (const uint32_t t0 = millis(); millis() - t0 < buttons::kNewsMs;) {
    if (buttons::wait(100)) return;
    const auto running = robot::seen().machine.running;
    if ((running && running->what != "refresh") || robot::did().count != told) return;
  }
}

/** What came of [what]. */
static void tell(const std::string& what, const Outcome& o) {
  if (!o.answer.status) return;
  const std::string &done = o.answer.body["done"].str(), &error = o.answer.body["error"].str(), &why = o.answer.body["message"].str();
  if (o.good() || error == "cancelled") {
    note(error == "cancelled"      ? tx->cancelled
         : done == "started"       ? titleOf(what) + " " + tx->startedIn + " " + seconds(o.ms)
         : done == "continued"     ? tx->routeContinues
         : done == "ended"         ? tx->routeCancelled
         : done == "manualOff"     ? tx->manualDone
         : starts(done, "schedule") ? std::string(tx->doneIn) + " " + seconds(o.ms)
                                   : "",
         true);
    return beep(o.good() ? Tone::Good : Tone::Heard);
  }
  const bool stopping = what == "stop";
  if (stopping && error == "busy" && screens::about(robot::seen().machine, 0) != screens::Home::Drives) {   // it was there already
    note(tx->drivesNoMore, true);
    return beep(Tone::Heard);
  }
  note(titleOf(what) + " " + tx->failed, false);
  beep(Tone::Wrong);
  if (error == "unreachable") screens::failed(tx->noLink, stopping ? tx->stopItThere : tx->noLinkWhy);
  else if (error == "loginRejected") screens::failed(tx->pinRefused, tx->pinRefusedWhy);
  else if (error == "noConfirmation") screens::failed(tx->unsure, tx->checkPlanning);
  else screens::failed(error == "busy" ? tx->robotBusy : tx->unexpected, why);
  stay();
}

// ---- the commands

/** After a stop the robot asks whether to finish the route: the person's answer goes to the robot as it is, and
 *  without one the question stays there (Erik 2026-11-11: yes drives on). */
static void finishRoute() {
  if (!cleaning().finishRoute) return;
  screens::finishRoute();
  for (const uint32_t t0 = millis(); millis() - t0 < kIdleMs && cleaning().finishRoute; delay(10)) {
    const int pressed = buttons::pressedOn(t0);
    if (pressed == 1) return;
    if (pressed < 0) continue;
    const char* const answer = pressed == 0 ? "answer/yes" : "answer/no";
    return tell(answer, run(answer));
  }
}

/** Does [what], and shows what comes of it; or what the robot asks then. */
static void carryOut(const std::string& what) {
  const Outcome o = run(what);
  if (o.answer.body["done"].str() != "stopped") return tell(what, o);
  beep(Tone::Asks);
  note("", true);
  finishRoute();
}

void route(char letter) { carryOut(std::string("routes/") + letter + "/button"); }

void stop() { carryOut("stop"); }

void answer() {
  const Outcome o = run("refresh");
  if (!o.good()) return tell("refresh", o);
  finishRoute();
}

void schedule() {
  if (!cleaning().schedule) {   // not seen yet: what there is to change
    const Outcome o = run("refresh");
    if (!o.good()) return tell("refresh", o);
  }
  carryOut(cleaning().schedule.value_or(false) ? "schedule/off" : "schedule/on");
}

bool fromOutside() {
  const auto tells = [](const std::string& what) { return starts(what, "routes/") || starts(what, "schedule/") || starts(what, "answer/") || what == "stop"; };
  const auto running = robot::seen().machine.running;
  const bool now = running && tells(running->what);
  if (now) {
    buttons::wake();
    follow(running->what, [what = running->what] {
      const auto running = robot::seen().machine.running;
      return !running || running->what != what;
    });
    for (int i = 0; i < 50 && robot::did().count == told; i++) delay(10);   // its answer comes right after it
  }
  const robot::Did did = robot::did();
  if (did.count == std::exchange(told, did.count) || !tells(did.what)) return now;
  buttons::wake();
  tell(did.what, {did.answer, did.ms});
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
    if (gone && now - gone > 1500) return panel.connected ? run("manual/off") : Outcome{{502, Json::object({{"error", "unreachable"}})}};
    if (driving) continue;
    if (now - used > kIdleMs || buttons::held(0, since[0])) return run("manual/off");
    const bool charger = !panel.charger.isNull();
    if (!charger && buttons::held(2, since[2])) {
      screens::busy(tx->pleaseWait);
      const Asked asked("POST", "manual/charger");
      while (!asked.there()) delay(10);
      if (asked.answer().status != 200) {
        run("manual/off");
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
  const Outcome on = run("manual/on");
  tell("manual/off", on.good() ? drive() : on);
}

}  // namespace commands
