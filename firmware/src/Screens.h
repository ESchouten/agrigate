// What the screen shows: every screen drawn whole from what it is given. What happens on them: Commands.cpp
// (the robot does something) and Menus.cpp (settings).
#pragma once
#include <string>
#include <vector>

#include "Json.h"
#include "PinEditor.h"
#include "Robot.h"
#include "TextEditor.h"
#include "Texts.h"

namespace screens {

/** While it starts. */
void start(const std::string& version);

// ---- the robot
/** What home is about, and so what its buttons do. */
enum class Home {
  Routes,   // a tap starts one, and holding does the rest
  Drives,   // any button stops it
  Asks,     // whether to finish the route: a tap shows that question, holding does the rest
};
Home about(const robot::Seen& robot);
/** What came of the last command, under how the robot is now. */
struct Note {
  std::string about, text;   // "Route A", which is cut short when they do not fit; "started in 0.8 s"
  bool good = true;
};
/** [early]: a tap starts no route yet. */
void home(const robot::Seen& robot, const Note& note, bool early);
/** What the farm calls route [letter], as far as it can be written here; "" for nothing. */
std::string routeName(const robot::Seen& robot, char letter);
/** The same text as long as that screen is the same: for who draws it again when it changed. */
std::string homeText(const robot::Seen& robot, const Note& note, bool early);

/** Any button cancels it, when it can be. */
void progress(const std::string& title, const std::string& now, int done, int total, bool cancellable);
/** It went wrong: what, and what to do about it. Any button closes it. */
void failed(const std::string& what, const std::string& why);
/** "Finish the route?": left yes, right no, middle later. */
void finishRoute();

/** Driving by hand; [m] and [c]: "manual" and "charger" of the robot's panel (api/openapi.yaml). */
void manual(const agrigate::Json& m, bool driving);
void charger(const agrigate::Json& c, bool held);
constexpr uint32_t kDriveAfterMs = 400;   // the middle button held this long drives, for as long as it is held

// ---- settings
struct Row {
  std::string text, value;
  int rssi = 0;   // or this, when it is something in the air
};
/** Left back, middle this one, right the next one. */
void list(const std::string& title, const std::vector<Row>& rows, int chosen);
void pin(const PinEditor& e, const std::string& why);
void typing(const TextEditor& e, const std::string& network);
/** A QR code that adds this robot to the app. Any button closes it. */
void link(const std::string& name, const std::string& pin);
/** Left back, right install it. */
void update(const std::string& to, const std::string& from);

// ---- messages
/** Something goes on; with [stop] any button stops it. */
void busy(const std::string& what, bool stop = false);
/** A share of what is going on ([busy]), under it. */
void share(int done, int total);
/** Any button closes it. Bad news has a second line, on what to do about it. */
void notice(const std::string& what, bool good = true);

}  // namespace screens
