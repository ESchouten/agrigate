#include "Screens.h"

#include <cstdio>

#include "Ui.h"

using agrigate::Cleaning;
using agrigate::Json;
using agrigate::Machine;

namespace screens {
using namespace ui;

static constexpr int kRight = kW - kMargin;
static constexpr int kBand = 106;   // the top, that says how it is
static constexpr int kHold = 114;   // under it, what holding the buttons does
static constexpr int kTap = 168;    // and what a tap does
static constexpr int kLow = 190;    // that alone, where the top needs the room
static constexpr int kStaleMs = 30 * 60000;   // a route seen this long ago may well be over

/** "13,5 V" */
static std::string figure(double v, const char* unit) {
  char b[16];
  snprintf(b, sizeof b, "%.1f %s", v, unit);
  std::string s = b;
  if (tx == &kNl) s[s.find('.')] = ',';
  return s;
}

static void band(Color fill, int h = kBand) { box(0, 0, kW, h, 0, fill); }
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

void home(const Machine& m, int64_t age, const Note& note) {
  Screen s("home");
  const Cleaning c = m.cleaning.value_or(Cleaning());
  const Home what = about(m, age);
  const bool drives = what == Home::Drives, off = c.schedule && !*c.schedule, amber = !drives && (off || what == Home::Asks);
  const Color ink = drives ? kWhite : amber ? kInk : kMuted;
  if (drives || amber) band(drives ? kGreen : kAmber);
  if (c.batteryVolt && what != Home::Asks) before(ICON_BATTERY " " + figure(*c.batteryVolt, "V"), kRight, 13, kBody, ink);

  int x = kMargin, y = 72;   // of what is new
  if (drives) {
    text(tx->drives, x, 15, kBig, ink);
    y = 66;
  } else if (what == Home::Asks || off || !c.schedule) {
    text(what == Home::Asks ? tx->finishRoute : off ? tx->scheduleOff : tx->notReadYet, x, 10, kTitle, kInk);
    text(what == Home::Asks ? tx->waitsForYou : off ? tx->drivesNotByItself : tx->readEvery, x, 46, kBody, ink);
  } else {
    dot(x + 7, 25, 7, kGreen);
    text(tx->scheduleOn, x + 24, 10, kTitle, kInk);
    if (!c.nextRun.empty()) {
      text(c.nextRun, x, 58, kBig, kInk);
      x += textW(c.nextRun, kBig) + 12;
      text(tx->nextRide, x, 53, kBody, ink);
      y = 75;
    }
  }
  if (!note.text.empty()) text(fit(note.text, kBold, kRight - x), x, y, kBold, ink != kMuted ? ink : note.good ? kGreen : kRed);
  else text(ago(m, age), x, y, age < 60 * 60000 ? kBody : kBold, ink != kMuted || age < 60 * 60000 ? ink : kRed);   // it is read every 15 minutes

  if (drives) return key(0, 2, 112, Look::Stop, "STOP", kBig, tx->anyButton);
  hold(0, tx->planning);
  hold(1, tx->byHand);
  hold(2, tx->settings);
  if (what == Home::Asks) return anyKey(Look::Start, tx->answerIt);
  for (int i = 0; i < 3; i++) key(i, kTap, Look::Start, std::string(1, "ABC"[i]), kBig, tx->startIt);
}

void progress(const std::string& title, const std::string& now, int done, int total, bool cancellable) {
  Screen s("progress " + title);
  text(title, kMargin, 14, kTitle, kInk);
  spinner(kRight - 36, 12, 36);
  wrap(now, kMargin, 54, kRight - kMargin, kBody, kInk, 100);
  progressBar(kMargin, 112, kRight - kMargin, done, total);
  if (cancellable) anyKey(Look::Plain, tx->cancelWord);
}

void failed(const std::string& what, const std::string& why) {
  Screen s("failed");
  static constexpr int kTop = 84;
  band(kRed, kTop);
  centred(ICON_WARNING, 36, (kTop - fontH(kIcon)) / 2, kIcon, kWhite);
  wrap(what, 68, textW(what, kTitle) > kRight - 68 ? 10 : 26, kRight - 68, kTitle, kWhite, kTop);
  wrap(why, kMargin, kTop + 8, kRight - kMargin, kBody, kInk, kLow);
  anyKey(Look::Plain, "OK", kLow);
}

void finishRoute() {
  Screen s("question");
  band(kAmber);
  text(tx->finishRoute, kMargin, 12, kTitle, kInk);
  wrap(tx->finishRouteWhy, kMargin, 48, kRight - kMargin, kBody, kInk, kBand);
  key(0, kHold, Look::Go, std::string(ICON_PLAY " ") + tx->yesWord, kTitle, tx->yesComes);
  key(1, kHold, Look::Plain, tx->laterWord, kBold, tx->laterComes);
  key(2, kHold, Look::Stop, std::string(ICON_STOP " ") + tx->noWord, kTitle, tx->noComes);
}

// ---- driving by hand

/** The robot from above: its wheels green when they are on, and where it goes. */
static void robotFromAbove(int cx, bool left, bool right, const Json& forward) {
  const Color to = left || right ? kGreen : kMuted;
  box(cx - 24, 34, 48, 44, 10, kInk);
  box(cx - 38, 38, 10, 36, 4, left ? kGreen : kLine);
  box(cx + 28, 38, 10, 36, 4, right ? kGreen : kLine);
  if (forward.isTrue()) centred(ICON_UP, cx, 4, kTitle, to);
  else if (!forward.isNull()) centred(ICON_DOWN, cx, 76, kTitle, to);
}

/** Instead of it while it drives: only one thing matters then. */
static void drives(const std::string& how) {
  band(kGreen);
  text(how, kMargin, 14, kTitle, kWhite);
  text(tx->letGo, kMargin, 58, kBody, kWhite);
}

/** A key that switches something: green when it is on. */
static void toggle(int i, bool on, const std::string& state, const std::string& name, int y = kTap) { key(i, y, on ? Look::Go : Look::Plain, state, kBold, name); }

void manual(const Json& m, bool driving) {
  Screen s("manual");
  const bool left = m["left"].isTrue(), right = m["right"].isTrue();
  const Json& forward = m["forward"];
  if (driving) {
    drives(forward.isTrue() ? tx->drivesForward : tx->drivesBackward);
  } else {
    robotFromAbove(56, left, right, forward);
    text(tx->manual, kKeyX[1], 13, kBold, kInk);
    wrap(left || right ? tx->holdToDrive : tx->motorFirst, kKeyX[1], 40, kRight - kKeyX[1], kBody, kMuted, kBand);
  }
  hold(0, tx->done);
  hold(1, std::string(ICON_PLAY " ") + tx->drive, kDriveAfterMs);
  hold(2, tx->chargerWord);
  const auto state = [](const Json& on) { return on.isNull() ? "?" : on.isTrue() ? tx->on : tx->off; };
  toggle(0, left, state(m["left"]), tx->motorL);
  toggle(1, false, forward.isNull() ? "?" : forward.isTrue() ? tx->forward : tx->backward, tx->direction);
  toggle(2, right, state(m["right"]), tx->motorR);
}

void charger(const Json& c, bool driving) {
  Screen s("charger");
  if (driving) {
    drives(tx->charger);
  } else {
    text(tx->charger, kMargin, 10, kTitle, kInk);
    if (!c["volt"].isNull()) text(figure(c["volt"].num(0), "V") + "   " + figure(c["amp"].num(0), "A"), kMargin, 46, kBody, kInk);
    text(tx->chargerSide, kMargin, 72, kBody, kMuted);
  }
  hold(0, tx->done);
  hold(1, std::string(ICON_PLAY " ") + tx->startWord, kDriveAfterMs, kKeyEnd);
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
    if (here) box(6, y, kW - 12, kRow, 8, kInk);
    int right = kRight - 2;
    if (row.rssi) bars(right -= 26, y + 6, row.rssi, here ? kWhite : kInk, here ? kMuted : kLine);
    const int w = textW(row.text, kBold);
    text(fit(row.text, kBold, right - 14 - 8), 14, y + 3, kBold, here ? kWhite : kInk);
    if (!row.value.empty()) before(fit(row.value, kBody, right - w - 14 - 16), right, y + 3, kBody, here ? kWhite : kMuted);
  }
  key(0, kLow, Look::Plain, tx->next);
  key(1, kLow, Look::Start, tx->choose);
  key(2, kLow, Look::Plain, tx->back);
}

