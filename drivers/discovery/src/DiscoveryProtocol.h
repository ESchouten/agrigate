// The robot's protocol: frames, what comes in, and its display. Pure C++17 without Bluetooth, so it
// builds and runs anywhere. The wire format and the screens: ../PROTOCOL.md.
#pragma once
#include <bitset>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace discovery {

/** Over Bluetooth LE it has the Nordic UART Service: written to rx, notifications from tx. It does not
 *  advertise that; its address starts with the prefix of its make. */
struct BleInfo { const char* service; const char* rx; const char* tx; const char* addressPrefix; };
constexpr BleInfo kBle = {"6e400001-b5a3-f393-e0a9-e50e24dcca9e", "6e400002-b5a3-f393-e0a9-e50e24dcca9e",
                          "6e400003-b5a3-f393-e0a9-e50e24dcca9e", "00:12:ff"};
/** Older robots speak classic Bluetooth instead: the serial port profile, with the same prefix and frames. */
constexpr const char* kSppService = "00001101-0000-1000-8000-00805f9b34fb";
/** The buttons (firmware/) keep their settings in flash under this name, since their first version. */
constexpr const char* kButtonsStore = "lely";

using Bytes = std::vector<uint8_t>;

/** The keys of its panel. */
enum class Key : uint16_t { Back = 1, Soft2 = 2, Soft1 = 4, Up = 8, Prog = 16, Down = 32, Soft3 = 64, Enter = 128, StartStop = 256 };

// ---- to the robot
Bytes lfw(uint16_t msgId, uint16_t address, uint16_t sender, const Bytes& payload = {});
Bytes computerType();                         // 2010
Bytes getNodeSetting();                       // 2000
Bytes askPermission(const Bytes& encPin);     // 2018 (empty: no PIN is set)
Bytes connectWithLevel(uint16_t level = 1);   // CAN [2,6,level] + [2,5]
Bytes connectPanel();                         // CAN [2,2] + [2,5]
Bytes reconnect();                            // CAN [2,1..], the answer to the robot's [2,0]
Bytes alive();                                // CAN [6,1]
Bytes aliveWithLevel(uint16_t level = 1);     // CAN [6,2,level]
Bytes canReady();                             // CAN [5,3]
Bytes imageVersion(const uint8_t v[9]);       // CAN [5,1,0,v0..4] + [5,1,1,v5..8]
Bytes contrast();                             // CAN [3,20,1,255]
enum class Press : uint16_t { Down = 0, Repeat = 1, Up = 7 };
Bytes key(Press how, Key k);

/** The PIN as 2018 carries it: AES-128-CBC, zero IV, PKCS7, with a fixed key. "" is none. */
Bytes encryptPin(const char* pin);

// ---- from the robot
struct Message {
  uint16_t id;
  Bytes payload;
};

/** Makes messages of what arrives, in pieces of any size. */
class Parser {
 public:
  std::vector<Message> feed(const uint8_t* data, size_t len);

 private:
  Bytes buf_;
};

// ---- its display
/** Driving by hand: the L and R boxes are inverted (op 37) while that motor is on; the picture in the
 *  middle box is 16 forward, 15 backward. 1 / 0, -1 unknown. */
struct ManualState { int left = -1, right = -1, forward = -1; };
/** The way onto the charger: its side, an inverted L or R box (1 / 0), and the battery's figures as they are shown. */
struct ChargerState { int left = 0, right = 0; std::string volt, amp; };

/** Its display as it is drawn, in its own pixels: what a user interface needs to show it as the robot does. */
struct Display {
  static constexpr int kWidth = 128, kHeight = 64, kCharWidth = 6, kCharHeight = 8;
  struct Area { int y, x, h, w; };
  struct Text { int y, x; std::string text; };      // a character is 6 wide and 8 high
  struct Picture { int y, x, number; };             // one of the robot's own pictures
  std::vector<Text> texts;                          // no two in the same place
  std::vector<Area> inverted, frames;               // inverted: no two of them overlap
  std::vector<Picture> pictures;
};

/** The route, 0 to 3, that a row of the route menu is about ("A ->  1  2  3"); -1 for any other row. */
int routeOf(const std::string& row);

class Screen {
 public:
  /** One CAN record with d[0] == 3. */
  void feed(const uint8_t d[8]);

