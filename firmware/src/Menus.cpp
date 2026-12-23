#include "Menus.h"

#include <Arduino.h>

#include <algorithm>

#include "ApiServer.h"
#include "BtLink.h"
#include "Buttons.h"
#include "Config.h"
#include "Robot.h"
#include "Screens.h"
#include "Updates.h"
#include "WifiLink.h"

namespace menus {

static void tell(const std::string& what, bool good) {
  screens::notice(what, good);
  beep(good ? Tone::Good : Tone::Wrong);
  buttons::wait(buttons::kNewsMs);
}

/** The button that is pressed, 0 to 2; -1 after a minute without. */
static int choice() {
  buttons::release();
  for (const uint32_t t0 = millis(); millis() - t0 < 60000; delay(10)) {
    buttons::read();
    network::tick();
    for (int i = 0; i < 3; i++)
      if (buttons::at(i).wasPressed()) {
        buttons::release();
        return i;
      }
  }
  return -1;
}

/** The chosen one of [rows], from [chosen] on; -1: none. */
static int choose(const std::string& title, const std::vector<screens::Row>& rows, int chosen) {
  for (;;) {
    screens::list(title, rows, chosen);
    const int button = choice();
    if (button == 1) return chosen;
    if (button != 2) return -1;
    chosen = (chosen + 1) % (int)rows.size();
  }
}

// ---- the language

static std::string nameOf(const std::string& language) { return language == "nl" ? "Nederlands" : "English"; }

static void languages() {
  static const std::vector<std::string> kAll = {"", "nl", "en"};   // the first: the robot's
  const Config c = config();
  const std::vector<screens::Row> rows = {{tx::asTheRobot, nameOf(c.robotLanguage)}, {nameOf(kAll[1]), ""}, {nameOf(kAll[2]), ""}};
  const int chosen = choose("Taal / Language", rows, (int)(std::find(kAll.begin(), kAll.end(), c.language) - kAll.begin()));
  if (chosen < 0) return;
  configure([chosen](Config& c) { c.language = kAll[chosen]; });
  robot::speak();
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
    if (buttons::at(0).wasPressed()) e.minus(), draw = true;
    if (buttons::at(2).wasPressed()) e.plus(), draw = true;
    if (buttons::at(1).wasPressed()) middle = millis();
    if (buttons::held(1, middle)) break;
    if (!middle || !buttons::at(1).wasReleased()) continue;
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

/** Without a name the end of its address, as it stands on the robot. */
static std::string nameOf(const std::string& name, const std::string& address) {
  return !name.empty() || address.size() < 5 ? name : tx::unnamed + " " + address.substr(address.size() - 5);
}

static void robots() {
  screens::busy(tx::searching);
  robot::off();
  static const bool classic = btClassicInUse();   // as Bluetooth was started
  std::vector<BtRobot> found = bt::search(robot::kind().bluetooth(), true);
  const Config before = config();
  std::vector<screens::Row> rows = {{tx::strongest, ""}};
  int chosen = 0;
  for (const BtRobot& r : found) {
    if (r.address == before.address) chosen = (int)rows.size();
    rows.push_back({nameOf(r.name, r.address), "", r.rssi});
  }
  if (!found.empty()) chosen = choose(tx::robotRow, rows, chosen);
  if (!found.empty() && chosen >= 0) {
    const BtRobot robot = chosen ? found[chosen - 1] : BtRobot();   // the first: none, so the strongest at the next connection
    configure([&robot](Config& c) {
      if (c.address != robot.address) c.memory.clear();   // of another one
      c.address = robot.address;
      c.name = robot.name;
      c.classic = robot.classic;
    });
    tell(tx::robotSaved, true);
    if (btClassicInUse() != classic) ESP.restart();   // LE only, or classic too, is chosen once: at the start
  }
  robot::on();
  if (found.empty()) tell(tx::noneFound, false);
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
      const bool pressed = buttons::at(i).wasPressed();
      if (pressed) side = now;
      if (!pressed && !(buttons::at(i).isPressed() && side && now - side > 450 && now - step > 90)) continue;
      i ? e.next() : e.prev();
      step = used = now;
      draw = true;
    }
    if (buttons::at(1).wasPressed()) middle = used = now;
    if (buttons::held(1, middle)) break;
    if (!middle || !buttons::at(1).wasReleased()) continue;
    middle = 0;
    draw = true;
    if (!e.press()) continue;
    password = e.text();
    return true;
  }
  buttons::release();
  return false;
}

