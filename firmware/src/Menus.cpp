#include "Menus.h"

#include <Arduino.h>

#include <algorithm>
#include <functional>

#include "ApiServer.h"
#include "BtLink.h"
#include "Buttons.h"
#include "Robot.h"
#include "Screens.h"
#include "Updates.h"
#include "WifiLink.h"

extern const char* const kVersion;   // main.cpp
bool btClassicInUse();

namespace menus {

using screens::Mood;

static void tell(const std::string& title, const std::string& what, Mood mood) {
  screens::notice(title, what, mood);
  if (mood != Mood::Plain) beep(mood == Mood::Good ? Tone::Good : Tone::Wrong);
  buttons::wait(screens::kResultMs);
}

/** The button that is pressed, 0 to 2; -1 after [ms] without, or once it is [over]. */
static int choice(uint32_t ms, const std::function<bool()>& over = nullptr) {
  buttons::release();
  for (const uint32_t t0 = millis(); millis() - t0 < ms && !(over && over()); delay(10)) {
    buttons::read();
    network::tick();
    for (int i = 0; i < 3; i++)
      if (buttons::all[i]->wasPressed()) {
        buttons::release();
        return i;
      }
  }
  return -1;
}

/** The chosen one of [lines]; -1: none. */
static int choose(const std::string& title, const std::vector<std::string>& lines, int chosen) {
  for (;;) {
    screens::list(title, lines, chosen);
    const int button = choice(60000);
    if (button == 1) return chosen;
    if (button != 0) return -1;
    chosen = (chosen + 1) % (int)lines.size();
  }
}

// ---- the PIN

bool pin(const std::string& why) {
  PinEditor e(config().pin);
  uint32_t middle = 0;   // down since
  bool draw = true;
  buttons::release();
  for (uint32_t used = millis(); millis() - used < 60000; delay(10)) {
    if (std::exchange(draw, false)) screens::pin(e, why);
    buttons::read();
    if (buttons::pressed()) used = millis();
    if (buttons::all[0]->wasPressed()) e.minus(), draw = true;
    if (buttons::all[2]->wasPressed()) e.plus(), draw = true;
    if (buttons::all[1]->wasPressed()) middle = millis();
    if (buttons::held(1, middle)) break;
    if (!middle || !buttons::all[1]->wasReleased()) continue;
    middle = 0;
    draw = true;
    if (!e.next()) continue;
    robot::off();
    configure([&e](Config& c) { c.pin = e.digits(); });
    robot::on();
    return true;
  }
  buttons::release();
  return false;
}

// ---- which robot

static void robots() {
  screens::busy(tx->robotWord, tx->searching);
  robot::off();
  static const bool classic = btClassicInUse();   // as Bluetooth was started
  std::vector<BtRobot> found = bt::search(robot::bluetooth(), true);
  if (found.size() > 4) found.resize(4);
  const Config before = config();
  std::vector<std::string> lines = {tx->strongest};
  int chosen = 0;
  for (const BtRobot& r : found) {
    if (r.address == before.address) chosen = (int)lines.size();
    lines.push_back((r.name.empty() ? r.address : r.name) + "  " + std::to_string(r.rssi) + " dBm");
  }
  if (!found.empty()) chosen = choose(tx->robotWord, lines, chosen);
  if (!found.empty() && chosen >= 0) {
    const BtRobot robot = chosen ? found[chosen - 1] : BtRobot();   // the first: none, so the strongest at the next connection
    configure([&robot](Config& c) {
      if (c.address != robot.address) c.memory.clear();   // of another one
      c.address = robot.address;
      c.name = robot.name;
      c.classic = robot.classic;
    });
    tell(tx->robotWord, tx->robotSaved, Mood::Good);
    if (btClassicInUse() != classic) ESP.restart();   // LE only, or classic too, is chosen once: at the start
  }
  robot::on();
  if (found.empty()) tell(tx->robotWord, tx->noneFound, Mood::Bad);
}

// ---- the wifi

static void saved(const std::string& name, const std::string& password) {
  configure([&](Config& c) {
    c.wifi = name;
    c.wifiPassword = password;
  });
}

/** Left and right a slot further, faster and faster while held; middle uses it. False: cancelled. */
static bool type(const std::string& network, std::string& password) {
  TextEditor e;
  uint32_t middle = 0, side = 0, step = 0;   // down since; of left or right, and its last step
  bool draw = true;
  buttons::release();
  for (uint32_t used = millis(); millis() - used < 180000; delay(10)) {
    if (std::exchange(draw, false)) screens::typing(e, network);
    buttons::read();
    const uint32_t now = millis();
    for (int i : {0, 2}) {
      const bool pressed = buttons::all[i]->wasPressed();
      if (pressed) side = now;
      if (!pressed && !(buttons::all[i]->isPressed() && side && now - side > 450 && now - step > 90)) continue;
      i ? e.next() : e.prev();
      step = used = now;
      draw = true;
    }
    if (buttons::all[1]->wasPressed()) middle = used = now;
    if (buttons::held(1, middle)) break;
    if (!middle || !buttons::all[1]->wasReleased()) continue;
    middle = 0;
    draw = true;
    if (!e.press()) continue;
    password = e.text();
    return true;
  }
  buttons::release();
  return false;
}

static void networks() {
  screens::busy(tx->wifiRow, tx->scanningWifi);
  std::vector<network::Found> found;
  {
    const network::Alone alone;
    found = network::search();
  }
  if (found.empty()) return tell(tx->wifiRow, tx->noNetworks, Mood::Bad);
  if (found.size() > 8) found.resize(8);
  std::vector<std::string> lines;
  int chosen = 0;
  for (const network::Found& f : found) {
    if (f.name == config().wifi) chosen = (int)lines.size();
    lines.push_back(f.name + "  " + std::to_string(f.rssi) + " dBm");
  }
  chosen = choose(tx->networkWord, lines, chosen);
  std::string password;
  if (chosen < 0 || (!found[chosen].open && !type(found[chosen].name, password))) return;
  const std::string name = found[chosen].name;
  screens::busy(tx->wifiRow, tx->wifiConnecting);
  bool joined;
  {
    const network::Alone alone;
    joined = network::join(name, password);
    if (joined) saved(name, password);
  }
  tell(tx->wifiRow, joined ? std::string(tx->wifiSaved) + "\n" + name : tx->wifiFailed, joined ? Mood::Good : Mood::Bad);
}

static void wps() {
  screens::busy(tx->wpsWord, tx->wpsPress, tx->pressToStop);
  std::string name, password;
  int got;
  {
    const network::Alone alone;
    got = network::wps([] {
      buttons::read();
      return buttons::pressed();
    }, name, password);
    if (got == 1) saved(name, password);
  }
  buttons::release();
  if (got >= 0) tell(tx->wpsWord, got ? std::string(tx->wifiSaved) + "\n" + name : tx->wpsFailed, got ? Mood::Good : Mood::Bad);
}

// ---- updates

static void update() {
  const char* const title = tx->updateTitle;
  if (config().wifi.empty()) return tell(title, tx->noWifi, Mood::Bad);
  screens::busy(title, tx->checkingUpdate);
  updates::Latest latest = updates::latest();
  switch (latest.is) {
    case updates::Is::Unknown: return tell(title, tx->noUpdateInfo, Mood::Bad);
    case updates::Is::Forged: return tell(title, tx->notTrusted, Mood::Bad);
    case updates::Is::Ours: return tell(title, std::string(tx->upToDate) + "\n" + tx->versionRow + " " + kVersion, Mood::Plain);
    case updates::Is::Newer: break;
  }
  screens::update(latest.release.version, kVersion);
  if (choice(60000) != 1) return;
  screens::busy(title, tx->downloading);
  switch (updates::install(latest.release, false)) {
    case updates::Installed::Yes:
      tell(title, tx->restarting, Mood::Good);
      ESP.restart();
      return;
    case updates::Installed::Forged: return tell(title, tx->notTrusted, Mood::Bad);
    default: return tell(title, tx->updateFailed, Mood::Bad);
  }
}

// ---- the menus

static void wifi() {
  const auto noApi = [] { return server::running() ? "" : network::up() ? tx->apiNoRoom : tx->apiOffline; };
  const char* why;
  int button;
  do {   // once more when the API starts meanwhile: there is a QR code then
    why = noApi();
    screens::wifi(config(), kVersion, network::name(), why);
    button = choice(20000, [&] { return noApi() != why; });
  } while (button < 0 && noApi() != why);
  switch (button) {
    case 0: return networks();
    case 1: return wps();
    case 2: return update();
  }
}

void settings() {
  screens::settings(config(), kVersion);
  switch (choice(20000)) {
    case 0: return (void)pin(tx->newPin);
    case 1: return robots();
    case 2: return wifi();
  }
}

}  // namespace menus
