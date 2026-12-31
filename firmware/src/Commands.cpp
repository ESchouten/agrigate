#include "Commands.h"

#include <Arduino.h>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

#include "Buttons.h"
#include "Menus.h"
#include "Robot.h"
#include "Screens.h"

using agrigate::Answer;
using agrigate::Ended;
using agrigate::Json;
using agrigate::Running;

namespace commands {

static constexpr uint32_t kIdleMs = 120000;   // a question or driving by hand is over after this long without a button

static bool starts(const std::string& what, const char* with) { return what.rfind(with, 0) == 0; }

/** Whether to finish the route that was stopped. */
static bool asks() { return !robot::seen().machine.asks.empty(); }

/** Nothing as long as that was not seen. */
static std::optional<bool> scheduled() {
  const auto driving = robot::seen().machine.driving;
  return driving ? driving->schedule : std::nullopt;
}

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
  if (what == "routes/steps/read") return tx::readingRoutes;
  if (what == "routes/steps/change") return tx::changingRoute;
  if (starts(what, "routes/") && what != "routes/read") {
    const char letter = (char)toupper(what[7]);
    const std::string name = screens::routeName(robot::seen(), letter);
    return name.empty() ? tx::route + " " + letter : name;
  }
  return starts(what, "manual/") ? tx::manual : starts(what, "schedule/") || what == "refresh" ? tx::schedule : tx::route;
}

/** The [step] of [what] that is taken now, in words. */
static const tx::Text& inWords(const std::string& step, const std::string& what) {
  static const struct { const char* step; const tx::Text& text; } steps[] = {
      {"connect", tx::connecting}, {"logIn", tx::checkingPin}, {"read", tx::readingStatus}, {"scheduleOff", tx::pausingSchedule},
      {"scheduleOn", tx::resumingSchedule}, {"menu", tx::openingRouteMenu}, {"select", tx::choosingRoute}, {"start", tx::pressingStart},
      {"answer", tx::answeringQuestion}, {"stop", tx::stopping}, {"manual", tx::safetyYes}, {"charger", tx::charger}, {"change", tx::changingRoute}, {"steps", tx::readingRoutes}};
  if (starts(what, "schedule/") && starts(step, "schedule")) return tx::switchingSchedule;
  for (const auto& s : steps)
    if (step == s.step) return s.text;
  return tx::finishing;
}

static void drawProgress(const Running& now, bool cancellable, bool cancelling) {
  std::string text = tx::finishing;
  const std::string step = now.done < now.steps.size() ? now.steps[now.done] : "";
  if (cancelling) text = tx::cancelling;
  else if (now.progress) text = (step == "steps" ? tx::readingRoutes : tx::syncing) + " " + std::to_string((int)*now.progress) + "%";
  else if (!step.empty()) text = inWords(step, now.what);
  const bool stops = now.what == "stop";
  screens::progress(stops ? tx::stopping : titleOf(now.what), text, (int)now.done, (int)now.steps.size(), cancellable);
}

/** Shows how [what] goes until [over]. */
static void follow(const std::string& what, const std::function<bool()>& over) {
  Running now{what, {"connect"}, 0, std::nullopt, true};   // until its turn comes, after the robot's own read
  std::string shown;
  bool cancel = false, told = false;
  while (!over()) {
    const auto running = robot::seen().machine.running;
    const bool itsTurn = running && running->what == what;
    if (itsTurn) now = *running;
    const bool cancellable = !cancel && now.cancellable && what != "stop";   // somebody in a hurry presses that twice
    if (cancel && !told && itsTurn) {
      told = true;
      if (now.cancellable) Asked("POST", "cancel");
    }
    const std::string text = json(now).dump() + (cancel ? "c" : "");
    if (text != std::exchange(shown, text)) drawProgress(now, cancellable, cancel);
    for (int i = 0; i < 5; i++) {
      delay(10);
      buttons::read();
      if (cancel || !buttons::pressed() || !cancellable) continue;
      cancel = true;
      beep(Tone::Heard);
    }
  }
}

