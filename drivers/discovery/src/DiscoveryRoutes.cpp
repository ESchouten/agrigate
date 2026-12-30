// The robot's own routes, step by step, as its route editor (Routes, "Route wijzigen") shows them. It is gone
// through as a person would: Up, Down, Enter and Esc, and no soft key, as those insert and delete there. Enter
// is never pressed within a step, and other keys only to change how far it goes. Every page is known by its
// layout and by the one before it, whatever the robot's language (../PROTOCOL.md, "Its own routes, step by step").
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "DiscoveryRobot.h"

namespace discovery {
namespace {

constexpr int kFreeMs = 6 * 60000;   // the schedule is off meanwhile: not when a run begins within this time
constexpr int kMaxRoutes = 60, kMaxSteps = 250, kMaxPresses = 250;
constexpr int kRoutes = 1, kChange = 9;             // the row of "Routes" in the main menu, and of "Route wijzigen" in that one
constexpr char kMoreAbove = 30, kMoreBelow = 31;    // the robot's signs for that, in the first and the last row of a list
constexpr char kLeft = 17;                          // its arrow to the left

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

/** The codes in the name of a step: the same in every language of the robot. */
bool coded(const std::string& type, const char* code) { return ("_" + type + "_").find("_" + std::string(code) + "_") != std::string::npos; }
/** Those that go so far, or until it bumps into something: the steps that have a distance to change. */
bool goesSoFar(const std::string& type) { return coded(type, "DST") || coded(type, "END") || coded(type, "EIND"); }

/** A row on the page of a step: a name, a value, and [marked] with a "<" when that is the one that can be changed. */
struct Valued { int y; std::string value; bool marked; };
std::vector<Valued> valued(const Screen& s) {
  std::vector<Valued> all;
  for (const auto& [y, text] : s.rows()) {
    const size_t colon = text.find(':');
    if (y < 4 || y >= 52 || colon == std::string::npos) continue;
    const std::string value = clean(text.substr(colon + 1));
    all.push_back({y, value.substr(0, value.find(' ')), text.back() == '<' || text.back() == kLeft});
  }
  return all;
}

std::optional<double> toNumber(const std::string& value) {
  char* end = nullptr;
  const double n = std::strtod(value.c_str(), &end);
  return end != value.c_str() && !*end ? std::optional<double>(n) : std::nullopt;
}

/** Two distances that the robot shows as one: it has two decimals. */
bool same(double a, double b) { return std::abs(a - b) < 0.005; }

/** What the page of a step tells: rows with a name and a value, of which the place tells what they are, as the names
 *  differ by language. False when one of them is missing: it may still be on its way. */
bool parse(const Screen& s, RouteStep& step) {
  step = {RouteStep::Kind::Other, step.type};
  std::vector<std::string> values;
  for (Valued& row : valued(s)) values.push_back(std::move(row.value));
  // The side comes first, as a word: that begins with one of these letters in the robot's languages that were seen
  // (Links, Left, Gauche, Sinistra, Izquierda; Rechts, Right, Droite, Destra, Derecha).
  const std::string first = values.empty() ? "" : values.front();
  const bool sided = first == "L" || first == "R" || (first.size() > 1 && isalpha((unsigned char)first[0]));
  if (sided) {
    step.side = strchr("LGSI", first[0]) ? 'L' : strchr("RD", first[0]) ? 'R' : 0;
    values.erase(values.begin());
  }
  const auto number = [&values](size_t i) { return i < values.size() ? toNumber(values[i]) : std::nullopt; };
  step.untilBump = coded(step.type, "END") || coded(step.type, "EIND");
  size_t rows = 1;
  if (!goesSoFar(step.type)) {
    rows = sided ? 2 : 3;
    if (values.size() < rows) return false;
    step.kind = sided ? RouteStep::Kind::Water : RouteStep::Kind::Corner;
    (sided ? step.distance : step.angle) = number(0);
    step.back = number(1);
    if (!sided) step.radius = number(2);
  } else if (sided) {
    step.kind = RouteStep::Kind::FollowWall;
    step.distance = number(0);
  } else if (coded(step.type, "L") || coded(step.type, "R")) {   // "ULTRA_L_DST"
    rows = 2;
    step.kind = RouteStep::Kind::AlongWall;
    step.side = coded(step.type, "L") ? 'L' : 'R';
    step.wall = number(0);
    step.distance = number(1);
  } else {
    step.kind = RouteStep::Kind::Straight;
    step.distance = number(0);
    step.gyro = number(1);   // not always there
  }
  return values.size() >= rows && std::none_of(values.begin(), values.begin() + (long)rows, [](const std::string& v) { return v.empty(); });
}

}  // namespace

/** On one of its pages, or a notice between them: only there Esc is pressed on a screen with words above all soft keys. */
bool Robot::inEditor() const {
  if (title(screen).empty() || screen.isHome() || screen.isRouteMenu() || screen.isManual() || screen.isDriving()) return false;
  return numbered(title(screen)).nr >= 0 || !(screen.isQuestion() || screen.isStopQuestion());
}

/** On the steps of a route, or the page of one: only those have a title that ends in a number. */
bool Robot::inRoute() const { return inEditor() && numbered(title(screen)).nr >= 0; }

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

/** To another route in that list, that goes round; false when it stays where it is. */
bool Robot::nextRoute(bool down) {
  return tap(down ? Key::Down : Key::Up, [at = listedRoute(screen)](const Screen& s) { return listedRoute(s) >= 0 && listedRoute(s) != at; }, 1500);
}

Result Robot::listRoutes(std::vector<int>& all) {
  all.clear();
  const Result r = toRouteList();
  if (r != Result::Ok) return r;
  onStep(Step::Menu);
  do all.push_back(listedRoute(screen));
  while ((int)all.size() < kMaxRoutes && !cancelNow() && nextRoute(true) && listedRoute(screen) != all.front());
  std::sort(all.begin(), all.end());
  return t_.linkUp() ? Result::Ok : fail(Result::Unexpected, "", "");
}

Result Robot::lost(int route, const std::string& nl, const std::string& en) {
  const std::string its = "Route " + std::to_string(route) + ": ";
  return fail(Result::Unexpected, (its + nl).c_str(), (its + en).c_str());
}

/** To the first of its steps, from the list of routes. [there]: false when the robot does not have it, or nothing in it. */
Result Robot::openRoute(int route, bool& there) {
  there = false;
  const Result r = toRouteList();
  if (r != Result::Ok) return r;
  while (listedRoute(screen) != route) {
    if (cancelNow()) return Result::Cancelled;
    const int was = listedRoute(screen);
    const bool down = was < route;
    const auto between = [&](int at) { return down ? was < at && at <= route : route <= at && at < was; };
    if (!nextRoute(down) || !between(listedRoute(screen))) return t_.linkUp() ? Result::Ok : fail(Result::Unexpected, "", "");
  }
  // it says first in which units it tells it all
  if (!tapOnce(Key::Enter, isNotice, 8000)) return lost(route, "de route ging niet open.", "it did not open.");
  if (!tapOnce(Key::Enter, [route](const Screen& s) { return numbered(title(s)).nr == route && numbered(selected(s), true).nr == 1; }, 8000))
    return numbered(title(screen)).nr == route && screen.highlightedRow() < 0 ? Result::Ok : lost(route, "de stappen kwamen niet.", "its steps did not come.");
  there = true;
  return Result::Ok;
}

/** From the selected step to the next. False: there is none, below the last one nothing is selected. */
std::optional<bool> Robot::nextStep() {
  const std::string its = title(screen);
  const int nr = numbered(selected(screen), true).nr;
  const bool lowest = body(screen).back() == selected(screen) && screen.highlighted().find(kMoreBelow) == std::string::npos;
  if (tap(Key::Down, [&](const Screen& s) { return title(s) == its && (selected(s).empty() || numbered(selected(s), true).nr == nr + 1); }, 1500)) return !selected(screen).empty();
  return lowest && title(screen) == its && numbered(selected(screen), true).nr == nr ? std::optional<bool>(false) : std::nullopt;
}

/** The page of the selected [step], and what that tells. */
bool Robot::openStep(RouteStep& step) {
  const auto inStep = [its = title(screen), nr = numbered(selected(screen), true).nr](const Screen& s) { return title(s) != its && numbered(title(s)).nr == nr && !body(s).empty(); };
  if (!tapOnce(Key::Enter, inStep, 8000)) return false;
  for (int i = 0; !parse(screen, step) && i < 2; i++) idle(600);   // the last of it may still be on its way
  return inStep(screen);
}

/** [there]: as openRoute(). [at]: each step that was read. It ends in the list of routes, for the next one. */
Result Robot::readRoute(int route, bool& there, const std::function<void(const ReadStep&)>& at) {
  const Result r = openRoute(route, there);
  if (r != Result::Ok || !there) return r;
  const auto unexpected = [&] { return lost(route, "onverwacht scherm.", "an unexpected screen."); };
  const auto selects = [its = title(screen)](int nr) { return [its, nr](const Screen& s) { return title(s) == its && numbered(selected(s), true).nr == nr; }; };
  int nr = 0;
  for (std::optional<bool> more = true; *more;) {
    if (!selects(++nr)(screen) || nr > kMaxSteps) return lost(route, "onleesbare stap.", "a step that cannot be read.");
    if (cancelNow()) return Result::Cancelled;
    ReadStep read{route, nr};
    RouteStep& step = read.step;
    step.type = numbered(selected(screen), true).text;
    if (!passed_.count(step.type)) {   // Every route ends on the charger, that has nothing to read. A name that others came after is not that.
      if (!(more = nextStep())) return unexpected();
      if (*more) {
        passed_.insert(step.type);
        if (!tap(Key::Up, selects(nr))) return unexpected();
      } else {
        step.kind = RouteStep::Kind::Charger;
      }
    }
    if (*more) {
      if (!openStep(step)) return lost(route, "een stap ging niet open.", "a step did not open.");
      if (!tap(Key::Back, selects(nr)) || !(more = nextStep())) return unexpected();
    }
    read.last = !*more;
    at(read);
    onRead(std::move(read));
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
        if (std::find(wanted.begin(), wanted.end(), n) == wanted.end()) onRead({n, 0, true});
    }
    // new ones first: there may not be time for all
    std::stable_partition(wanted.begin(), wanted.end(), [&](int n) { return std::find(known.begin(), known.end(), n) == known.end(); });
  } else {
    onStep(Step::Menu);
  }
  std::string unread;
  for (size_t i = 0; i < wanted.size(); i++) {
    bool there = false;
    const auto at = [&](const ReadStep& s) { readPercent_ = (int)((i * 20 + (size_t)std::min(s.nr, 19)) * 100 / (wanted.size() * 20)); };   // of 20 steps, about
    r = again([&] { return readRoute(wanted[i], there, at); }, wasOn);
    if (r == Result::Ok && !there && !cancelNow()) r = again([&] { return readRoute(wanted[i], there, at); }, wasOn);   // looked for twice, too
    if (cancelNow() || !t_.linkUp() || r == Result::Busy) return ended(r);
    if (r == Result::Ok && !there) onRead({wanted[i], 0, true});
    if (r != Result::Ok) unread += (unread.empty() ? "" : " ") + why_;   // the others can still be read
  }
  readPercent_ = -1;
  onStep(Step::Steps);
  r = restore(wasOn);
  return r != Result::Ok || unread.empty() ? r : fail(Result::Unexpected, unread.c_str(), unread.c_str());
}

