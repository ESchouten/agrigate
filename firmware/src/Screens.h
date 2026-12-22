// What the screen shows: every screen drawn whole from what it is given. What happens on them: Commands.cpp
// (the robot does something) and Menus.cpp (settings).
#pragma once
#include <optional>
#include <string>
#include <vector>

#include "Config.h"
#include "Json.h"
#include "Model.h"
#include "PinEditor.h"
#include "TextEditor.h"
#include "Texts.h"

/** The words on the screen: in the robot's language. */
inline const Texts* tx = &kNl;

namespace screens {

/** How long a result stays, unless a button closes it. */
constexpr uint32_t kResultMs = 20000;

// ---- the robot
/** Home: the robot as it was last seen, [age] milliseconds ago (-1: that is not known), the three things to
 *  hold a button for, and the three routes. [reading]: it is read right now. */
void home(const agrigate::Cleaning& c, int64_t age, bool reading);
/** The same screen gives the same text: for who draws it again when it changed. */
std::string homeText(const agrigate::Cleaning& c, int64_t age, bool reading);

void progress(const std::string& title, const std::string& now, int done, int total, bool cancellable);
/** With [detail], or else with what the robot shows. */
void result(const std::string& title, bool good, const std::string& heading, const agrigate::Cleaning& c, const std::string& detail);
/** "Finish the route?": left yes, right no, middle later. */
void finishRoute();

/** Driving by hand; [m] and [c]: "manual" and "charger" of the robot's panel (api/openapi.yaml). */
void manual(const agrigate::Json& m, bool driving);
void charger(const agrigate::Json& c, bool held);
constexpr uint32_t kDriveAfterMs = 400;   // the middle button held this long drives, for as long as it is held

// ---- settings
void settings(const Config& c, const std::string& version);
/** With a QR code that adds this robot to the app, as large as fits; or [noApi], why there is none. */
void wifi(const Config& c, const std::string& version, const std::string& name, const std::string& noApi);
void pin(const PinEditor& e, const std::string& why);
void typing(const TextEditor& e, const std::string& network);
/** Left the next one, middle this one, right back. */
void list(const std::string& title, const std::vector<std::string>& lines, int chosen);
void update(const std::string& to, const std::string& from);

// ---- messages
void busy(const std::string& title, const std::string& what, const char* below = nullptr);
/** A share of what is going on ([busy]), under it. */
void share(int done, int total);
enum class Mood { Plain, Good, Bad };
void notice(const std::string& title, const std::string& what, Mood mood);

}  // namespace screens