// ---- what came of it

struct Outcome {
  Ended ended;   // of nothing: there is nothing to tell
  uint32_t ms = 0;   // it took; 0: that was not seen
  bool good() const { return ended.error.empty() && !ended.what.empty(); }
};

static Outcome outcome(const std::string& what, const Answer& a, uint32_t ms = 0) {
  return {{what, a.body["done"].str(), a.body["error"].str(), a.body["message"].str()}, ms};
}

/** When the robot's last command ended, whoever gave it. */
static int64_t lastEnd() {
  const auto last = robot::seen().machine.lastCommand;
  return last ? last->at : 0;
}
static int64_t told = 0;   // of [lastEnd]: that was on the screen

/** Asks it, and shows how it goes. A PIN that the robot refuses is asked for, once. */
static Outcome run(const std::string& what) {
  for (bool first = true;; first = false) {
    const uint32_t t0 = millis();
    const Asked asked("POST", what);
    follow(what, [&asked] { return asked.there(); });
    told = lastEnd();
    const Outcome o = outcome(what, asked.answer(), millis() - t0);
    if (!first || o.ended.error != "loginRejected") return o;
    beep(Tone::Wrong);
    if (!menus::pin(tx::pinRejected)) return {};
  }
}

static screens::Note last;
static uint32_t lastAt = 0;

screens::Note news() {
  if (millis() - lastAt > (last.good ? buttons::kNewsMs : 3600000)) last = {};
  return last;
}

static void note(const std::string& text, bool good, const std::string& about = "") {
  last = {about, text, good};
  lastAt = millis();
}

/** " in 0,8 s" */
static std::string inSeconds(uint32_t ms) {
  const uint32_t tenths = (ms + 50) / 100;
  return ms ? " in " + std::to_string(tenths / 10) + (tx::dutch ? "," : ".") + std::to_string(tenths % 10) + " s" : "";
}

/** Until a button closes the screen, its time is over, or an app tells the robot something else. */
static void stay() {
  for (const uint32_t t0 = millis(); millis() - t0 < buttons::kNewsMs;) {
    if (buttons::wait(100)) return;
    const auto running = robot::seen().machine.running;
    if ((running && running->what != "refresh") || lastEnd() != told) return;
  }
}

/** A command that worked, in a line on the home screen. */
static std::string inWords(const Outcome& o) {
  const std::string& done = o.ended.done;
  if (done == "started") return tx::started + inSeconds(o.ms);
  if (done == "continued") return tx::routeContinues;
  if (done == "ended") return tx::routeCancelled;
  if (done == "manualOff") return tx::manualDone;
  if (starts(done, "schedule")) return tx::done + inSeconds(o.ms);
  return "";
}

static void tell(const Outcome& o) {
  const std::string &what = o.ended.what, &error = o.ended.error;
  if (what.empty()) return;
  if (o.good() || error == "cancelled") {
    note(o.good() ? inWords(o) : tx::cancelled, true, o.ended.done == "started" ? titleOf(what) : "");
    return beep(o.good() ? Tone::Good : Tone::Heard);
  }
  const bool stopping = what == "stop";
  if (stopping && error == "busy" && robot::seen().machine.state != agrigate::State::Working) {   // it was there already
    note(tx::drivesNoMore, true);
    return beep(Tone::Heard);
  }
  note(tx::failed, false, titleOf(what));
  beep(Tone::Wrong);
  if (error == "unreachable") screens::failed(tx::noLink, stopping ? tx::stopItThere : tx::noLinkWhy);
  else if (error == "loginRejected") screens::failed(tx::pinRefused, tx::pinRefusedWhy);
  else if (error == "noConfirmation") screens::failed(tx::unsure, tx::checkTheRobot);
  else screens::failed(error == "busy" ? tx::robotBusy : tx::unexpected, o.ended.message);
  stay();
}

// ---- the commands

/** After a stop the robot asks whether to finish the route: the person's answer goes to the robot as it is, and
 *  without one the question stays there: yes drives on. */