// ---- how far a step goes, changed as the maker's manual has it: the "<" to the value, Up and Down, Esc, and Yes

/** The page of the step [nr] of a [route], when that is one with a distance. */
Result Robot::toStep(int route, int nr, RouteStep& step) {
  bool there = false;
  const Result r = openRoute(route, there);
  if (r != Result::Ok) return r;
  for (int at = 1; there && at < nr; at++) {
    if (cancelNow()) return Result::Cancelled;
    const std::optional<bool> more = nextStep();
    if (!more) return lost(route, "onverwacht scherm.", "an unexpected screen.");
    there = *more;
  }
  if (there) step.type = numbered(selected(screen), true).text;
  if (!there || !goesSoFar(step.type)) return Result::Ok;   // without a distance: another one than was meant
  return openStep(step) ? Result::Ok : lost(route, "een stap ging niet open.", "a step did not open.");
}

/** On the page of a [step], that has its distance then: [to], or as near to it as the robot goes. How much one press is, it
 *  does not tell: so what it shows is looked at after every one. */
bool Robot::setDistance(RouteStep& step, double to) {
  const auto rows = valued(screen);
  const size_t which = step.kind == RouteStep::Kind::Straight ? 0 : 1;   // after the side of the wall, or how far from it
  if (rows.size() <= which) return false;
  const auto its = [y = rows[which].y](const Screen& s) {
    for (Valued& row : valued(s))
      if (row.y == y) return std::move(row);
    return Valued{};
  };
  const auto marked = [&its](const Screen& s) { return its(s).marked; };
  for (size_t i = 0; !marked(screen) && i < rows.size(); i++) {
    const std::string key = screen.row(54, 85);
    if (key != "<" && key != std::string(1, kLeft)) return false;
    tapOnce(Key::Soft3, marked, 1000);
  }
  if (!marked(screen)) return false;
  double& at = *step.distance;
  double press = 0;   // how much one is
  for (int presses = 0, missed = 0; presses < kMaxPresses && missed < 3 && t_.linkUp(); presses++) {
    const bool there = std::abs(to - at) <= press / 2 + 0.0005, up = to > at;
    if (there) idle(500);   // the last one may still have to show
    else tapOnce(up ? Key::Up : Key::Down, [&](const Screen& s) { const auto now = toNumber(its(s).value); return now && !same(*now, at); }, 1000);
    const auto now = toNumber(its(screen).value);
    if (!now || same(*now, at)) {
      if (now && there) return true;
      missed++;
      continue;
    }
    if (!there && (*now > at) != up) return false;
    if (!there) press = std::abs(*now - at);
    at = *now;
    missed = 0;
  }
  return false;
}