void pin(const PinEditor& e, const std::string& why) {
  Screen s("pin");
  text(why, kMargin, 10, kBold, kInk);
  const std::string& digits = e.digits();
  const int n = (int)digits.size(), okW = 58, gap = 6;
  const int w = std::min(48, (kRight - kMargin - okW - gap * n) / std::max(n, 1));
  int x = kW / 2 - (n * (w + gap) + okW) / 2;
  for (int i = 0; i <= n; i++) {
    const bool here = i == (int)e.cursor();
    const int bw = i < n ? w : okW;
    const Font f = i == n ? kBold : w >= 32 ? kBig : kTitle;
    box(x, 42, bw, 62, 10, here ? kInk : kCard, here ? kNone : kLine, 2);
    centred(i < n ? std::string(1, digits[i]) : "OK", x + bw / 2, 73 - fontH(f) / 2, f, here ? kWhite : kInk);
    x += bw + gap;
  }
  hold(1, tx->cancelWord);
  key(0, kTap, Look::Plain, ICON_MINUS, kTitle, e.onOk() ? tx->digit : "");
  key(1, kTap, Look::Start, e.onOk() ? "OK" : tx->next);
  key(2, kTap, Look::Plain, ICON_PLUS, kTitle, e.onOk() ? tx->digit : "");
}

