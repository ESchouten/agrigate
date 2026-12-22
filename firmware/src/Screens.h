// What the screen shows: every screen drawn whole from what it is given. What happens on them: Commands.cpp
// (the robot does something) and Menus.cpp (settings).
#pragma once
#include <string>
#include <vector>

#include "Json.h"
#include "Model.h"
#include "PinEditor.h"
#include "TextEditor.h"
#include "Texts.h"

/** The words on the screen: in the robot's language. */
inline const Texts* tx = &kNl;

namespace screens {

// ---- the robot
/** What home is about, and so what its buttons do. */
enum class Home {
  Routes,   // a tap starts one, and holding does the rest
  Drives,   // any button stops it
  Asks,     // whether to finish the route: a tap shows that question, holding does the rest
};
/** [age]: how many milliseconds ago it was read; -1: that is not known. */
Home about(const agrigate::Machine& robot, int64_t age);
/** What came of the last command, under how the robot is now. */
struct Note {
  std::string text;
  bool good = true;
};
void home(const agrigate::Machine& robot, int64_t age, const Note& note);
/** The same screen gives the same text: for who draws it again when it changed. */
std::string homeText(const agrigate::Machine& robot, int64_t age, const Note& note);

/** Any button cancels it, when it can be. */
void progress(const std::string& title, const std::string& now, int done, int total, bool cancellable, bool drives = false);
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
/** Left the next one, middle this one, right back. */
void list(const std::string& title, const std::vector<Row>& rows, int chosen);
void pin(const PinEditor& e, const std::string& why);
void typing(const TextEditor& e, const std::string& network);
/** A QR code that adds this robot to the app. Any button closes it. */
void link(const std::string& name, const std::string& pin);
/** Right: back; the others: install it. */
void update(const std::string& to, const std::string& from);

// ---- messages
/** Something goes on; with [stop] any button stops it. */
void busy(const std::string& what, bool stop = false);
/** A share of what is going on ([busy]), under it. */
void share(int done, int total);
/** Any button closes it. Bad news has a second line, on what to do about it. */
void notice(const std::string& what, bool good = true);

}  // namespace screens
