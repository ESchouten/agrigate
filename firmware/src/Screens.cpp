#include "Screens.h"

#include <algorithm>
#include <cstdio>

#include "Ui.h"

using agrigate::Driving;
using agrigate::Json;

namespace screens {
using namespace ui;

static constexpr int kRight = kW - kMargin;
static constexpr int kSmallY = 14;   // the first line of a screen, in small
static constexpr int kTitleY = 30;   // what it is about
static constexpr int kHold = 124;    // under all words, what holding the buttons does
static constexpr int kTap = 173;     // and what a tap does
static constexpr int kLow = 192;     // that alone, where the words need the room
static constexpr int kHead = 148;    // how high the head is: the cards stand half on it
static const char* const kName = "Agrigate";
static constexpr char kLetters[] = {'A', 'B', 'C'};   // of the routes, a button each
static constexpr int kStaleMs = 30 * 60000;   // a route seen this long ago may well be over

/** "13,5 V" */
static std::string figure(double v, const char* unit) {
  char b[16];
  snprintf(b, sizeof b, "%.1f %s", v, unit);
  std::string s = b;
  if (tx::dutch) s[s.find('.')] = ',';
  return s;
}

/** Over the width of the screen; the y below it. */
static int words(const std::string& s, int y, Font f, Color c = kTitleOn, int maxY = kHold) { return wrap(s, kMargin, y, kRight - kMargin, f, c, maxY); }
/** Large, when that takes no more than two lines. */
static void message(const std::string& s) { words(s, kTitleY, textW(s, kTitle) < 1.8 * (kRight - kMargin) ? kTitle : kBold, kTitleOn, kTap); }
static void hold(int i, const std::string& word, uint32_t ms = kHoldMs, int end = kTap) { holdKey(i, kHold, end, tx::holdWord, word, ms); }
/** A key above all three buttons: whichever is pressed. */
static void anyKey(Look look, const std::string& label, int y = kTap) { key(0, 2, y, look, label, kTitle); }

void start(const std::string& version) {
  Screen s("start", kH);
  largeMark(16);
  centred(kName, kW / 2, 142, kBig, kTitleOn);
  centred(version, kW / 2, 212, kSmall, kLessOn);
}

// ---- the robot

Home about(const robot::Seen& s) {
  if (s.machine.state == agrigate::State::Working && s.age() >= 0 && s.age() < kStaleMs) return Home::Drives;
  return !s.machine.asks.empty() ? Home::Asks : Home::Routes;
}

/** [format] with a number in it. */
static std::string of(const tx::Text& format, int n) {
  char b[32];
  snprintf(b, sizeof b, format.c_str(), n);
  return b;
}

static std::string ago(const robot::Seen& s) {
  if (s.machine.running && s.machine.running->what == "refresh") return tx::reading;
  if (s.age() < 0) return "";
  const int minutes = (int)(s.age() / 60000);
  return minutes < 1 ? tx::justNow : minutes < 60 ? of(tx::minAgo, minutes) : of(tx::hourAgo, minutes / 60);
}

/** "over 6 uur"; "" when that is not known. */
static std::string until(int wait) { return wait < 0 ? "" : wait < 100 ? of(tx::inMinutes, wait) : of(tx::inHours, (wait + 30) / 60); }

static std::string battery(const robot::Seen& s) { return s.machine.batteryVolt ? figure(*s.machine.batteryVolt, "V") : ""; }

std::string routeName(const robot::Seen& s, char letter) {
  if (s.machine.driving)
    for (const agrigate::Route& r : s.machine.driving->routes)
      if (r.id == std::string(1, letter) && textW(r.name, kSmall)) return r.name;
  return "";
}

std::string homeText(const robot::Seen& s, const Note& note, bool early) {
  const Driving d = s.machine.driving.value_or(Driving());
  std::string names;
  for (const char letter : kLetters) names += routeName(s, letter) + "|";
  return (tx::dutch ? "nl" : "en") + std::to_string((int)about(s)) + (d.schedule ? *d.schedule ? "+" : "-" : "?") + d.nextRun + "|" + until(s.wait()) + "|" + battery(s) + "|" + ago(s) + "|" + names + (early ? "early|" : "|") + note.about + note.text;
}

/** How long ago it was read, and its battery: small, at the right; the x where they begin. */
static int small(const std::string& ago, bool old, const std::string& battery, int y = kSmallY) {
  before(battery, kRight, y, kSmall, kLessOn);
  const int end = kRight - (battery.empty() ? 0 : textW(battery, kSmall) + 12);
  if (!ago.empty()) before(ago, end, y, kSmall, old ? kBadOn : kLessOn);
  return end - textW(ago, kSmall);
}

void home(const robot::Seen& s, const Note& note, bool early) {
  const Driving d = s.machine.driving.value_or(Driving());
  const bool drives = about(s) == Home::Drives, asks = about(s) == Home::Asks, off = d.schedule && !*d.schedule;
  const bool rests = !drives && !asks && d.schedule && !off;
  Screen screen("home", drives ? 140 : kHead, drives ? Mood::Good : asks || off ? Mood::Asks : Mood::Calm);
  if (drives) moving();
  mark(kMargin, 8);
  text(kName, kMargin + 34, 10, kBold, kWordsOn);
  const int end = small(ago(s), s.age() >= 60 * 60000, battery(s), rests ? 103 : kSmallY);   // it is read every 15 minutes
  if (drives) {
    text(tx::drives, kMargin - 3, 40, kHuge, kTitleOn);
  } else if (off && !asks) {
    text(tx::scheduleOff, kMargin - 2, 38, kBig, kTitleOn);
    text(tx::drivesNotByItself, kMargin, 77, kBody, kLessOn);
  } else if (!rests) {
    words(asks ? tx::waitsForYou : tx::readEvery, words(asks ? tx::finishRoute : tx::notReadYet, kTitleY, kTitle), kBody, kLessOn);
  } else {
    const std::string time = d.nextRun.empty() ? "--:--" : d.nextRun, in = until(s.wait());
    const int x = kMargin - 3, next = x + textW(time, kHuge) + 16;
    pill(tx::scheduleOn, kW - 8, 8, kGreen);
    text(time, x, 43, kHuge, kTitleOn);
    text(tx::nextRun, next, in.empty() ? 57 : 46, kBody, kLessOn);
    if (!in.empty()) text(in, next, 69, kBold, kWordsOn);
  }
  if (!note.text.empty()) {
    const int room = (rests ? end - 12 : kRight) - kMargin;
    const std::string about = note.about.empty() ? "" : fit(note.about, kBold, room - textW(" " + note.text, kBold)) + " ";
    text(fit(about + note.text, kBold, room), kMargin, drives ? 112 : 99, kBold, note.good ? kWordsOn : kBadOn);
  }

  if (drives) return key(0, 2, 148, Look::Main, "STOP", kBig, tx::anyButton);
  hold(0, tx::schedule);
  hold(1, tx::byHand);
  hold(2, tx::settings);
  if (asks) return anyKey(Look::Main, tx::answerIt);
  const bool named = std::any_of(std::begin(kLetters), std::end(kLetters), [&s](char letter) { return !routeName(s, letter).empty(); });
  for (int i = 0; i < 3; i++) key(i, kTap, early ? Look::Off : Look::Main, std::string(1, kLetters[i]), named ? kTitle : kBig, fit(routeName(s, kLetters[i]), kSmall, kKeyW - 8));   // the names under them
}

void progress(const std::string& title, const std::string& now, int done, int total, bool cancellable) {
  Screen s("progress " + title, 164);
  const Font f = textW(title, kTitle) > kRight - kMargin ? kBold : kTitle;
  words(now, words(fit(title, f, kRight - kMargin), kTitleY, f) + 2, kBold, kLessOn, kBarY);
  ui::share(done, total);
  if (cancellable) anyKey(Look::Plain, tx::cancelWord);
}

void failed(const std::string& what, const std::string& why) {
  Screen s("failed", kLow - 10, Mood::Wrong);
  words(why, words(what, kSmallY, kTitle) + 6, kBody, kWordsOn, kLow - 10);
  anyKey(Look::Main, "OK", kLow);
}

void finishRoute() {
  static constexpr int kTop = 124;
  Screen s("question", kHead, Mood::Asks);
  words(tx::finishRouteWhy, words(tx::finishRoute, kSmallY, kTitle), kBody, kWordsOn, kTop);
  key(0, kTop, Look::Yes, tx::yesWord, kTitle, tx::yesComes);
  key(1, kTop, Look::Plain, tx::laterWord, kBold, tx::laterComes);
  key(2, kTop, Look::No, tx::noWord, kTitle, tx::noComes);
}

// ---- driving by hand

/** A key that switches something: red when it is on. */
static void toggle(int i, bool on, const std::string& state, const std::string& name, int y = kTap) { key(i, y, on ? Look::Main : Look::Off, state, kBold, name); }

void manual(const Json& m, bool drives) {
  Screen s("manual", kHead, drives ? Mood::Good : Mood::Calm);
  const bool left = m["left"].isTrue(), right = m["right"].isTrue();
  const Json& forward = m["forward"];
  if (drives) moving();
  const int y = words(!drives ? tx::manual : forward.isTrue() ? tx::drivesForward : tx::drivesBackward, kTitleY, kTitle);
  words(drives ? tx::letGo : left || right ? tx::holdToDrive : tx::motorFirst, y, kBody, kWordsOn);
  hold(0, tx::done);
  hold(1, tx::drive, kDriveAfterMs);
  hold(2, tx::chargerWord);
  const auto state = [](const Json& on) { return on.isNull() ? std::string("?") : on.isTrue() ? tx::on : tx::off; };
  toggle(0, left, state(m["left"]), tx::motorL);
  key(1, kTap, Look::Off, forward.isNull() ? "?" : forward.isTrue() ? ICON_UP : ICON_DOWN, kTitle, forward.isNull() ? tx::direction : forward.isTrue() ? tx::forward : tx::backward);
  toggle(2, right, state(m["right"]), tx::motorR);
}

void charger(const Json& c, bool drives) {
  Screen s("charger", kHead, drives ? Mood::Good : Mood::Calm);
  if (drives) moving();
  if (!drives && !c["volt"].isNull()) small("", false, figure(c["volt"].num(0), "V") + "   " + figure(c["amp"].num(0), "A"));
  words(drives ? tx::letGo : tx::chargerSide, words(tx::charger, kTitleY, kTitle), kBody, kWordsOn);
  hold(0, tx::done);
  hold(1, tx::startWord, kDriveAfterMs, kKeyEnd);
  toggle(0, c["left"].isTrue(), tx::left, tx::chargerIs);
  toggle(2, c["right"].isTrue(), tx::right, tx::chargerIs, kHold);
}

// ---- settings

void list(const std::string& title, const std::vector<Row>& rows, int chosen) {
  static constexpr int kRow = 25, kFit = 6;
  Screen s("list " + title);
  text(title, 14, 6, kBold, kInk);
  if ((int)rows.size() > kFit) before(std::to_string(chosen + 1) + "/" + std::to_string(rows.size()), kRight, 6, kBody, kGrey);
  card(6, 34, kW - 12, kRow * std::min((int)rows.size(), kFit), 10);
  int y = 34;
  for (int i = chosen >= kFit ? chosen - kFit + 1 : 0; i < (int)rows.size() && y < 34 + kFit * kRow; i++, y += kRow) {
    const Row& row = rows[i];
    const bool here = i == chosen;
    if (here) tile(6, y, kW - 12, kRow, 10, true);
    int right = kRight - 2;
    if (row.rssi) bars(right -= 26, y + 4, row.rssi, here ? kWhite : kInk, here ? 0xDD6B7F : kLine);
    const int w = textW(row.text, kBold);
    text(fit(row.text, kBold, right - 14 - 8), 14, y + 1, kBold, here ? kWhite : kInk);
    if (!row.value.empty()) before(fit(row.value, kBody, right - w - 14 - 16), right, y + 1, kBody, here ? kWhite : kGrey);
  }
  key(0, kLow, Look::Plain, tx::back);
  key(1, kLow, Look::Main, tx::choose);
  key(2, kLow, Look::Plain, tx::next);
}

void pin(const PinEditor& e, const std::string& why) {
  Screen s("pin");
  text(why, kMargin, 12, kBold, kInk);
  const std::string& digits = e.digits();
  const int n = (int)digits.size(), okW = 58, gap = 6;
  const int w = std::min(48, (kRight - kMargin - okW - gap * n) / std::max(n, 1));
  int x = kW / 2 - (n * (w + gap) + okW) / 2;
  for (int i = 0; i <= n; i++) {
    const bool here = i == (int)e.cursor();
    const int bw = i < n ? w : okW;
    const Font f = i == n ? kBold : w >= 32 ? kBig : kTitle;
    tile(x, 46, bw, 62, 11, here);
    centred(i < n ? std::string(1, digits[i]) : "OK", x + bw / 2, 77 - fontH(f) / 2, f, here ? kWhite : kInk);
    x += bw + gap;
  }
  hold(1, tx::cancelWord);
  key(0, kTap, Look::Plain, ICON_MINUS, kTitle, e.onOk() ? tx::digit : std::string());
  key(1, kTap, Look::Main, e.onOk() ? std::string("OK") : tx::next);
  key(2, kTap, Look::Plain, ICON_PLUS, kTitle, e.onOk() ? tx::digit : std::string());
}

void typing(const TextEditor& e, const std::string& network) {
  Screen s("typing");
  text(fit(tx::passwordFor + " " + network, kBody, kRight - kMargin), kMargin, 8, kBody, kGrey);
  std::string end = e.text() + "_";   // of it, when it is long
  while (textW(end, kBold) > kRight - kMargin) end.erase(0, 1);
  text(end, kMargin, 32, kBold, kInk);
  const int w = 56, gap = 4;
  for (int k = -2; k <= 2; k++) {
    const bool here = k == 0;
    const int cx = kW / 2 + k * (w + gap);
    tile(cx - w / 2, 64, w, 48, 11, here);
    const std::string label = e.label((e.cursor() + k + e.size()) % e.size());
    const Font f = label.size() == 1 && label != " " ? kTitle : kBold;
    centred(label == " " ? tx::spaceWord : label == "<-" ? std::string(ICON_DELETE) : label, cx, 88 - fontH(f) / 2, f, here ? kWhite : kInk);
  }
  hold(1, tx::cancelWord);
  key(0, kTap, Look::Plain, ICON_PREV, kTitle);
  key(1, kTap, Look::Main, tx::choose);
  key(2, kTap, Look::Plain, ICON_NEXT, kTitle);
}

void link(const std::string& name, const std::string& pin) {
  Screen s("link");
  static constexpr int kSize = 184, kWide = kW - 14 - kSize - 10 - kMargin;
  qr("agrigate://add?via=" + name + ".local&pin=" + pin, kW - 14 - kSize, (kH - kSize) / 2, kSize);
  wrap(tx::linkApp, kMargin, 24, kWide, kBold, kInk, 100);
  wrap(name + "\n.local", kMargin, 104, kWide, kSmall, kGrey, kLow);
  key(0, kLow, Look::Plain, tx::back);
}

void update(const std::string& to, const std::string& from) {
  Screen s("update", kLow - 10);
  text(tx::newVersion, kMargin, 36, kBody, kLessOn);
  text(to, kMargin, 68, kBig, kTitleOn);
  text(tx::versionNow + " " + from, kMargin, 118, kBody, kLessOn);
  key(0, kLow, Look::Plain, tx::back);
  key(2, kLow, Look::Main, tx::install);
}

// ---- messages

void busy(const std::string& what, bool stop) {
  Screen s("busy", stop ? 164 : kH);
  moving();
  message(what);
  if (stop) anyKey(Look::Plain, tx::stopWord);
}

void share(int done, int total) { ui::share(done, total); }

void notice(const std::string& what, bool good) {
  if (!good) return failed(what.substr(0, what.find('\n')), what.substr(what.find('\n') + 1));
  Screen s("notice", kLow - 10, Mood::Good);
  message(what);
  anyKey(Look::Main, "OK", kLow);
}

}  // namespace screens
