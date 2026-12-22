// The Agrigate buttons: an M5Stack Basic next to a barn robot. Left, middle and right start route A, B and C, or
// stop the one that runs. Held for a second and a half: left the schedule on or off, middle driving by hand,
// right the settings. A press always acts at once: the screen dims, but never goes off.
//
//   Robot       the robot, through the same core as the apps (core/agrigate.h); BtLink its Bluetooth
//   Commands    what it does, on the screen          Menus     the settings
//   Screens     every screen; Ui how they are drawn  Buttons   the three of them, and the light
//   Network     the wifi; Server the API on it       Updates   the device's own
//   Config      what it keeps in its flash           Log       what it did
#include <M5Unified.h>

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
extern const char* const kVersion;
extern const long kBuild;
const char* const kVersion = FW_VERSION;
const long kBuild = FW_BUILD;

/** Arduino asks this before setup(): Bluetooth starts with its classic side only for a robot that needs it, or
 *  when none is chosen yet. Without it there is 20 KB more for the wifi. */
bool btClassicInUse() {
  const Config c = config();
  return c.classic || c.address.empty();
}

static std::string shown;   // on the home screen; "": something else is on

/** The home screen, when it is not there or the robot is not as it shows. */
static void home() {
  const robot::Seen s = robot::seen();
  const agrigate::Cleaning c = s.machine.cleaning.value_or(agrigate::Cleaning());
  const bool reading = s.machine.running && s.machine.running->what == "refresh";
  const std::string now = screens::homeText(c, s.age(), reading);
  if (now == shown) return;
  shown = now;
  screens::home(c, s.age(), reading);
}

/** The words, and what the core tells, in the language of the robot's display. */
static void language() {
  const robot::Seen s = robot::seen();
  const std::string of = s.machine.cleaning ? s.machine.cleaning->language : "";
  if (of.empty() || s.machine.running || &textsFor(of.c_str()) == tx) return;
  tx = &textsFor(of.c_str());
  configure([](Config& c) { c.language = tx->code; });
  robot::off();
  robot::on();
}

void setup() {
  M5.begin(M5.config());
  ui::begin();
  Serial.begin(115200);
  logged::start(kVersion);
  tx = &textsFor(config().language.c_str());
  buttons::wake();
  // Bluetooth first, and it stays on: next to the wifi and the API there is no room for its start (core dump
  // of 2026-11-17). When it has to start again, the wifi goes off for it and comes back.
  bt::makeRoom = network::off;
  bt::quiet = network::quiet;
  bt::start();
  sayMemory("Bluetooth");
  robot::beat = server::live;
  if (const std::string to = config().updated; !to.empty()) {   // the first start after an update
    configure([](Config& c) { c.updated.clear(); });
    screens::notice(tx->updateTitle, std::string(tx->updatedTo) + " " + to, screens::Mood::Good);
    buttons::wait(3000);
  }
  robot::on();
  if (config().pin.empty()) menus::pin(tx->enterPin);
}

void loop() {
  static uint32_t since[3] = {0, 0, 0};   // down, on this screen
  buttons::read();
  buttons::dim();
  network::tick();
  if (commands::fromOutside()) shown.clear();
  if (updates::tick()) {   // the press that stopped it counts
    shown.clear();
    for (int i = 0; i < 3; i++) since[i] = buttons::all[i]->isPressed() ? millis() : 0;
  }
  language();
  bool down = false;
  for (int i = 0; i < 3; i++) {
    m5::Button_Class& b = *buttons::all[i];
    down = down || b.isPressed();
    if (b.wasPressed()) since[i] = millis();
    const bool held = buttons::held(i, since[i]);
    if (!held && !(since[i] && b.wasReleased())) continue;
    if (!held) commands::route("ABC"[i]);
    else if (i == 0) commands::schedule();
    else if (i == 1) commands::manual();
    else menus::settings();
    buttons::release();
    buttons::wake();
    for (uint32_t& s : since) s = 0;
    shown.clear();
    return;
  }
  if (!down) home();   // a hold key that fills up is not drawn anew
  delay(10);
}
