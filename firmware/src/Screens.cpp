#include "Screens.h"

#include <cmath>
#include <cstdio>

#include "Ui.h"

using agrigate::Cleaning;
using agrigate::Json;

namespace screens {
using namespace ui;

static void panel() { card(10, 56, 300, 136, kCard); }

static std::string ago(int64_t ms) {
  const int minutes = (int)(ms / 60000);
  if (minutes < 1) return tx->justNow;
  char b[32];
  snprintf(b, sizeof b, minutes < 60 ? tx->minAgo : tx->hourAgo, minutes < 60 ? minutes : minutes / 60);
  return b;
}

/** "13,5 V" */
static std::string volts(double v) {
  char b[16];
  snprintf(b, sizeof b, "%.1f V", v);
  std::string s = b;
  if (tx == &kNl) s[s.find('.')] = ',';
  return s;
}

/** Cut, and ending in "...", when it is wider than [w]. */
static std::string fit(std::string s, Font f, int w) {
  if (textW(s, f) <= w) return s;
  const auto part = [&s] { return (s.back() & 0xC0) == 0x80; };   // of a character in several bytes
  while (s.size() > 1 && (textW(s + "...", f) > w || s.back() == '.' || s.back() == ' ')) {
    while (s.size() > 1 && part()) s.pop_back();
    s.pop_back();
  }
  return s + "...";
}

// ---- the robot

std::string homeText(const Cleaning& c, int64_t age, bool reading) {
  return std::string(tx->code) + (c.schedule ? *c.schedule ? "on " : "off " : "? ") + c.nextRun + " " + (c.batteryVolt ? volts(*c.batteryVolt) : "") +
         (reading ? " reading" : age < 0 ? "" : ago(age));
}

void home(const Cleaning& c, int64_t age, bool reading) {
  Screen s("Agrigate");
  card(10, 56, 300, 54, kCard);
  if (c.schedule) {
    dot(27, 72, 5, *c.schedule ? kOk : kMuted);
    text(std::string(tx->planning) + " " + (*c.schedule ? tx->planningOnWord : tx->planningOffWord), 40, 61, kBold, kInk);
    if (c.batteryVolt) {
      const std::string v = volts(*c.batteryVolt);
      iconText(ICON_BATTERY, v, 298 - textW(v, kBody) - textW(ICON_BATTERY, kBody) - 6, 62, kBody, kMuted, kMuted, 6);
    }
    const std::string when = reading ? ICON_SYNC : age < 0 ? "" : ago(age);
    const int w = textW(when, kBody);
    if (!c.nextRun.empty()) {   // without the words when the time and the age would touch
      std::string next = std::string(tx->nextRide) + " " + c.nextRun;
      if (20 + textW(ICON_CLOCK, kBody) + 4 + textW(next, kBody) > 298 - w - 12) next = c.nextRun;
      iconText(ICON_CLOCK, next, 20, 84, kBody, kMuted, kMuted, 4);
    }
    text(when, 298 - w, 84, kBody, reading ? kRed : kMuted);
  } else {
    disc(20, 64, 38, reading ? ICON_SYNC : ICON_ROBOT, kRedSoft, kRed);
    text(tx->notReadYet, 68, 61, kBold, kInk);
    text(tx->readEvery, 68, 83, kBody, kMuted);
  }
  holdKey(0, 116, 64, tx->holdWord, ICON_CALENDAR, tx->holdPlanning);
  holdKey(1, 116, 64, tx->holdWord, ICON_HAND, tx->holdManual);
  holdKey(2, 116, 64, tx->holdWord, ICON_GEAR, tx->holdPin);
  pills({ICON_PLAY "  A", ICON_PLAY "  B", ICON_PLAY "  C"}, {Pill::Primary, Pill::Primary, Pill::Primary}, 192, 42, kTitle);
}

void progress(const std::string& title, const std::string& now, int done, int total, bool cancellable) {
  Screen s(title);
  panel();
  spinner(24, 70, 42);
  const int y = wrap(now, 80, 68, 220, kTitle, kInk, 126);
  text(std::string(tx->stepOf) + " " + std::to_string(done + 1 > total ? total : done + 1) + " " + tx->of + " " + std::to_string(total), 80, y + 2, kBody, kMuted);
  progressBar(24, 164, 272, done, total);
  if (cancellable) hint(tx->pressToCancel);
}

/** What the robot's display shows now: on some of its screens not everything is. */
static void rows(const Cleaning& c, int y) {
  const auto row = [&](const char* icon, const char* label, const std::string& value) {
    if (value.empty()) return;
    iconText(icon, label, 24, y, kBody, kMuted, kMuted, 6);
    text(fit(value, kBold, 140), 160, y, kBold, kInk);
    y += 22;
  };
  row(ICON_CALENDAR, tx->planning, c.schedule ? *c.schedule ? tx->on : tx->off : "");
  row(ICON_CLOCK, tx->nextRide, c.nextRun);
  row(ICON_BATTERY, tx->robotBattery, c.batteryVolt ? volts(*c.batteryVolt) : "");
}

void result(const std::string& title, bool good, const std::string& heading, const Cleaning& c, const std::string& detail) {
  Screen s(title);
  card(10, 56, 300, 136, good ? kOkSoft : kErrSoft, false);
  disc(22, 66, 40, good ? ICON_OK : ICON_WARNING, good ? kOk : kErr);
  const int y = wrap(heading, 74, 66, 226, kTitle, good ? kOk : kErr, 130);
  if (good && detail.empty()) rows(c, y < 112 ? 112 : y + 4);
  else wrap(detail, 24, y < 108 ? 108 : y + 2, 272, kBody, kInk, 192);   // four lines fit under a heading of one
  closeHint(tx->pressAnyButton, kResultMs);
}

void finishRoute() {
  Screen s(tx->routeStopped);
  panel();
  disc(22, 64, 36, ICON_PAUSE, kRedSoft, kRed);
  text(tx->finishRoute, 70, 70, kTitle, kInk);
  const int y = wrap(tx->finishYesHint, 22, 106, 276, kBody, kInk, 150);
  wrap(tx->finishNoHint, 22, y + 2, 276, kBody, kInk, 188);
  pills({std::string(ICON_OK " ") + tx->yesWord, std::string(ICON_PAUSE " ") + tx->laterWord, std::string(ICON_CLOSE " ") + tx->noWord},
        {Pill::Primary, Pill::Neutral, Pill::Primary});
}

// ---- driving by hand: a tile above each button with what it switches, and below them what a held one does

static void tile(int i, const std::string& name, const char* icon, const std::string& value, bool on, Color ink = kMuted) {
  const int x = kBtnX[i];
  box(x - 47, 56, 94, 70, 12, on ? kOkSoft : kCard, on ? kOk : kLine, on ? 2 : 1);
  centred(name, x, 62, kBody, kMuted);
  centred(icon, x, 82, kBold, on ? kOk : ink);
  centred(value, x, 101, kBold, on ? kOk : kInk);
}

static void holds(bool held, const char* what, const char* done, const char* middle, const char* right) {
  if (held) {   // only one thing matters now
    redden(box(10, 134, 300, 60, 14, kRed));
    centred(std::string(ICON_PLAY "  ") + what, kW / 2, *done ? 141 : 150, kTitle, kWhite);
    return centred(done, kW / 2, 168, kBody, kWhite);
  }
  holdKey(0, 134, 60, tx->holdWord, ICON_OK, tx->done);
  holdKey(1, 134, 60, tx->holdWord, ICON_PLAY, middle, kDriveAfterMs);
  if (*right) holdKey(2, 134, 60, tx->holdWord, ICON_BOLT, right);
}

void manual(const Json& m, bool driving) {
  Screen s(tx->manual);
  const auto motor = [&m](int i, const char* key, const char* name) {
    const bool on = m[key].isTrue();
    tile(i, name, on ? ICON_BOLT : ICON_POWER, m[key].isNull() ? "?" : on ? tx->on : tx->off, on);
  };
  motor(0, "left", tx->left);
  const Json& forward = m["forward"];
  tile(1, tx->direction, forward.isNull() ? "" : forward.isTrue() ? ICON_UP : ICON_DOWN, forward.isNull() ? "?" : forward.isTrue() ? tx->forward : tx->backward, false, kRed);
  motor(2, "right", tx->right);
  holds(driving, tx->driving, tx->releaseToStop, tx->drive, tx->chargerWord);
  pills({tx->motorL, tx->direction, tx->motorR}, Pill::Primary);
}

void charger(const Json& c, bool held) {
  Screen s(tx->charger);
  tile(0, tx->left, ICON_BOLT, c["left"].isTrue() ? tx->chargerHere : "-", c["left"].isTrue());
  tile(2, tx->right, ICON_BOLT, c["right"].isTrue() ? tx->chargerHere : "-", c["right"].isTrue());
  char amp[16] = "";
  if (const auto a = c["amp"].number()) snprintf(amp, sizeof amp, "%.1f A", *a);
  box(kBtnX[1] - 47, 56, 94, 70, 12, kCard, kLine);
  centred(ICON_BATTERY, kBtnX[1], 62, kBody, kMuted);
  centred(c["volt"].isNull() ? "?" : volts(c["volt"].num(0)), kBtnX[1], 82, kBold, kInk);
  centred(amp, kBtnX[1], 101, kBold, kInk);
  holds(held, tx->startWord, "", tx->startWord, "");
  pills({std::string(tx->chargerWord) + " L", "", std::string(tx->chargerWord) + " R"}, Pill::Primary);
}

// ---- settings

/** Row [i] of three: an icon in a soft square, and the label small above the value. */
static void setting(int i, const char* icon, const char* label, const std::string& value) {
  const int y = 64 + i * 42;
  if (i) box(22, y - 5, 276, 1, 0, kLine);
  box(22, y + 2, 30, 30, 9, kRedSoft);
  centred(icon, 37, y + 8, kBold, kRed);
  text(label, 62, y, kBody, kMuted);
  text(fit(value, kBold, 232), 62, y + 17, kBold, kInk);
}

void settings(const Config& c, const std::string& version) {
  Screen s(tx->settings);
  panel();
  setting(0, ICON_ROBOT, tx->robotRow, !c.name.empty() ? c.name : c.address.empty() ? tx->automatic : c.address);
  setting(1, ICON_WIFI, tx->wifiRow, c.wifi.empty() ? tx->notSet : c.wifi);
  setting(2, ICON_DOWNLOAD, tx->versionRow, version);
  pills({std::string(ICON_KEY " ") + tx->pinTitle, std::string(ICON_ROBOT " ") + tx->robotWord, std::string(ICON_WIFI " ") + tx->wifiRow}, Pill::Neutral);
}

void wifi(const Config& c, const std::string& version, const std::string& name, const std::string& noApi) {
  Screen s(tx->wifiRow);
  if (noApi.empty()) {
    qr("agrigate-clean://add?via=" + name + ".local&pin=" + c.pin, 16, 54, 140, 4);
    text(tx->linkApp, 172, 60, kBold, kInk);
    text(name, 172, 88, kSmall, kMuted);
    text(".local", 172, 106, kSmall, kMuted);
  } else {
    panel();
    setting(0, ICON_WIFI, tx->networkWord, c.wifi.empty() ? tx->notSet : c.wifi);
    setting(1, ICON_DOWNLOAD, tx->versionRow, version);
    if (!c.wifi.empty()) setting(2, ICON_BOLT, tx->apiRow, noApi);
  }
  pills({std::string(ICON_SEARCH " ") + tx->networkWord, tx->wpsWord, std::string(ICON_DOWNLOAD " ") + tx->updateWord}, Pill::Neutral);
}

void pin(const PinEditor& e, const std::string& why) {
  Screen s(tx->pinTitle);
  panel();
  iconText(ICON_KEY, why, 22, 66, kBold, kInk, kRed, 6);
  const std::string& digits = e.digits();
  const int n = (int)digits.size(), okW = 52, gap = 6;
  const int w = std::min(40, (276 - okW - gap * n) / std::max(n, 1));
  const Font f = w >= 32 ? kBig : kTitle;
  int x = 160 - (n * (w + gap) + okW) / 2;
  for (int i = 0; i <= n; i++) {
    const bool here = i == (int)e.cursor();
    const int bw = i < n ? w : okW;
    const Font font = i < n ? f : kBold;
    box(x, 98, bw, 50, 12, here ? kRedSoft : kBg, here ? kRed : kLine, here ? 2 : 1);
    centred(i < n ? std::string(1, digits[i]) : "OK", x + bw / 2, 123 - fontH(font) / 2, font, here ? kRed : kInk);
    x += bw + gap;
  }
  holdKey(1, 156, 30, tx->holdWord, ICON_CLOSE, tx->cancelWord);
  const bool ok = e.onOk();
  pills({ok ? tx->digitMinus : ICON_MINUS, ok ? std::string(ICON_OK " OK") : std::string(tx->next) + " " ICON_NEXT, ok ? tx->digitPlus : ICON_PLUS},
        {Pill::Neutral, Pill::Primary, Pill::Neutral});
}

void typing(const TextEditor& e, const std::string& network) {
  Screen s(tx->wifiRow);
  pills({ICON_PREV, std::string(ICON_OK " ") + tx->choose, ICON_NEXT}, {Pill::Neutral, Pill::Primary, Pill::Neutral});
  panel();
  iconText(ICON_WIFI, fit(std::string(tx->passwordFor) + " " + network, kBody, 250), 22, 63, kBody, kMuted, kRed, 6);
  std::string end = e.text() + "_";   // of it, when it is long
  while (textW(end, kBold) > 268) end.erase(0, 1);
  box(18, 84, 284, 28, 8, kChip);
  text(end, 26, 89, kBold, kInk);
  const int w = 54, gap = 4;
  for (int k = -2; k <= 2; k++) {
    const bool here = k == 0;
    const int x = 160 + k * (w + gap) - w / 2;
    box(x, 118, w, 40, 12, here ? kRedSoft : kBg, here ? kRed : kLine, here ? 2 : 1);
    const std::string label = e.label((e.cursor() + k + e.size()) % e.size());
    const Font f = label.size() == 1 && label != " " ? kTitle : kBold;
    centred(label == " " ? tx->spaceWord : label, x + w / 2, 138 - fontH(f) / 2, f, here ? kRed : kInk);
  }
  holdKey(1, 162, 26, tx->holdWord, ICON_CLOSE, tx->cancelWord);
}

void list(const std::string& title, const std::vector<std::string>& lines, int chosen) {
  Screen s(title);
  panel();
  int y = 62;
  for (int i = chosen >= 5 ? chosen - 4 : 0; i < (int)lines.size() && y < 186; i++, y += 25) {   // five fit
    const bool here = i == chosen;
    if (here) box(16, y - 1, 288, 25, 8, kRedSoft);
    text(fit(lines[i], here ? kBold : kBody, 254), 26, y + 2, here ? kBold : kBody, here ? kRed : kInk);
    if (here) text(ICON_NEXT, 286, y + 3, kBold, kRed);
  }
  pills({std::string(ICON_DOWN " ") + tx->nextWord, std::string(ICON_OK " ") + tx->choose, std::string(ICON_PREV " ") + tx->back},
        {Pill::Neutral, Pill::Primary, Pill::Neutral});
}

void update(const std::string& to, const std::string& from) {
  Screen s(tx->updateTitle);
  panel();
  disc(22, 66, 40, ICON_DOWNLOAD, kRedSoft, kRed);
  const int y = wrap(std::string(tx->newVersion) + " " + to, 74, 70, 226, kTitle, kInk, 140);
  text(std::string(tx->versionRow) + " " + from, 74, y + 4, kBody, kMuted);
  pills({"", std::string(ICON_DOWNLOAD " ") + tx->install, std::string(ICON_PREV " ") + tx->back}, {Pill::Neutral, Pill::Primary, Pill::Neutral});
}

// ---- messages

void busy(const std::string& title, const std::string& what, const char* below) {
  Screen s(title);
  panel();
  spinner(24, 70, 42);
  wrap(what, 80, 78, 220, kBold, kInk, 186);
  if (below) hint(below);
}

void share(int done, int total) { progressBar(22, 162, 276, done, total); }

void notice(const std::string& title, const std::string& what, Mood mood) {
  Screen s(title);
  const bool good = mood == Mood::Good;
  card(10, 56, 300, 136, good ? kOkSoft : mood == Mood::Bad ? kErrSoft : kCard, mood == Mood::Plain);
  if (mood == Mood::Plain) {
    wrap(what, 22, 70, 276, kBold, kInk, 186);
  } else {
    disc(22, 66, 40, good ? ICON_OK : ICON_WARNING, good ? kOk : kErr);
    wrap(what, 74, 70, 226, kBold, good ? kOk : kErr, 186);
  }
  closeHint(tx->pressAnyButton, kResultMs);
}

}  // namespace screens