static void finishRoute() {
  if (!asks()) return;
  screens::finishRoute();
  for (const uint32_t t0 = millis(); millis() - t0 < kIdleMs && asks(); delay(10)) {
    const int pressed = buttons::pressedOn(t0);
    if (pressed == 1) return;
    if (pressed < 0) continue;
    return tell(run(pressed == 0 ? "answer/yes" : "answer/no"));
  }
}

/** Does [what], and shows what comes of it; or what the robot asks then. */
static void carryOut(const std::string& what) {
  const Outcome o = run(what);
  if (o.ended.done != "stopped") return tell(o);
  beep(Tone::Asks);
  note("", true);
  finishRoute();
}

void route(char letter) { carryOut(std::string("routes/") + letter + "/button"); }

void stop() { carryOut("stop"); }

void answer() {
  const Outcome o = run("refresh");
  if (!o.good()) return tell(o);
  finishRoute();
}

void schedule() {
  if (!scheduled()) {   // what there is to change
    const Outcome o = run("refresh");
    if (!o.good()) return tell(o);
  }
  carryOut(scheduled().value_or(false) ? "schedule/off" : "schedule/on");
}

bool fromOutside() {
  const auto tells = [](const std::string& what) { return starts(what, "routes/") || starts(what, "schedule/") || starts(what, "answer/") || what == "stop"; };
  const auto running = robot::seen().machine.running;
  const bool now = running && tells(running->what);
  const uint32_t t0 = millis();
  if (now) {
    buttons::wake();
    follow(running->what, [what = running->what] {
      const auto running = robot::seen().machine.running;
      return !running || running->what != what;
    });
  }
  const auto last = robot::seen().machine.lastCommand;
  if (!last || last->at == std::exchange(told, last->at) || !tells(last->what)) return now;
  buttons::wake();
  tell({*last, now ? millis() - t0 : 0});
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
    open = now["state"].str() == "open";
    manual = now["manual"];
    charger = now["charger"];
    return manual.dump() + charger.dump() != before;
  }
  bool open = true;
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
  uint32_t used = millis(), told = 0;
  std::optional<uint32_t> gone;
  bool driving = false;
  const auto draw = [&] {
    if (!panel.charger.isNull()) screens::charger(panel.charger, driving);
    else if (!panel.manual.isNull()) screens::manual(panel.manual, driving);
  };
  for (;; delay(10)) {
    buttons::read();
    const uint32_t now = millis();
    for (int i = 0; i < 3; i++)
      if (buttons::at(i).wasPressed()) since[i] = used = now;
    // It drives for as long as it is told so again and again (every key is let go after a second without),
    // and for two minutes at most.
    const bool held = since[1] && buttons::at(1).isPressed() && now - since[1] >= screens::kDriveAfterMs && now - since[1] < kIdleMs;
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
    if (!panel.manual.isNull() || !panel.charger.isNull()) gone.reset();
    else if (!gone) gone = now;
    if (gone && now - *gone > 1500) return panel.open ? run("manual/off") : Outcome{{"manual/off", "", "unreachable", ""}};
    if (driving) continue;
    if (now - used > kIdleMs || buttons::held(0, since[0])) return run("manual/off");
    const bool charger = !panel.charger.isNull();
    if (!charger && buttons::held(2, since[2])) {
      screens::busy(tx::pleaseWait);
      const Asked asked("POST", "manual/charger");
      while (!asked.there()) delay(10);
      if (asked.answer().status != 200) {
        run("manual/off");
        return outcome("manual/charger", asked.answer());
      }
      since[2] = 0;
      used = millis();
    }
    for (int i = 0; i < 3; i++) {
      if (!since[i] || !buttons::at(i).wasReleased()) continue;
      since[i] = 0;
      if (!charger || i != 1) Asked("POST", "panel/soft" + std::to_string(i + 1));
    }
  }
}

void manual() {
  const Outcome on = run("manual/on");
  tell(on.good() ? drive() : on);
}

}  // namespace commands
