// The robot's own routes, step by step, as its route editor (Routes, "Route wijzigen") shows them. It is gone
// through as a person would: Up, Down, Enter and Esc, and no soft key, as those insert and delete there. Enter
// is never pressed within a step: that would change it. What each page is, is told by its words, which are only
// known in Dutch, as a wrong row of that menu does something else to the routes: of another robot nothing is read.
#include <algorithm>
#include <cctype>
#include <cstdlib>

#include "DiscoveryRobot.h"

namespace discovery {
namespace {

constexpr int kFreeMs = 6 * 60000;   // the schedule is off meanwhile: not when a run begins within this time
constexpr int kMaxRoutes = 60, kMaxSteps = 250;

/** Without the robot's own signs (more above, more below) and the spaces around it. */
std::string clean(std::string s) {
  for (char& c : s)
    if ((unsigned char)c < ' ') c = ' ';
  const size_t from = s.find_first_not_of(' ');
  return from == std::string::npos ? "" : s.substr(from, s.find_last_not_of(' ') - from + 1);
}

std::string title(const Screen& s) {
  const auto lines = s.lines();
  return lines.empty() ? "" : clean(lines.front());
}
std::string selected(const Screen& s) { return clean(s.highlighted()); }

/** The number that [text] ends with after [before] ("Route  12"); -1 for any other text. */
int numbered(const std::string& text, const std::string& before) {
  if (text.compare(0, before.size(), before) != 0) return -1;
  const std::string rest = clean(text.substr(before.size()));
  return rest.empty() || rest.size() > 3 || !std::all_of(rest.begin(), rest.end(), [](unsigned char c) { return isdigit(c); }) ? -1 : std::atoi(rest.c_str());
}

/** "WANDVOLG_DST": as steps are called. */
bool isType(const std::string& s) {
  return s.size() >= 4 && std::all_of(s.begin(), s.end(), [](unsigned char c) { return isupper(c) || c == '_'; });
}

/** A row in the list of steps, "12 HOEK", or the title of a step, "HOEK 12" ([after]). */
struct Named { int nr = -1; std::string type; };
Named named(const std::string& text, bool after) {
  const size_t space = after ? text.find_last_of(' ') : text.find(' ');
  if (space == std::string::npos) return {};
  std::string nr = text.substr(0, space), type = clean(text.substr(space));
  if (after) std::swap(nr, type);
  nr = clean(nr);
  type = clean(type);
  const int n = numbered(nr, "");
  return n < 0 || !isType(type) ? Named{} : Named{n, type};
}

int listedRoute(const Screen& s) { return title(s) == "Route wijzigen" ? numbered(selected(s), "Route ") : -1; }
bool inRoute(const Screen& s, int route) { return numbered(title(s), "ROUTE:") == route; }
bool inStep(const Screen& s, int nr) { return named(title(s), true).nr == nr && s.lines().size() > 1; }

/** False when a value of it cannot be read. [open]: it does not tell its distance ("Rit : e"). */
bool parse(const Screen& s, RouteStep& step, bool& open) {
  open = false;
  step.side = step.type.find("_L_") != std::string::npos ? 'L' : step.type.find("_R_") != std::string::npos ? 'R' : 0;   // "ULTRA_L_DST" has no row for it
  const auto lines = s.lines();
  for (size_t i = 1; i < lines.size(); i++) {
    const std::string line = clean(lines[i]);
    const size_t colon = line.find(':');
    if (colon == std::string::npos) continue;
    const std::string label = clean(line.substr(0, colon));
    std::string value = clean(line.substr(colon + 1));
    value = value.substr(0, value.find_first_of(" <"));
    if (value.empty()) continue;
    if (label == "Zijde") {
      if (value[0] == 'L' || value[0] == 'R') step.side = value[0];
      continue;
    }
    std::optional<double>* const into = label == "Rit" ? &step.distance : label == "Hoek" ? &step.angle : label == "Straal" ? &step.radius : label == "Ultra" ? &step.wall
                                        : label == "Gyro.S" ? &step.gyro : label == "Back" || label == "BckDst" ? &step.back : nullptr;
    if (!into) continue;
    char* end = nullptr;
    const double number = std::strtod(value.c_str(), &end);
    if (*end == 0) *into = number;
    else if (label == "Rit") open = true;
    else return false;
  }
  return true;
}

}  // namespace

/** Its pages from the menu Routes on: only from there Esc is pressed on a screen with words above the soft keys. */
bool Robot::inEditor() const {
  const std::string t = title(screen);
  return !screen.isHome() && !screen.isMainMenu() &&
         (t == "Routes" || t == "Route wijzigen" || t == "MELDING" || numbered(t, "ROUTE:") >= 0 || named(t, true).nr >= 0);
}

/** On the home screen: it does not drive, and no run begins soon. */
bool Robot::isFree() {
  const Status s = status();
  if (!screen.isHome() || s.step >= 0) return false;
  const auto seconds = [](const std::string& t) {
    int h, m, sec;
    return t.size() == 8 && std::sscanf(t.c_str(), "%2d:%2d:%2d", &h, &m, &sec) == 3 ? h * 3600 + m * 60 + sec : -1;
  };
  static constexpr int kDay = 24 * 3600;
  const int now = seconds(s.clock), next = seconds(s.nextRun);
  return now < 0 || next < 0 || (next - now + kDay) % kDay * 1000 >= kFreeMs;
}

bool Robot::toRow(const std::string& row) {
  waitUntil([](const Screen& s) { return s.highlightedRow() >= 0; }, 2000);
  bool down = true, turned = false;
  for (int i = 0; i < 30; i++) {
    const std::string at = selected(screen);
    if (at == row) return true;
    if (at.empty()) return false;
    int here = -1, there = -1;   // of those that are shown; one that is not is looked for downwards first
    const auto lines = screen.lines();
    for (size_t n = screen.isMainMenu() ? 0 : 1; n < lines.size(); n++) {
      if (clean(lines[n]) == at) here = (int)n;
      if (clean(lines[n]) == row) there = (int)n;
    }
    if (there >= 0) down = there > here;
    if (tap(down ? Key::Down : Key::Up, [&at](const Screen& s) { return !selected(s).empty() && selected(s) != at; }, 1500)) continue;
    if (turned || !t_.linkUp()) return false;
    turned = true;
    down = !down;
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

/** Home, the schedule off, and into the list of routes to change. */
Result Robot::toRouteList() {
  const auto lost = [this] { return fail(Result::Unexpected, "De lijst met routes kwam niet.", "The list of routes did not come."); };
  Result r = goHome();
  if (r != Result::Ok) return r;
  if (!isFree()) return fail(Result::Busy, "De robot rijdt, of er begint zo een rit. Probeer het daarna.", "The robot is driving, or a run begins soon. Try it after that.");
  if (screen.schedule() == 1 && (r = switchSchedule(false)) != Result::Ok) return r;
  if (!tap(Key::Back, [](const Screen& s) { return s.isMainMenu(); }) || !toRow("Routes")) return lost();
  editing_ = true;
  if (!tap(Key::Enter, [](const Screen& s) { return title(s) == "Routes" && s.highlightedRow() >= 0; }) || !toRow("Route wijzigen")) return lost();
  if (!tapOnce(Key::Enter, [](const Screen& s) {
        const auto lines = s.lines();
        return title(s) == "Route wijzigen" && selected(s) == "Route wijzigen" && std::any_of(lines.begin(), lines.end(), [](const std::string& l) { return clean(l) == "Reset wijzigen"; });
      }, 8000)) return lost();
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

/** [there]: false when the robot does not have it, or nothing in it. */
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
  if (!tapOnce(Key::Enter, [](const Screen& s) { return title(s) == "MELDING"; }, 8000)) return unread("de route ging niet open.", "it did not open.");
  if (!tapOnce(Key::Enter, [route](const Screen& s) { return inRoute(s, route) && named(selected(s), false).nr == 1; }, 8000))
    return inRoute(screen, route) && screen.highlightedRow() < 0 ? Result::Ok : unread("de stappen kwamen niet.", "its steps did not come.");
  there = true;
  while ((int)steps.size() < kMaxSteps) {
    const Named row = named(selected(screen), false);
    if (row.nr != (int)steps.size() + 1) return unread("onleesbare stap.", "a step that cannot be read.");
    if (cancelNow()) return Result::Cancelled;
    at(row.nr);
    RouteStep step;
    step.type = row.type;
    if (row.type.compare(0, 5, "LADER") == 0) {   // that ends every route
      steps.push_back(step);
      break;
    }
    if (!tapOnce(Key::Enter, [&row](const Screen& s) { return inStep(s, row.nr); }, 8000)) return unread("een stap ging niet open.", "a step did not open.");
    bool open = false, read = parse(screen, step, open);
    for (int i = 0; i < 2 && (open || !read); i++) {   // the last of it may still be on its way
      idle(600);
      if (inStep(screen, row.nr)) read = parse(screen, step, open);
    }
    if (!read || !inStep(screen, row.nr)) return unread("stap " + std::to_string(row.nr) + " is onleesbaar.", "step " + std::to_string(row.nr) + " cannot be read.");
    steps.push_back(step);
    if (!tap(Key::Back, [&](const Screen& s) { return inRoute(s, route) && named(selected(s), false).nr == row.nr; })) return unread("onverwacht scherm.", "an unexpected screen.");
    // below the last step nothing is selected any more
    if (!tap(Key::Down, [&](const Screen& s) { return inRoute(s, route) && (selected(s).empty() || named(selected(s), false).nr == row.nr + 1); })) return unread("onverwacht scherm.", "an unexpected screen.");
    if (selected(screen).empty()) break;
  }
  return Result::Ok;
}

Result Robot::readSteps(std::vector<int> wanted, const std::vector<int>& known) {
  Result r = goHome();
  if (r != Result::Ok) return r;
  if (screen.language() != "nl")
    return fail(Result::Busy, "Routes uitlezen kan alleen bij een robot die in het Nederlands staat. Er is niets ingedrukt.", "Routes can only be read from a robot that is set to Dutch. Nothing was pressed.");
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