static void wps() {
  screens::busy(tx::wpsPress, true);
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
  if (got >= 0) tell(got ? tx::wifiSaved + " " + name : tx::wpsFailed, got);
}

static void networks() {
  screens::busy(tx::scanningWifi);
  std::vector<network::Found> found;
  {
    const network::Alone alone;
    found = network::search();
  }
  std::vector<screens::Row> rows;
  int chosen = 0;
  for (const network::Found& f : found) {
    if (f.name == config().wifi) chosen = (int)rows.size();
    rows.push_back({f.name, "", f.rssi});
  }
  rows.push_back({tx::wpsRow, ""});
  chosen = choose(tx::wifiRow, rows, chosen);
  if (chosen < 0) return;
  if (chosen == (int)found.size()) return wps();
  std::string password;
  if (!found[chosen].open && !type(found[chosen].name, password)) return;
  const std::string name = found[chosen].name;
  screens::busy(tx::wifiConnecting);
  bool joined;
  {
    const network::Alone alone;
    joined = network::join(name, password);
    if (joined) saved(name, password);
  }
  tell(joined ? tx::wifiSaved + " " + name : tx::wifiFailed, joined);
}

/** The app finds the buttons on the wifi: once their API runs there is a QR code for that. */
static void app() {
  if (!server::running()) return tell(network::up() ? tx::apiNoRoom : tx::apiOffline, false);
  screens::link(network::name(), config().pin);
  buttons::wait(120000);
}

// ---- updates

static void update() {
  if (config().wifi.empty()) return tell(tx::noWifi, false);
  screens::busy(tx::checkingUpdate);
  const updates::Latest latest = updates::latest();
  switch (latest.is) {
    case updates::Is::Unknown: return tell(tx::noUpdateInfo, false);
    case updates::Is::Forged: return tell(tx::notTrusted, false);
    case updates::Is::Ours: return tell(tx::upToDate, true);
    case updates::Is::Newer: break;
  }
  screens::update(latest.release.version, kVersion);
  const int button = choice();
  if (button <= 0) return;
  screens::busy(tx::downloading);
  switch (updates::install(latest.release, false)) {
    case updates::Installed::Yes:
      tell(tx::restarting, true);
      ESP.restart();
      return;
    case updates::Installed::Forged: return tell(tx::notTrusted, false);
    default: return tell(tx::updateFailed, false);
  }
}

// ---- all of them

void settings() {
  for (int chosen = 0;;) {
    const Config c = config();
    std::vector<screens::Row> rows;
    std::vector<void (*)()> opens;
    const auto add = [&](const std::string& text, const std::string& value, void (*open)()) {
      rows.push_back({text, value});
      opens.push_back(open);
    };
    add(tx::robotRow, c.address.empty() ? tx::strongest : nameOf(c.name, c.address), robots);
    if (robot::hasPin()) add(tx::pinRow, std::string(c.pin.size(), '*'), [] { pin(tx::newPin); });
    add(tx::wifiRow, c.wifi.empty() ? tx::notSet : c.wifi, networks);
    add(tx::linkRow, "", app);
    add(tx::languageRow, c.language.empty() ? tx::asTheRobot : nameOf(c.language), languages);
    add(tx::versionRow, kVersion, update);
    chosen = choose(tx::settingsTitle, rows, chosen);
    if (chosen < 0) return;
    opens[chosen]();
  }
}

}  // namespace menus
