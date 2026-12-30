// The Agrigate buttons for a manure robot, on an M5Stack Basic. Left, middle and right start route A, B and C;
// while one runs each of them stops it. Held for a second and a half: left the schedule on or off, middle driving
// by hand, right the settings. A press always acts at once: the screen dims, but never goes off.
//
//   Robot       the robot, through the same core as the apps (core/agrigate.h); BtLink its Bluetooth
//   Commands    what it does, on the screen          Menus     the settings
//   Screens     every screen; Ui how they are drawn  Buttons   the three of them, and the light
//   WifiLink    the wifi; ApiServer the API on it    Updates   the device's own
//   Config      what it keeps in its flash           Log       what it did
//
// Another kind of machine gets its own Commands and home screen in this same firmware, by the driver of the one
// that was found (Robot.cpp): then nobody can install the wrong one, and an M5Stack in use gets it as an update.
// One without a PIN needs an access code of the buttons' own for the API (PinGate.h).
#include <M5Unified.h>

#include <utility>

#include "ApiServer.h"
#include "BtLink.h"
#include "Buttons.h"
#include "Commands.h"
#include "Config.h"
#include "Log.h"
#include "Menus.h"
#include "Robot.h"
#include "Screens.h"
#include "Ui.h"
#include "Updates.h"
#include "WifiLink.h"

#ifndef FW_VERSION   // version.py: the apps' version and its build
#define FW_VERSION "dev"
#define FW_BUILD 0
#endif
const char* const kVersion = FW_VERSION;
const long kBuild = FW_BUILD;

bool btClassicInUse() {
  const Config c = config();
  return c.classic || c.address.empty();
}

static std::string shown;   // on the home screen; "": something else is on
static screens::Home about = screens::Home::Routes;   // that screen, so what a button does
static uint32_t aboutSince = 0;
/** A tap this soon after another screen starts no route: it was meant for that one, where "back" is the button of
 *  route A. Their keys are grey until then. Holding a button works at once, and so does a stop. */
static constexpr uint32_t kEarlyMs = 2000;
static bool early = false;

/** The home screen, when it is not there or the robot is not as it shows. True: the buttons do something else now. */
static bool home() {
  const robot::Seen s = robot::seen();
  const screens::Note news = commands::news();
  const screens::Home before = std::exchange(about, screens::about(s));
  const bool routes = about == screens::Home::Routes;
  if (about != before || (routes && shown.empty())) aboutSince = millis();
  early = routes && millis() - aboutSince < kEarlyMs;
  const std::string now = screens::homeText(s, news, early);
  if (now != std::exchange(shown, now)) screens::home(s, news, early);
  return about != before;
}

/** The robot's language is known once it was read. */
static void language() {
  static std::string last;
  const robot::Seen s = robot::seen();
  if (s.machine.language.empty() || s.machine.running || s.machine.language == last) return;
  last = s.machine.language;
  configure([](Config& c) { c.robotLanguage = last; });
  robot::speak();
}

void setup() {
  auto cfg = M5.config();
  cfg.internal_imu = false;
  cfg.internal_mic = false;
  cfg.internal_rtc = false;
  M5.begin(cfg);
  beginBeeps();
  ui::begin();
  screens::start(kVersion);
  Serial.begin(115200);
  logged::start(kVersion);
  tx::dutch = config().dutch();
  buttons::wake();
  // Bluetooth first, and it stays on: next to the wifi and the API there is no room for its start. When it has to
  // start again, the wifi goes off for it and comes back.
  bt::makeRoom = network::off;
  bt::quiet = network::quiet;
  bt::start();
  sayMemory("Bluetooth");
  robot::beat = server::live;
  if (const std::string to = config().updated; !to.empty()) {   // the first start after an update
    configure([](Config& c) { c.updated.clear(); });
    screens::notice(tx::updatedTo + " " + to);
    buttons::wait(3000);
  }
  robot::on();
  if (robot::hasPin() && config().pin.empty()) menus::pin(tx::pinOf + " " + robot::kind().name + ":");
}

void loop() {
  static uint32_t since[3] = {0, 0, 0};   // down, on this screen
  static uint32_t lastRev = ~0u, lastTick = 0;
  buttons::read();
  const uint32_t now = millis(), rev = robot::revision();
  const bool due = now - lastTick >= 250;
  if (due) {
    lastTick = now;
    if (about == screens::Home::Routes) buttons::dim();
    network::tick();
    if (updates::tick()) {
      shown.clear();
    } else {   // it may have looked for one, unseen: a press meanwhile was meant for this screen
      for (int i = 0; i < 3; i++)
        if (!since[i] && buttons::at(i).isPressed()) since[i] = millis();
    }
  }
  const bool changed = rev != lastRev || shown.empty() || due;
  if (changed) {
    lastRev = rev;
    if (commands::fromOutside()) shown.clear();
    language();
  }
  bool down = false;
  for (int i = 0; i < 3; i++) {
    m5::Button_Class& b = buttons::at(i);
    down = down || b.isPressed();
    if (b.wasPressed()) since[i] = millis();
    if (about == screens::Home::Drives) {   // at once, by any of them; but not by who still pressed to start it
      if (!b.wasPressed() || millis() - aboutSince < buttons::kMeantMs) continue;
      commands::stop();
    } else {
      const bool held = buttons::held(i, since[i]);
      if (!held && !(since[i] && b.wasReleased())) continue;
      if (!held && (early || shown.empty())) {
        since[i] = 0;
        continue;
      }
      if (held) i == 0 ? commands::schedule() : i == 1 ? commands::manual() : menus::settings();
      else if (about == screens::Home::Asks) commands::answer();
      else commands::route("ABC"[i]);
    }
    buttons::release();
    buttons::wake();
    for (uint32_t& s : since) s = 0;
    shown.clear();
    return;
  }
  if (!down && changed && home())   // what holding does fills up on the one that is there
    for (uint32_t& s : since) s = 0;
  delay(10);
}
