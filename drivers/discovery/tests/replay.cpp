// Gives the records of a real robot's screen (captures/*.txt) to the driver's Screen, and prints what it
// recognises after each block. Run by test_core.py, or by hand: replay < captures/<file>.txt
// With "display": what is on the display then, a line for each text, inverted area, frame and picture.
#include <cstdio>
#include <iostream>
#include <sstream>
#include <string>

#include "DiscoveryProtocol.h"

using namespace discovery;

static void report(const Screen& s, const std::string& block) {
  if (block.empty()) return;
  Status st = parseStatus(s);
  ManualState m = s.manual();
  const char* kind = s.isHome() ? "home" : s.isRouteMenu() ? "routemenu" : s.isMainMenu() ? "mainmenu"
                     : s.isManual() ? "manual" : s.isQuestion() ? "question" : "other";
  printf("%s | %s | schedule=%d next=%s route=%s batt=%d | sel=%d '%s' top=%d", block.c_str(), kind, st.schedule,
         st.nextRun.c_str(), st.route.c_str(), st.batteryMv, s.highlightedRow(), s.highlighted().c_str(), s.topRow());
  printf(" | lang=%s", s.language().c_str());
  if (s.isManual()) printf(" | L=%d R=%d fwd=%d", m.left, m.right, m.forward);
  printf("\n");
}

static void draw(const Screen& s, const std::string& block) {
  const Display d = s.display();
  printf("== %s\n", block.c_str());
  for (const auto& t : d.texts) printf("text %d %d %s\n", t.y, t.x, t.text.c_str());
  for (const auto& a : d.inverted) printf("inverted %d %d %d %d\n", a.y, a.x, a.h, a.w);
  for (const auto& a : d.frames) printf("frame %d %d %d %d\n", a.y, a.x, a.h, a.w);
  for (const auto& p : d.pictures) printf("picture %d %d %d\n", p.y, p.x, p.number);
}

int main(int argc, char**) {
  Screen s;
  std::string line, block;
  int capture = 0;
  while (std::getline(std::cin, line)) {
    if (line.rfind("=== raw capture", 0) == 0) { s = Screen(); capture++; continue; }
    if (line.rfind("===== ", 0) == 0) {   // "===== na enter =====": the records below belong to it
      block = std::to_string(capture) + ":" + line.substr(6, line.size() - 12);
      continue;
    }
    if (line.rfind("raw: ", 0) != 0) continue;
    std::istringstream in(line.substr(5));
    std::string hex;
    while (in >> hex) {
      if (hex.size() != 16) continue;
      uint8_t d[8];
      for (int i = 0; i < 8; i++) d[i] = (uint8_t)std::stoi(hex.substr(2 * i, 2), nullptr, 16);
      s.feed(d);
    }
    if (argc > 1) draw(s, block);
    else report(s, block);
  }
}
