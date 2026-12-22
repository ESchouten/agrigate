#include "Screens.h"

#include <cstdio>
#include <iterator>

#include "Ui.h"

using agrigate::Cleaning;
using agrigate::Json;
using agrigate::Machine;

namespace screens {
using namespace ui;

static constexpr int kRight = kW - kMargin;
static constexpr int kBeside = 177;   // up to here words stand next to the robot
static constexpr int kHold = 122;     // under it, what holding the buttons does
static constexpr int kTap = 173;      // and what a tap does
static constexpr int kLow = 192;      // that alone, where the top needs the room
static constexpr int kStaleMs = 30 * 60000;   // a route seen this long ago may well be over

/** "13,5 V" */
static std::string figure(double v, const char* unit) {
  char b[16];
  snprintf(b, sizeof b, "%.1f %s", v, unit);
  std::string s = b;
  if (tx == &kNl) s[s.find('.')] = ',';
  return s;
}

static void hold(int i, const std::string& word, uint32_t ms = kHoldMs, int end = kTap) { holdKey(i, kHold, end, tx->holdWord, word, ms); }
/** A key above all three buttons: whichever is pressed. */
static void anyKey(Look look, const std::string& label, int y = kTap) { key(0, 2, y, look, label, kTitle); }

// ---- the robot

Home about(const Machine& m, int64_t age) {
  if (m.state == agrigate::State::Working && age >= 0 && age < kStaleMs) return Home::Drives;
  return m.cleaning && m.cleaning->finishRoute ? Home::Asks : Home::Routes;
}

static std::string ago(const Machine& m, int64_t age) {
  if (m.running && m.running->what == "refresh") return tx->reading;
  if (age < 0) return "";
  const int minutes = (int)(age / 60000);
  if (minutes < 1) return tx->justNow;
  char b[32];
  snprintf(b, sizeof b, minutes < 60 ? tx->minAgo : tx->hourAgo, minutes < 60 ? minutes : minutes / 60);
  return b;
}

std::string homeText(const Machine& m, int64_t age, const Note& note) {
  const Cleaning c = m.cleaning.value_or(Cleaning());
  return std::string(tx->code) + std::to_string((int)about(m, age)) + (c.schedule ? *c.schedule ? "+" : "-" : "?") + c.nextRun + "|" + c.route + "|" +
         (c.batteryVolt ? figure(*c.batteryVolt, "V") : "") + "|" + ago(m, age) + "|" + note.text;
}

/** The robot while the floor goes by. */
static void driving() {
  art(ui_art_drives[0]);
  film(ui_art_drives + 1, std::size(ui_art_drives) - 1, 110);
}

/** Words next to the robot. */
static int beside(const std::string& s, int y, Font f, Color c, int maxY = kHold) { return wrap(s, kMargin, y, kBeside - kMargin, f, c, maxY); }

void home(const Machine& m, int64_t age, const Note& note) {
  Screen s("home");
  const Cleaning c = m.cleaning.value_or(Cleaning());
  const Home what = about(m, age);
  const bool drives = what == Home::Drives, asks = what == Home::Asks, off = c.schedule && !*c.schedule;
  if (drives) driving();
  else art(asks || off ? *ui_art_asks : *ui_art_home);
  if (c.batteryVolt && !asks) before(ICON_BATTERY " " + figure(*c.batteryVolt, "V"), kRight, 9, kBody, kMuted);

  int y = 44;   // of what is new
  if (drives) {
    text(tx->drives, kMargin, 14, kBig, kWhite);
    y = 64;
  } else if (asks || off || !c.schedule) {
    text(asks ? tx->finishRoute : off ? tx->scheduleOff : tx->notReadYet, kMargin, 6, kTitle, kWhite);
    y = beside(asks ? tx->waitsForYou : off ? tx->drivesNotByItself : tx->readEvery, y, kBody, kMuted);
  } else {
    dot(kMargin + 5, 20, 5, kGreen);
    text(tx->scheduleOn, kMargin + 18, 9, kBold, kWhite);
    if (!c.nextRun.empty()) {
      text(c.nextRun, kMargin, 38, kBig, kWhite);
      text(tx->nextRide, kMargin, 76, kBody, kMuted);
      y = 97;
    }
  }
  if (!note.text.empty()) beside(drives ? note.text : fit(note.text, kBold, kBeside - kMargin), y, kBold, note.good ? kWhite : kRed);
  else text(ago(m, age), kMargin, y, age < 60 * 60000 ? kBody : kBold, age < 60 * 60000 ? kMuted : kRed);   // it is read every 15 minutes

  if (drives) return key(0, 2, 146, Look::Stop, "STOP", kBig, tx->anyButton);
  hold(0, tx->planning);
  hold(1, tx->byHand);
  hold(2, tx->settings);
  if (asks) return anyKey(Look::Start, tx->answerIt);
  for (int i = 0; i < 3; i++) key(i, kTap, Look::Start, std::string(1, "ABC"[i]), kBig);
}

void progress(const std::string& title, const std::string& now, int done, int total, bool cancellable, bool drives) {
  Screen s("progress " + title);
  if (drives) driving();
  else art(*ui_art_home);
  text(title, kMargin, 8, kTitle, kWhite);
  spinner(kRight - 26, 10, 26);
  beside(now, 46, kBody, kMuted, 136);
  progressBar(kMargin, 146, kRight - kMargin, done, total);
  if (cancellable) anyKey(Look::Plain, tx->cancelWord);
}

void failed(const std::string& what, const std::string& why) {
  Screen s("failed");
  art(*ui_art_wrong);
  text(ICON_WARNING, kMargin, 10, kTitle, kRed);
  wrap(what, kMargin, 42, 186, kBold, kWhite, 92);
  wrap(why, kMargin, 96, kRight - kMargin, kBody, kMuted, kLow - 2);
  anyKey(Look::Plain, "OK", kLow);
}

void finishRoute() {
  Screen s("question");
  static constexpr int kTop = 138;
  art(*ui_art_asks);
  text(tx->finishRoute, kMargin, 8, kTitle, kWhite);
  beside(tx->finishRouteWhy, 44, kBody, kMuted, kTop);
  key(0, kTop, Look::Go, tx->yesWord, kTitle, tx->yesComes);
  key(1, kTop, Look::Plain, tx->laterWord, kBold, tx->laterComes);
  key(2, kTop, Look::Stop, tx->noWord, kTitle, tx->noComes);
}

// ---- driving by hand

/** A key that switches something: green when it is on. */
static void toggle(int i, bool on, const std::string& state, const std::string& name, int y = kTap) { key(i, y, on ? Look::Go : Look::Plain, state, kBold, name); }

void manual(const Json& m, bool drives) {
  Screen s("manual");
  const bool left = m["left"].isTrue(), right = m["right"].isTrue();
  const Json& forward = m["forward"];
  const Art* const robot = drives ? ui_art_hand_drives : ui_art_hand;   // from above, and then its left motor, right motor, ahead, back
  art(robot[0]);
  if (left) art(robot[1]);
  if (right) art(robot[2]);
  if (!forward.isNull()) art(robot[forward.isTrue() ? 3 : 4]);
  static constexpr int kX = 142;
  const std::string how = !drives ? tx->manual : forward.isTrue() ? tx->drivesForward : tx->drivesBackward;
  const int y = wrap(how, kX, drives ? 4 : 12, kRight - kX, drives ? kTitle : kBold, kWhite, 90);
  wrap(drives ? tx->letGo : left || right ? tx->holdToDrive : tx->motorFirst, kX, y + 2, kRight - kX, kBody, kMuted, kHold);
  hold(0, tx->done);
  hold(1, tx->drive, kDriveAfterMs);
  hold(2, tx->chargerWord);
  const auto state = [](const Json& on) { return on.isNull() ? "?" : on.isTrue() ? tx->on : tx->off; };
  toggle(0, left, state(m["left"]), tx->motorL);
  toggle(1, false, forward.isNull() ? "?" : forward.isTrue() ? tx->forward : tx->backward, tx->direction);
  toggle(2, right, state(m["right"]), tx->motorR);
}

void charger(const Json& c, bool drives) {
  Screen s("charger");
  if (drives) driving();
  else art(*ui_art_home);
  text(tx->charger, kMargin, 6, kTitle, kWhite);
  const int y = beside(drives ? tx->letGo : tx->chargerSide, 44, kBody, drives ? kWhite : kMuted);
  if (!drives && !c["volt"].isNull()) text(figure(c["volt"].num(0), "V") + "  " + figure(c["amp"].num(0), "A"), kMargin, y, kBold, kWhite);
  hold(0, tx->done);
  hold(1, tx->startWord, kDriveAfterMs, kKeyEnd);
  toggle(0, c["left"].isTrue(), tx->left, tx->chargerIs);
  toggle(2, c["right"].isTrue(), tx->right, tx->chargerIs, kHold);
}

// ---- settings

void list(const std::string& title, const std::vector<Row>& rows, int chosen) {
  static constexpr int kRow = 29, kFit = 5;
  Screen s("list " + title);
  text(title, 14, 6, kBold, kMuted);
  if ((int)rows.size() > kFit) before(std::to_string(chosen + 1) + "/" + std::to_string(rows.size()), kRight, 6, kBody, kMuted);
  int y = 34;
  for (int i = chosen >= kFit ? chosen - kFit + 1 : 0; i < (int)rows.size() && y < 34 + kFit * kRow; i++, y += kRow) {
    const Row& row = rows[i];
    const bool here = i == chosen;
    if (here) tile(6, y, kW - 12, kRow, 9, true);
    int right = kRight - 2;
    if (row.rssi) bars(right -= 26, y + 6, row.rssi, here ? kInk : kWhite, here ? kMuted : kLine);
    const int w = textW(row.text, kBold);
    text(fit(row.text, kBold, right - 14 - 8), 14, y + 3, kBold, here ? kInk : kWhite);
    if (!row.value.empty()) before(fit(row.value, kBody, right - w - 14 - 16), right, y + 3, kBody, here ? kInk : kMuted);
  }
  key(0, kLow, Look::Plain, tx->next);
  key(1, kLow, Look::Start, tx->choose);
  key(2, kLow, Look::Plain, tx->back);
}

void pin(const PinEditor& e, const std::string& why) {
  Screen s("pin");
  text(why, kMargin, 12, kBold, kWhite);
  const std::string& digits = e.digits();
  const int n = (int)digits.size(), okW = 58, gap = 6;
  const int w = std::min(48, (kRight - kMargin - okW - gap * n) / std::max(n, 1));
  int x = kW / 2 - (n * (w + gap) + okW) / 2;
  for (int i = 0; i <= n; i++) {
    const bool here = i == (int)e.cursor();
    const int bw = i < n ? w : okW;
    const Font f = i == n ? kBold : w >= 32 ? kBig : kTitle;
    tile(x, 46, bw, 62, 11, here);
    centred(i < n ? std::string(1, digits[i]) : "OK", x + bw / 2, 77 - fontH(f) / 2, f, here ? kInk : kWhite);
    x += bw + gap;
  }
  hold(1, tx->cancelWord);
  key(0, kTap, Look::Plain, ICON_MINUS, kTitle, e.onOk() ? tx->digit : "");
  key(1, kTap, Look::Start, e.onOk() ? "OK" : tx->next);
  key(2, kTap, Look::Plain, ICON_PLUS, kTitle, e.onOk() ? tx->digit : "");
}

void typing(const TextEditor& e, const std::string& network) {
  Screen s("typing");
  text(fit(std::string(tx->passwordFor) + " " + network, kBody, kRight - kMargin), kMargin, 8, kBody, kMuted);
  std::string end = e.text() + "_";   // of it, when it is long
  while (textW(end, kBold) > kRight - kMargin) end.erase(0, 1);
  text(end, kMargin, 32, kBold, kWhite);
  const int w = 56, gap = 4;
  for (int k = -2; k <= 2; k++) {
    const bool here = k == 0;
    const int cx = kW / 2 + k * (w + gap);
    tile(cx - w / 2, 64, w, 48, 11, here);
    const std::string label = e.label((e.cursor() + k + e.size()) % e.size());
    const Font f = label.size() == 1 && label != " " ? kTitle : kBold;
    centred(label == " " ? tx->spaceWord : label == "<-" ? ICON_DELETE : label, cx, 88 - fontH(f) / 2, f, here ? kInk : kWhite);
  }
  hold(1, tx->cancelWord);
  key(0, kTap, Look::Plain, ICON_PREV, kTitle);
  key(1, kTap, Look::Start, tx->choose);
  key(2, kTap, Look::Plain, ICON_NEXT, kTitle);
}

void link(const std::string& name, const std::string& pin) {
  Screen s("link");
  static constexpr int kSize = 184;
  qr("agrigate-clean://add?via=" + name + ".local&pin=" + pin, 14, (kH - kSize) / 2, kSize);
  wrap(tx->linkApp, kKeyX[2], 24, kRight - kKeyX[2], kBold, kWhite, 100);
  wrap(name + ".local", kKeyX[2], 104, kRight - kKeyX[2], kSmall, kMuted, kLow);
  key(2, kLow, Look::Plain, tx->back);
}

void update(const std::string& to, const std::string& from) {
  Screen s("update");
  art(*ui_art_home);
  text(tx->newVersion, kMargin, 12, kBody, kMuted);
  text(to, kMargin, 36, kTitle, kWhite);
  text(std::string(tx->versionNow) + " " + from, kMargin, 76, kBody, kMuted);
  key(0, 1, kTap, Look::Start, tx->install, kTitle);
  key(2, kTap, Look::Plain, tx->back);
}

// ---- messages

void busy(const std::string& what, bool stop) {
  Screen s("busy");
  art(*ui_art_home);
  spinner(kRight - 26, 10, 26);
  beside(what, 12, kBold, kWhite, 136);
  if (stop) anyKey(Look::Plain, tx->stopWord);
}

void share(int done, int total) { progressBar(kMargin, 146, kRight - kMargin, done, total); }

void notice(const std::string& what, bool good) {
  if (!good) return failed(what.substr(0, what.find('\n')), what.substr(what.find('\n') + 1));
  Screen s("notice");
  art(*ui_art_home);
  text(ICON_OK, kMargin, 10, kTitle, kGreen);
  beside(what, 44, kBold, kWhite, 150);
  anyKey(Look::Plain, "OK", kLow);
}

}  // namespace screens
