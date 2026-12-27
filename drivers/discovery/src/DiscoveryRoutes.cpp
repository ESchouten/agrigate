// The robot's own routes, step by step, as its route editor (Routes, "Route wijzigen") shows them. It is gone
// through as a person would: Up, Down, Enter and Esc, and no soft key, as those insert and delete there. Enter
// is never pressed within a step: that would change it. Every page is known by its layout and by the one before
// it, whatever the robot's language (../PROTOCOL.md, "Its own routes, step by step").
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "DiscoveryRobot.h"

namespace discovery {
namespace {

constexpr int kFreeMs = 6 * 60000;   // the schedule is off meanwhile: not when a run begins within this time
constexpr int kMaxRoutes = 60, kMaxSteps = 250;
constexpr int kRoutes = 1, kChange = 9;             // the row of "Routes" in the main menu, and of "Route wijzigen" in that one
constexpr char kMoreAbove = 30, kMoreBelow = 31;    // the robot's signs for that, in the first and the last row of a list

/** Without the robot's own signs and the spaces around it. */
std::string clean(std::string s) {
  for (char& c : s)
    if ((unsigned char)c < ' ') c = ' ';
  const size_t from = s.find_first_not_of(' ');
  return from == std::string::npos ? "" : s.substr(from, s.find_last_not_of(' ') - from + 1);
}

std::string title(const Screen& s) {
  const auto rows = s.rows();
  return rows.empty() || rows.front().first >= 4 ? "" : clean(rows.front().second);
}
std::string selected(const Screen& s) { return clean(s.highlighted()); }

/** What is between the title and the soft keys, from the top. */
std::vector<std::string> body(const Screen& s) {
  std::vector<std::string> all;
  for (const auto& [y, text] : s.rows())
    if (std::string row = clean(text); y >= 4 && y < 52 && !row.empty()) all.push_back(std::move(row));
  return all;
}

/** A text with a number behind it ("Route  12", "ROUTE:  4", "HOEK 3"), or before it ("3  HOEK"). */
struct Numbered { int nr = -1; std::string text; };
Numbered numbered(const std::string& s, bool before = false) {
  size_t n = 0;
  while (n < s.size() && isdigit((unsigned char)(before ? s[n] : s[s.size() - 1 - n]))) n++;
  if (n == 0 || n > 3 || n == s.size()) return {};
  const size_t cut = before ? n : s.size() - n;
  const std::string first = s.substr(0, cut), rest = s.substr(cut);
  return {std::atoi((before ? first : rest).c_str()), clean(before ? rest : first)};
}

/** The selected one in the list of routes: rows that are all the same word with a number. -1: on any other page. */
int listedRoute(const Screen& s) {
  const auto rows = body(s);
  const std::string word = rows.empty() ? "" : numbered(rows.front()).text;
  const bool all = std::all_of(rows.begin(), rows.end(), [&word](const std::string& row) { return numbered(row).text == word; });
  return word.empty() || !all ? -1 : numbered(selected(s)).nr;
}

/** A title and words, with nothing to choose. */
bool isNotice(const Screen& s) {
  return !title(s).empty() && numbered(title(s)).nr < 0 && !body(s).empty() && s.highlightedRow() < 0 && !s.isHome() && !s.isDriving() && !s.isQuestion() && !s.isStopQuestion();
}

/** What the page of a step tells. False when a value of it cannot be read. [open]: it does not tell its distance
 *  ("Rit : e"). The words of a robot differ by language; the codes in the name of a step (_DST: so far, _END: until it
 *  bumps, _L_) and Ultra, Gyro and Back are not translated in Dutch either, so they are taken to be the same in all. */
bool parse(const Screen& s, RouteStep& step, bool& open) {
  step = {RouteStep::Kind::Other, step.type};
  open = false;
  const auto coded = [name = "_" + step.type + "_"](const char* code) { return name.find("_" + std::string(code) + "_") != std::string::npos; };
  step.untilBump = coded("END") || coded("EIND");
  step.side = coded("L") ? 'L' : coded("R") ? 'R' : 0;   // "ULTRA_L_DST" has no row for it
  std::vector<std::optional<double>> own;   // in words of the language: the distance, or the angle and the radius of a corner
  for (const std::string& row : body(s)) {
    const size_t colon = row.find(':');
    if (colon == std::string::npos) continue;
    const auto is = [&row](const char* label) { return row.compare(0, strlen(label), label) == 0; };
    std::string value = clean(row.substr(colon + 1));
    value = value.substr(0, value.find_first_of(" <"));
    if (value.empty()) continue;
    if (value == "L" || value == "R") {
      step.side = value[0];
      continue;
    }
    char* end = nullptr;
    std::optional<double> number = std::strtod(value.c_str(), &end);
    if (*end) number.reset();
    std::optional<double>* const into = is("Ultra") ? &step.wall : is("Gyro") ? &step.gyro : is("Back") || is("Bck") ? &step.back : nullptr;
    if (!into) own.push_back(number);
    else if (number) *into = number;
    else return false;
  }
  const bool drives = step.untilBump || coded("DST"), corner = own.size() == 2;
  if (own.size() > 2 || (corner && !own[0])) return false;
  if (corner) {
    step.angle = own[0];
    step.radius = own[1];
    step.kind = RouteStep::Kind::Corner;
  } else if (drives) {
    step.kind = step.wall ? RouteStep::Kind::AlongWall : step.side ? RouteStep::Kind::FollowWall : RouteStep::Kind::Straight;
  } else if (step.side || step.back) {
    step.kind = RouteStep::Kind::Water;
  }
  if (own.size() == 1 && step.kind != RouteStep::Kind::Other) {
    step.distance = own[0];
    open = !own[0];
  }
  return true;
}

}  // namespace

/** On one of its pages, or a notice between them: only there Esc is pressed on a screen with words above all soft keys. */
bool Robot::inEditor() const {
  if (title(screen).empty() || screen.isHome() || screen.isRouteMenu() || screen.isManual() || screen.isDriving()) return false;
  return numbered(title(screen)).nr >= 0 || !(screen.isQuestion() || screen.isStopQuestion());
}

/** Whether it does not drive and no run begins soon. The home screen tells: from any other, as it told the last time. */
bool Robot::isFree() {
  static constexpr int kDay = 24 * 3600;
  if (screen.isHome()) {
    const Status s = status();
    const auto seconds = [](const std::string& t) {
      int h, m, sec;
      return t.size() == 8 && std::sscanf(t.c_str(), "%2d:%2d:%2d", &h, &m, &sec) == 3 ? h * 3600 + m * 60 + sec : -1;
    };
    const int now = seconds(s.clock), next = seconds(s.nextRun);
    const int wait = s.step >= 0 ? 0 : now < 0 || next < 0 ? kDay : (next - now + kDay) % kDay;
    freeUntil_ = t_.now() + (uint32_t)wait * 1000 - kFreeMs;
  }
  return (int32_t)(freeUntil_ - t_.now()) >= 0;
}

/** To the row [nr] of a list or of the main menu, 0 for the first. */
bool Robot::toRow(int nr) {
  waitUntil([](const Screen& s) { return s.highlightedRow() >= 0; }, 2000);
  for (int i = 0, at = -1; i < 40 && screen.highlightedRow() >= 0; i++) {   // at -1: there are more above, how many is not known
    if (screen.row(screen.topRow()).find(kMoreAbove) == std::string::npos) at = (screen.highlightedRow() - screen.topRow()) / 8;
    if (at == nr) return true;
    const int by = at < 0 || at > nr ? -1 : 1;
    if (!tap(by > 0 ? Key::Down : Key::Up, [y = screen.highlightedRow(), was = selected(screen)](const Screen& s) { return s.highlightedRow() >= 0 && (s.highlightedRow() != y || selected(s) != was); }, 1500)) return false;
    if (at >= 0) at += by;
  }
  return false;
}

/** Once: a second Enter that the robot takes for the next page does something else there. */
bool Robot::tapOnce(Key k, const Pred& until, uint32_t ms) {
  t_.write(key(Press::Down, k));
  t_.pump(80);
  t_.write(key(Press::Up, k));
  waitUntil(until, ms);
  settle(until);
  return until(screen);
}

/** Into the list of routes to change, unless it is still there: home, the schedule off, and through the menus. */
Result Robot::toRouteList() {
  const auto lost = [this] { return fail(Result::Unexpected, "De lijst met routes kwam niet.", "The list of routes did not come."); };
  const bool there = editing_ && listedRoute(screen) >= 0;
  Result r = there ? Result::Ok : goHome();
  if (r != Result::Ok) return r;
  if (!isFree()) return fail(Result::Busy, "De robot rijdt, of er begint zo een rit. Probeer het daarna.", "The robot is driving, or a run begins soon. Try it after that.");
  if (there) return Result::Ok;
  if (screen.schedule() == 1 && (r = switchSchedule(false)) != Result::Ok) return r;
  if (!tap(Key::Back, [](const Screen& s) { return s.isMainMenu(); }) || !toRow(kRoutes)) return lost();
  editing_ = true;
  if (!tap(Key::Enter, [](const Screen& s) { return !title(s).empty() && s.highlightedRow() >= 0; }) || !toRow(kChange)) return lost();
  // to change one, or to take that back: no other page has two rows, of which the first is called as the row that led there
  if (!tapOnce(Key::Enter, [name = selected(screen)](const Screen& s) { return body(s).size() == 2 && body(s).front() == name && selected(s) == name; }, 8000)) return lost();
  return tapOnce(Key::Enter, [](const Screen& s) { return listedRoute(s) >= 0; }, 8000) ? Result::Ok : lost();
}

/** To the next route in that list; false at its end. */
bool Robot::nextRoute(bool down) {
  const int at = listedRoute(screen);
  return tap(down ? Key::Down : Key::Up, [at](const Screen& s) { return listedRoute(s) >= 0 && listedRoute(s) != at; }, 1500) &&
         (down ? listedRoute(screen) > at : listedRoute(screen) < at);   // not round to the other end
}

Result Robot::listRoutes(std::vector<int>& all) {
  all.clear();
  const Result r = toRouteList();
  if (r != Result::Ok) return r;
  onStep(Step::Menu);
  for (int i = 0; i < kMaxRoutes && !cancelNow() && nextRoute(false); i++) {}
  if (listedRoute(screen) < 0) return fail(Result::Unexpected, "De lijst met routes kon niet gelezen worden.", "The list of routes could not be read.");
  do all.push_back(listedRoute(screen));
  while ((int)all.size() < kMaxRoutes && !cancelNow() && nextRoute(true));
  return t_.linkUp() ? Result::Ok : fail(Result::Unexpected, "", "");
}

/** [there]: false when the robot does not have it, or nothing in it. It ends in the list of routes, for the next one. */
Result Robot::readRoute(int route, std::vector<RouteStep>& steps, bool& there, const std::function<void(int)>& at) {
  steps.clear();
  there = false;
  const auto unread = [this, route](const std::string& nl, const std::string& en) {
    return fail(Result::Unexpected, ("Route " + std::to_string(route) + ": " + nl).c_str(), ("Route " + std::to_string(route) + ": " + en).c_str());
  };
  const Result r = toRouteList();
  if (r != Result::Ok) return r;
  for (int i = 0; i < kMaxRoutes && listedRoute(screen) != route; i++) {
    const bool down = listedRoute(screen) < route;
    if (cancelNow()) return Result::Cancelled;
    if (!nextRoute(down) || (down ? listedRoute(screen) > route : listedRoute(screen) < route)) return t_.linkUp() ? Result::Ok : fail(Result::Unexpected, "", "");
  }
  // it says first in which units it tells it all
  if (!tapOnce(Key::Enter, isNotice, 8000)) return unread("de route ging niet open.", "it did not open.");
  if (!tapOnce(Key::Enter, [route](const Screen& s) { return numbered(title(s)).nr == route && numbered(selected(s), true).nr == 1; }, 8000))
    return numbered(title(screen)).nr == route && screen.highlightedRow() < 0 ? Result::Ok : unread("de stappen kwamen niet.", "its steps did not come.");
  there = true;
  const std::string its = title(screen);
  const auto row = [&its](const Screen& s) { return title(s) == its ? numbered(selected(s), true) : Numbered(); };
  const auto unexpected = [&unread] { return unread("onverwacht scherm.", "an unexpected screen."); };
  // to the next step; false: there is none, below the last one nothing is selected
  const auto down = [&](int nr) -> std::optional<bool> {
    const bool lowest = body(screen).back() == selected(screen) && screen.highlighted().find(kMoreBelow) == std::string::npos;
    if (tap(Key::Down, [&](const Screen& s) { return title(s) == its && (selected(s).empty() || row(s).nr == nr + 1); }, 1500)) return !selected(screen).empty();
    return lowest && row(screen).nr == nr ? std::optional<bool>(false) : std::nullopt;
  };
  for (std::optional<bool> more = true; *more;) {
    const Numbered named = row(screen);
    const int nr = named.nr;
    if (nr != (int)steps.size() + 1 || nr > kMaxSteps) return unread("onleesbare stap.", "a step that cannot be read.");
    if (cancelNow()) return Result::Cancelled;
    at(nr);
    steps.emplace_back();
    RouteStep& step = steps.back();
    step.type = named.text;
    if (!passed_.count(step.type)) {   // Every route ends on the charger, that has nothing to read. A name that others came after is not that.
      if (!(more = down(nr))) return unexpected();
      if (!*more) {
        step.kind = RouteStep::Kind::Charger;
        break;
      }
      passed_.insert(step.type);
      if (!tap(Key::Up, [&](const Screen& s) { return row(s).nr == nr; })) return unexpected();
    }
    const auto inStep = [&its, nr](const Screen& s) { return title(s) != its && numbered(title(s)).nr == nr && !body(s).empty(); };
    if (!tapOnce(Key::Enter, inStep, 8000)) return unread("een stap ging niet open.", "a step did not open.");
    bool open = false, read = parse(screen, step, open);
    for (int i = 0; i < 2 && (open || !read); i++) {   // the last of it may still be on its way
      idle(600);
      if (inStep(screen)) read = parse(screen, step, open);
    }
    if (!read || !inStep(screen)) return unread("stap " + std::to_string(nr) + " is onleesbaar.", "step " + std::to_string(nr) + " cannot be read.");
    if (!tap(Key::Back, [&](const Screen& s) { return row(s).nr == nr; }) || !(more = down(nr))) return unexpected();
  }
  tap(Key::Back, [](const Screen& s) { return listedRoute(s) >= 0; });
  return Result::Ok;
}

Result Robot::readSteps(std::vector<int> wanted, const std::vector<int>& known) {
  Result r = goHome();
  if (r != Result::Ok) return r;
  if (!isFree()) return fail(Result::Busy, "De robot rijdt, of er begint zo een rit. Er is niets ingedrukt.", "The robot is driving, or a run begins soon. Nothing was pressed.");
  const bool wasOn = screen.schedule() == 1;
  const auto ended = [&](Result r) {
    readPercent_ = -1;
    return cancel_ ? putBack(wasOn) : failBack(r, wasOn);
  };
  readPercent_ = 0;
  if (wanted.empty()) {
    r = again([&] { return listRoutes(wanted); }, wasOn);
    if (cancelNow() || r != Result::Ok) return ended(r);
    // one that is known and is not there goes: only when it is not there a second time either
    if (std::any_of(known.begin(), known.end(), [&](int n) { return std::find(wanted.begin(), wanted.end(), n) == wanted.end(); })) {
      std::vector<int> more;
      if ((r = again([&] { return listRoutes(more); }, wasOn)) != Result::Ok || cancelNow()) return ended(r);
      wanted.insert(wanted.end(), more.begin(), more.end());
      std::sort(wanted.begin(), wanted.end());
      wanted.erase(std::unique(wanted.begin(), wanted.end()), wanted.end());
      for (const int n : known)
        if (std::find(wanted.begin(), wanted.end(), n) == wanted.end()) onRoute(n, {});
    }
    // new ones first: there may not be time for all
    std::stable_partition(wanted.begin(), wanted.end(), [&](int n) { return std::find(known.begin(), known.end(), n) == known.end(); });
  } else {
    onStep(Step::Menu);
  }
  std::string unread;
  for (size_t i = 0; i < wanted.size(); i++) {
    std::vector<RouteStep> steps;
    bool there = false;
    const auto at = [&](int nr) { readPercent_ = (int)((i * 20 + (size_t)std::min(nr, 19)) * 100 / (wanted.size() * 20)); };   // of 20 steps, about
    r = again([&] { return readRoute(wanted[i], steps, there, at); }, wasOn);
    if (r == Result::Ok && !there && !cancelNow()) r = again([&] { return readRoute(wanted[i], steps, there, at); }, wasOn);   // looked for twice, too
    if (cancelNow() || !t_.linkUp() || r == Result::Busy) return ended(r);
    if (r == Result::Ok) onRoute(wanted[i], steps);
    else unread += (unread.empty() ? "" : " ") + why_;   // the others can still be read
  }
  readPercent_ = -1;
  onStep(Step::Steps);
  r = restore(wasOn);
  return r != Result::Ok || unread.empty() ? r : fail(Result::Unexpected, unread.c_str(), unread.c_str());
}

}  // namespace discovery