/** Out of the page of a step that was changed. The robot asks whether to keep it, there or a page further back. */
bool Robot::keepStep() {
  for (int i = 0; i < 8; i++) {
    // with two answers or three: yes is the left one. On a list, where a row is selected, that key deletes
    const bool asks = (screen.isQuestion() || screen.isStopQuestion()) && screen.highlightedRow() < 0;
    if (!asks && (listedRoute(screen) >= 0 || !inEditor())) return t_.linkUp();
    if (!tap(asks ? Key::Soft1 : Key::Back, [was = screen.text()](const Screen& s) { return s.text() != was && !s.lines().empty(); })) return false;
    if (asks) waitUntil([](const Screen& s) { return s.highlightedRow() >= 0; }, 8000);   // it says that it saves first
    settle();
  }
  return false;
}

Result Robot::changeStep(int route, int nr, double from, double to) {
  Result r = goHome();
  if (r != Result::Ok) return r;
  if (!isFree()) return fail(Result::Busy, "De robot rijdt, of er begint zo een rit. Er is niets ingedrukt.", "The robot is driving, or a run begins soon. Nothing was pressed.");
  const bool wasOn = screen.schedule() == 1;
  const auto failed = [&](Result r, const char* nl, const char* en) { return failBack(fail(r, nl, en), wasOn); };
  RouteStep step;
  r = again([&] { step = {}; return toStep(route, nr, step); }, wasOn);
  if (cancelNow()) return putBack(wasOn);
  if (r != Result::Ok) return failBack(r, wasOn);
  if (!step.distance || !same(*step.distance, from))
    return failed(Result::Unexpected, "Deze stap is op de robot anders dan hier bekend is. Er is niets veranderd: lees de routes eerst opnieuw uit.", "This step is another one at the robot than is known here. Nothing was changed: read the routes again first.");
  onStep(Step::Menu);
  committed_ = changing_ = true;
  if (!setDistance(step, to)) return failed(Result::Unexpected, "De afstand liet zich niet veranderen. Lees de routes opnieuw uit om te zien wat de robot heeft.", "The distance could not be changed. Read the routes again to see what the robot has.");
  if (same(*step.distance, from)) return failed(Result::Unexpected, "Zo weinig kan de robot de afstand niet veranderen. Er is niets veranderd.", "The robot cannot change the distance by so little. Nothing was changed.");
  if (!keepStep()) return failed(Result::NoConfirmation, "De robot bevestigde de nieuwe afstand niet. Lees de routes opnieuw uit om te zien wat hij heeft.", "The robot did not confirm the new distance. Read the routes again to see what it has.");
  changing_ = false;
  onStep(Step::Change);
  std::optional<double> kept;
  bool there = false, read = false;
  readPercent_ = 0;
  for (int i = 0; i < 2 && !read && t_.linkUp(); i++) readRoute(route, there, [&](const ReadStep& s) {
    if (s.nr == nr) kept = s.step.distance;
    read = s.last;
    readPercent_ = std::min(s.nr, 19) * 5;   // of 20 steps, about
  });
  readPercent_ = -1;
  if (!read) return failed(Result::NoConfirmation, "De nieuwe afstand is doorgegeven, maar de route liet zich daarna niet lezen. Lees de routes opnieuw uit.", "The new distance was passed on, but the route could not be read after that. Read the routes again.");
  if (!kept || !same(*kept, *step.distance)) return failed(Result::Unexpected, "De robot heeft de nieuwe afstand niet bewaard.", "The robot did not keep the new distance.");
  onStep(Step::Steps);
  return restore(wasOn);
}

}  // namespace discovery