void typing(const TextEditor& e, const std::string& network) {
  Screen s("typing");
  text(fit(std::string(tx->passwordFor) + " " + network, kBody, kRight - kMargin), kMargin, 6, kBody, kMuted);
  std::string end = e.text() + "_";   // of it, when it is long
  while (textW(end, kBold) > kRight - kMargin) end.erase(0, 1);
  text(end, kMargin, 30, kBold, kInk);
  const int w = 56, gap = 4;
  for (int k = -2; k <= 2; k++) {
    const bool here = k == 0;
    const int cx = kW / 2 + k * (w + gap);
    box(cx - w / 2, 60, w, 48, 10, here ? kInk : kCard, here ? kNone : kLine, 2);
    const std::string label = e.label((e.cursor() + k + e.size()) % e.size());
    const Font f = label.size() == 1 && label != " " ? kTitle : kBold;
    centred(label == " " ? tx->spaceWord : label == "<-" ? ICON_DELETE : label, cx, 84 - fontH(f) / 2, f, here ? kWhite : kInk);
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
  wrap(tx->linkApp, kKeyX[2], 24, kRight - kKeyX[2], kBold, kInk, 100);
  wrap(name + ".local", kKeyX[2], 104, kRight - kKeyX[2], kSmall, kMuted, kLow);
  key(2, kLow, Look::Plain, tx->back);
}

void update(const std::string& to, const std::string& from) {
  Screen s("update");
  text(tx->newVersion, kMargin, 14, kBody, kMuted);
  text(to, kMargin, 38, kTitle, kInk);
  text(std::string(tx->versionNow) + " " + from, kMargin, 78, kBody, kMuted);
  key(0, 1, kTap, Look::Start, tx->install, kTitle);
  key(2, kTap, Look::Plain, tx->back);
}

// ---- messages

void busy(const std::string& what, bool stop) {
  Screen s("busy");
  spinner(kMargin, 16, 40);
  wrap(what, 68, 14, kRight - 68, kBold, kInk, 130);
  if (stop) anyKey(Look::Plain, tx->stopWord);
}

void share(int done, int total) { progressBar(kMargin, 140, kRight - kMargin, done, total); }

void notice(const std::string& what, bool good) {
  if (!good) return failed(what.substr(0, what.find('\n')), what.substr(what.find('\n') + 1));
  Screen s("notice");
  centred(ICON_OK, 36, 20, kIcon, kGreen);
  wrap(what, 68, 18, kRight - 68, kTitle, kInk, 160);
  anyKey(Look::Plain, "OK", kLow);
}

}  // namespace screens