  std::vector<std::pair<int, std::string>> rows() const;   // top to bottom, each with its y
  std::vector<std::string> lines() const;   // the same without that
  std::string row(int y, int fromX = 0) const;   // what is written at that y, its parts in order
  std::string text() const;                 // the same, one below the other
  std::string highlighted() const;          // the selected row, "" when there is none
  int highlightedRow() const;               // its y; -1 for none, or more than one
  int topRow() const;                       // the y of the first text below the title, -1 for none
  std::string valueAt(int y) const;         // what a row says to the right of its label (x > 8)
  Display display() const;
  int schedule() const;                     // 1 on, 0 off, -1 not shown
  ManualState manual() const;               // means something on that screen only
  ChargerState charger() const;             // the same
  /** The robot's own language by the words it shows, "nl" or "en"; "" when it is not known. Only to
   *  choose the language of a user interface: a screen is never recognised by its words. */
  std::string language() const;

  // Which screen this is, by its layout: that is the same in every language of the robot.
  bool isHome() const;        // a clock with ON or OFF on top, and labels at x = 4
  bool isRouteMenu() const;   // four rows, "A ->" to "D ->"
  /** On the route menu: what each route, A to D, is made of ("2 3"). */
  std::vector<std::string> routeContents() const;
  bool isMainMenu() const;    // six rows from the top, no title and no clock
  bool isQuestion() const;    // two answers on the bottom row: left (soft1) and right (soft3)
  /** After a stop: "finish the route?" with three answers, yes (soft1), pause (soft2) and no (soft3). */
  bool isStopQuestion() const;
  bool isSplash() const;      // the picture (10) that fills the display for a second at every connection
  bool isManual() const;      // the picture of the direction at the bottom
  /** One answer left and right on the bottom row, the side of the charger, and a voltage ("12.9 V"),
   *  which no question has. */
  bool isCharger() const;
  bool isDriving() const;     // a title with "->", no clock, and labels at x = 4

  /** Counts what was drawn, but for the clock and the battery's voltage. */
  uint32_t version() const { return version_; }
  /** Every screen is drawn in a fixed order: the last piece of the home screen, a menu or a question is
   *  there. False for other screens, and once one changed in place (a selection that moved): where the
   *  drawing of those ends is not known. */
  bool drawn() const;

 private:
  struct Item { std::string text; uint32_t order; };   // order: what was drawn later lies on top
  using Items = std::map<std::pair<int, int>, Item>;
  void put(int y, int x, const std::string& text, bool inverse);
  /** Sets, clears or flips the pixels of an area; true when one of them changed. */
  enum class Paint { Clear, Set, Flip };
  bool paint(const Display::Area& a, Paint how);
  bool inverted(int y, int x) const { return y >= 0 && y < Display::kHeight && x >= 0 && x < Display::kWidth && inverted_[(size_t)(y * Display::kWidth + x)]; }
  int rowItems(int y0, int y1, int x0, int x1) const;  // how many texts lie there

  Items items_;                                        // (y, x) -> text
  std::vector<Display::Area> frames_;
  std::bitset<Display::kWidth * Display::kHeight> inverted_;   // the selected row, the field that is changed, a box that is on
  std::map<std::pair<int, int>, int> images_;          // (y, x) -> the picture's number (op 36)
  bool inText_ = false, curInverse_ = false;
  int curX_ = 0, curY_ = 0;
  uint32_t order_ = 0;
  std::string buf_;
  uint32_t version_ = 0;
  bool whole_ = false;   // nothing was replaced since it was cleared (op 1)
};

/** What the home screen says, and as far as it goes the others. */
struct Status {
  int schedule = -1;              // 1 on, 0 off, -1 unknown
  std::string clock, nextRun, route, action;
  int step = -1;                  // of the route that runs
  int number = -1;                // of the run, or of the last one
  int batteryMv = -1;
  bool busy = true;               // it is not on its home screen or in the route menu
  bool driving = false;           // a route runs, on its own screen or, one of its schedule, on the home screen
  bool stopQuestion = false;      // it was stopped, and asks whether to finish it
  std::string language;           // Screen::language()
};
Status parseStatus(const Screen& s);

}  // namespace discovery
