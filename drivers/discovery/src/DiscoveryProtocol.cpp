#include "DiscoveryProtocol.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace discovery {
namespace {

constexpr uint16_t kCanMsg = 1536, kCanAddr = 245, kApp = 244, kNode = 57;
constexpr uint32_t kPanel = 1022;

void put16(Bytes& b, uint16_t v) { b.push_back(v & 0xFF); b.push_back(v >> 8); }

/** One CAN record of 16 bytes: id u32, 8 bytes of data, their length, 3 of nothing. */
void canRecord(Bytes& out, const Bytes& data, uint8_t length) {
  out.push_back(kPanel & 0xFF); out.push_back((kPanel >> 8) & 0xFF);
  out.push_back(0); out.push_back(0);
  for (size_t i = 0; i < 8; i++) out.push_back(i < data.size() ? data[i] : 0);
  out.push_back(length); out.push_back(0); out.push_back(0); out.push_back(0);
}

Bytes canMsg(std::initializer_list<std::pair<Bytes, uint8_t>> recs) {
  Bytes payload;
  for (auto& r : recs) canRecord(payload, r.first, r.second);
  return lfw(kCanMsg, kCanAddr, kApp, payload);
}

Bytes u16pair(uint16_t a, uint16_t b) { Bytes x; put16(x, a); put16(x, b); return x; }
const std::pair<Bytes, uint8_t> kTail = {u16pair(1282, 0), 2};   // [2,5]

std::string lower(std::string s) {
  for (auto& c : s) c = (char)std::tolower((unsigned char)c);
  return s;
}

std::string trim(const std::string& s) {
  size_t a = s.find_first_not_of(' '), b = s.find_last_not_of(' ');
  return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

/** Whether [text] is UTF-8, as robots with more languages write it ("Français"). */
bool isUtf8(const std::string& text) {
  for (size_t i = 0; i < text.size();) {
    const auto c = (uint8_t)text[i];
    const size_t more = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : 9;
    if (i + more >= text.size()) return false;
    for (size_t k = 1; k <= more; k++)
      if (((uint8_t)text[i + k] & 0xC0) != 0x80) return false;
    i += more + 1;
  }
  return true;
}

/** What the robot wrote, as UTF-8: what is not that is taken to be Latin-1. */
std::string utf8(const std::string& written) {
  if (isUtf8(written)) return written;
  std::string text;
  for (const char c : written) {
    const auto letter = (uint8_t)c;
    if (letter < 0x80) text += c;
    else (text += (char)(0xC0 | letter >> 6)) += (char)(0x80 | (letter & 0x3F));
  }
  return text;
}

/** The letters of UTF-8, one by one: each has a place of its own on the display. */
std::vector<std::string> letters(const std::string& text) {
  std::vector<std::string> all;
  for (const char c : text) {
    if (all.empty() || ((uint8_t)c & 0xC0) != 0x80) all.emplace_back();
    all.back() += c;
  }
  return all;
}

size_t letterCount(const std::string& text) {
  size_t n = 0;
  for (const char c : text)
    if (n == 0 || ((uint8_t)c & 0xC0) != 0x80) n++;
  return n;
}

/** "20:21:19  ON" */
bool startsWithClock(const std::string& line) { return line.size() >= 10 && line[2] == ':' && line[5] == ':'; }

/** [text] without its spaces: the robot fills its rows out with them. */
std::string compact(const std::string& text) {
  std::string o;
  for (char c : text)
    if (c != ' ') o += c;
  return o;
}

}  // namespace

int routeOf(const std::string& row) {
  const std::string r = compact(row);
  return r.size() >= 3 && r[0] >= 'A' && r[0] <= 'D' && r.compare(1, 2, "->") == 0 ? r[0] - 'A' : -1;
}

Bytes lfw(uint16_t msgId, uint16_t address, uint16_t sender, const Bytes& payload) {
  Bytes b;
  put16(b, msgId); put16(b, address); put16(b, sender); put16(b, (uint16_t)payload.size());
  b.insert(b.end(), payload.begin(), payload.end());
  return b;
}

Bytes computerType() { return lfw(2010, kNode, kNode, {1, 1}); }
Bytes getNodeSetting() { return lfw(2000, kNode, kApp); }
Bytes askPermission(const Bytes& encPin) { return lfw(2018, kNode, kApp, encPin); }
Bytes connectWithLevel(uint16_t level) { return canMsg({{u16pair(1538, level), 3}, kTail}); }
Bytes connectPanel() { return canMsg({{u16pair(514, 0), 2}, kTail}); }
Bytes reconnect() { return canMsg({{u16pair(258, 0), 3}, kTail}); }
Bytes alive() { return canMsg({{u16pair(262, 0), 2}}); }
Bytes aliveWithLevel(uint16_t level) { return canMsg({{u16pair(518, level), 3}}); }
Bytes canReady() { return canMsg({{Bytes{5, 3}, 2}}); }
Bytes contrast() { return canMsg({{Bytes{3, 20, 1, 255}, 4}}); }
Bytes imageVersion(const uint8_t v[9]) {
  return canMsg({{Bytes{5, 1, 0, v[0], v[1], v[2], v[3], v[4]}, 8},
                 {Bytes{5, 1, 1, v[5], v[6], v[7], v[8], 0}, 7}});
}
Bytes key(Press how, Key k) { return canMsg({{u16pair((uint16_t)how, (uint16_t)k), 4}}); }

std::vector<Message> Parser::feed(const uint8_t* data, size_t len) {
  buf_.insert(buf_.end(), data, data + len);
  std::vector<Message> out;
  while (buf_.size() >= 8) {
    uint16_t n = buf_[6] | (buf_[7] << 8);
    if (buf_.size() < 8u + n) break;
    out.push_back({(uint16_t)(buf_[0] | buf_[1] << 8), Bytes(buf_.begin() + 8, buf_.begin() + 8 + n)});
    buf_.erase(buf_.begin(), buf_.begin() + 8 + n);
  }
  return out;
}

// ---- Screen -------------------------------------------------------------------
// The home screen writes its clock again every second and the battery's voltage about every 250 ms
// (tests/captures): a text in the same place with the same length is such a figure, and does not count
// as drawing. The screen is whole_ until something on it is taken away or replaced (a selection that
// moved, another picture): from then on it is no longer its first drawing.
void Screen::put(int y, int x, const std::string& text, bool inverse) {
  const Display::Area cells{y, x, Display::kCharHeight, Display::kCharWidth * (int)letterCount(text)};
  // A text wipes what is under it. So a row that is drawn again loses its selection (in some menus the robot
  // draws all rows, then inverts only the new one), and a field that blinks is only that.
  if (paint(cells, inverse ? Paint::Set : Paint::Clear) && !inverse) { version_++; whole_ = false; }
  // a field within a row that was written as one text: it is a part of that
  for (auto it = items_.lower_bound({y, 0}); it != items_.end() && it->first.first == y && it->first.second <= x; ++it) {
    const int from = (x - it->first.second) / Display::kCharWidth;
    std::vector<std::string> row = letters(it->second.text), field = letters(text);
    if (it->first.second == x || (x - it->first.second) % Display::kCharWidth || from + field.size() > row.size()) continue;
    std::copy(field.begin(), field.end(), row.begin() + from);
    it->second.text.clear();
    for (const auto& letter : row) it->second.text += letter;
    return;
  }
  auto it = items_.find({y, x});
  if (it == items_.end()) version_++;
  else if (it->second.text.size() != text.size()) { version_++; whole_ = false; }
  items_[{y, x}] = {text, ++order_};
}

bool Screen::paint(const Display::Area& a, Paint how) {
  bool changed = false;
  for (int y = std::max(0, a.y); y < std::min(Display::kHeight, a.y + a.h); y++)
    for (int x = std::max(0, a.x); x < std::min(Display::kWidth, a.x + a.w); x++) {
      auto pixel = inverted_[(size_t)(y * Display::kWidth + x)];
      const bool to = how == Paint::Flip ? !pixel : how == Paint::Set;
      changed = changed || pixel != to;
      pixel = to;
    }
  return changed;
}

void Screen::feed(const uint8_t d[8]) {
  if (d[0] != 3) return;
  uint8_t op = d[1];
  if (op == 1) {
    items_.clear(); frames_.clear(); images_.clear(); inverted_.reset();
    version_++;
    whole_ = true;
  } else if (op == 36) {                       // one of the robot's pictures: y, x, number
    auto it = images_.find({d[2], d[3]});
    if (it == images_.end()) version_++;
    else if (it->second != d[4]) { version_++; whole_ = false; }
    images_[{d[2], d[3]}] = d[4];
  } else if (op == 30) {                       // text start: y, x, inverse
    inText_ = true; curY_ = d[2]; curX_ = d[3]; curInverse_ = d[4] == 1; buf_.clear();
  } else if (op == 31 && inText_) {            // a piece of it, until a 0
    for (int i = 2; i < 8; i++) {
      if (d[i] == 0) {
        // labels of more lines: '\r' between them, 8 px a line
        size_t start = 0; int line = 0;
        while (true) {
          size_t cr = buf_.find('\r', start);
          put(curY_ + 8 * line, curX_, utf8(buf_.substr(start, cr == std::string::npos ? std::string::npos : cr - start)), curInverse_);
          if (cr == std::string::npos) break;
          start = cr + 1; line++;
        }
        inText_ = false;
        break;
      }
      buf_ += (char)d[i];
    }
  } else if (op == 32) {                       // one letter: y, x, inverse, letter
    put(d[2], d[3], utf8(std::string(1, (char)d[5])), d[4] == 1);
  } else if (op == 13 || op == 15 || op == 33 || op == 37) {
    version_++;
    const Display::Area a{d[2], d[3], d[4], d[5]};
    if (op == 33) {
      auto same = [&a](const Display::Area& b) { return b.y == a.y && b.x == a.x && b.h == a.h && b.w == a.w; };
      if (std::none_of(frames_.begin(), frames_.end(), same)) frames_.push_back(a);
    } else if (op == 15) {
      paint(a, Paint::Set);
    } else if (op == 37) {                     // inverts: the same area again undoes it
      if (inverted(a.y, a.x)) whole_ = false;
      paint(a, Paint::Flip);
    } else {                                   // wipes an area: what is in it goes
      auto inside = [&a](const std::pair<int, int>& at) { return at.second >= a.x && at.second < a.x + a.w && at.first >= a.y - 2 && at.first <= a.y + a.h; };
      for (auto it = items_.begin(); it != items_.end();) it = inside(it->first) ? (whole_ = false, items_.erase(it)) : std::next(it);
      for (auto it = images_.begin(); it != images_.end();) it = inside(it->first) ? (whole_ = false, images_.erase(it)) : std::next(it);
      if (paint(a, Paint::Clear)) whole_ = false;
    }
  }
}

/** Texts that lie partly over each other: of the one that was drawn first only what can still be seen. */
Display Screen::display() const {
  Display out;
  struct Cell { std::string letter; uint32_t order; };
  std::map<std::pair<int, int>, Cell> cells;   // (y, x) of every letter
  std::vector<std::pair<std::pair<int, int>, const Item*>> drawn;
  for (const auto& kv : items_) drawn.push_back({kv.first, &kv.second});
  std::sort(drawn.begin(), drawn.end(), [](const auto& a, const auto& b) { return a.second->order < b.second->order; });
  for (const auto& [at, item] : drawn) {
    int x = at.second;
    for (const auto& letter : letters(item->text)) {
      for (auto it = cells.lower_bound({at.first - Display::kCharHeight + 1, 0}); it != cells.end() && it->first.first < at.first + Display::kCharHeight;)
        it = std::abs(it->first.second - x) < Display::kCharWidth ? cells.erase(it) : std::next(it);
      cells[{at.first, x}] = {letter, item->order};
      x += Display::kCharWidth;
    }
  }
  std::pair<int, int> next{-1, -1};
  for (const auto& [at, cell] : cells) {
    if (at != next) out.texts.push_back({at.first, at.second, ""});
    out.texts.back().text += cell.letter;
    next = {at.first, at.second + Display::kCharWidth};
  }
  for (Display::Text& t : out.texts) {   // the spaces around it say nothing: no one draws them
    const size_t from = t.text.find_first_not_of(' ');
    if (from == std::string::npos) { t.text.clear(); continue; }
    t.x += Display::kCharWidth * (int)from;
    t.text = t.text.substr(from, t.text.find_last_not_of(' ') + 1 - from);
  }
  out.texts.erase(std::remove_if(out.texts.begin(), out.texts.end(), [](const Display::Text& t) { return t.text.empty(); }), out.texts.end());
  for (int y = 0; y < Display::kHeight; y++)
    for (int x = 0; x < Display::kWidth; x++) {
      if (!inverted(y, x)) continue;
      const int from = x;
      while (inverted(y, x)) x++;
      auto above = std::find_if(out.inverted.begin(), out.inverted.end(), [&](const Display::Area& a) { return a.y + a.h == y && a.x == from && a.w == x - from; });
      if (above != out.inverted.end()) above->h++;
      else out.inverted.push_back({y, from, 1, x - from});
    }
  out.frames = frames_;
  for (const auto& kv : images_) out.pictures.push_back({kv.first.first, kv.first.second, kv.second});
  return out;
}

std::string Screen::row(int y, int fromX) const {
  std::string text;
  for (auto it = items_.lower_bound({y, fromX}); it != items_.end() && it->first.first == y; ++it) text += (text.empty() ? "" : " ") + it->second.text;
  return trim(text);
}

std::vector<std::pair<int, std::string>> Screen::rows() const {
  std::vector<std::pair<int, std::string>> all;
  for (auto it = items_.begin(); it != items_.end(); it = items_.lower_bound({it->first.first + 1, 0})) {
    std::string text = row(it->first.first);
    if (!text.empty()) all.emplace_back(it->first.first, std::move(text));
  }
  return all;
}

std::vector<std::string> Screen::lines() const {
  std::vector<std::string> all;
  for (auto& [y, text] : rows()) all.push_back(std::move(text));
  return all;
}

std::string Screen::text() const {
  std::string s;
  for (auto& l : lines()) s += (s.empty() ? "" : "\n") + l;
  return s;
}

std::string Screen::highlighted() const {
  const int y = highlightedRow();
  return y < 0 ? "" : row(y);
}

int Screen::topRow() const {
  for (auto& kv : items_) if (kv.first.first >= 4 && !trim(kv.second.text).empty()) return kv.first.first;
  return -1;
}

std::string Screen::valueAt(int y) const { return row(y, 9); }

int Screen::highlightedRow() const {
  int row = -1;
  for (auto& kv : items_) {
    const int y = kv.first.first, x = kv.first.second;
    if (y < 4 || y == row) continue;   // the title's bar is no selection
    const int end = x + Display::kCharWidth * (int)letterCount(kv.second.text);
    bool on = false;
    for (int at = x; at < end && !on; at += Display::kCharWidth) on = inverted(y + 1, at + 1);
    if (!on) continue;
    if (row >= 0) return -1;
    row = y;
  }
  return row;
}

int Screen::schedule() const {
  for (auto& l : lines()) {
    if (!startsWithClock(l)) continue;
    const std::string rest = trim(l.substr(8));
    if (rest == "ON") return 1;
    if (rest == "OFF") return 0;
  }
  return -1;
}

ManualState Screen::manual() const {
  ManualState m;
  m.left = inverted(53, 3);   // the box at the bottom under L, and the one under R, beside the letter
  m.right = inverted(53, 88);
  for (auto& kv : images_) {
    int y = kv.first.first, x = kv.first.second;
    if (y >= 44 && x >= 40 && x < 80) m.forward = kv.second == 16 ? 1 : kv.second == 15 ? 0 : -1;
  }
  return m;
}

ChargerState Screen::charger() const {
  ChargerState c;
  ManualState m = manual();   // the same inverted boxes at the bottom
  c.left = m.left;
  c.right = m.right;
  for (auto& kv : items_) {
    std::string t = trim(kv.second.text);
    if (t.size() > 2 && t[t.size() - 2] == ' ' && isdigit((unsigned char)t[0])) {
      if (t.back() == 'V') c.volt = t.substr(0, t.size() - 2);
      if (t.back() == 'A') c.amp = t.substr(0, t.size() - 2);
    }
  }
  return c;
}

// ---- which screen it is, by its layout
int Screen::rowItems(int y0, int y1, int x0, int x1) const {
  int n = 0;
  for (auto& kv : items_) {
    int y = kv.first.first, x = kv.first.second;
    if (y >= y0 && y <= y1 && x >= x0 && x <= x1 && !trim(kv.second.text).empty()) n++;
  }
  return n;
}

bool Screen::isHome() const {
  if (schedule() < 0) return false;
  int rows = 0;
  for (int y = 14; y <= 54; y += 8) rows += rowItems(y, y, 0, 8) > 0;
  return rows >= 4;
}

bool Screen::isRouteMenu() const {
  const auto all = lines();
  return std::count_if(all.begin(), all.end(), [](const std::string& l) { return routeOf(l) >= 0; }) >= 4;
}

std::vector<std::string> Screen::routeContents() const {
  std::vector<std::string> all(4);
  for (auto& l : lines()) {
    const int route = routeOf(l);
    if (route < 0) continue;
    std::string& runs = all[(size_t)route];
    for (size_t at = l.find("->") + 2, end; (at = l.find_first_not_of(' ', at)) != std::string::npos; at = end) {
      end = std::min(l.find(' ', at), l.size());
      const std::string run = l.substr(at, end - at);
      if (run != "-") runs += (runs.empty() ? "" : " ") + run;   // "-": none
    }
  }
  return all;
}

bool Screen::isMainMenu() const {
  if (schedule() >= 0 || isRouteMenu() || isManual() || rowItems(0, 3, 0, 127)) return false;   // a title
  int rows = 0;
  for (int y = 4; y <= 44; y += 8) rows += rowItems(y, y, 0, 8) > 0;
  return rows >= 5;
}

// The boxes L and R alone are not enough: the route menu and the questions have the same.
bool Screen::isManual() const {
  for (auto& kv : images_)
    if (kv.first.first >= 44 && kv.first.second >= 40 && kv.first.second < 80 && (kv.second == 15 || kv.second == 16))
      return true;
  return false;
}

bool Screen::isDriving() const {
  if (schedule() >= 0 || isRouteMenu() || isManual() || isMainMenu()) return false;
  bool arrow = false;
  for (auto& kv : items_)
    if (kv.first.first <= 5 && compact(kv.second.text).find("->") != std::string::npos) arrow = true;
  if (!arrow) return false;
  int rows = 0;
  for (int y = 14; y <= 46; y += 8) rows += rowItems(y, y, 0, 8) > 0;
  return rows >= 3 && !isQuestion();
}

bool Screen::isQuestion() const {
  if (isHome() || isRouteMenu() || isManual()) return false;
  int left = rowItems(52, 56, 0, 40), right = rowItems(52, 56, 60, 127), mid = rowItems(52, 56, 41, 59);
  return left == 1 && right == 1 && mid == 0;
}

bool Screen::isCharger() const {
  return !isHome() && rowItems(52, 56, 0, 40) == 1 && rowItems(52, 56, 41, 59) == 0 && rowItems(52, 56, 60, 127) == 1 &&
         !charger().volt.empty();
}

bool Screen::isSplash() const {
  auto it = images_.find({0, 0});
  return it != images_.end() && it->second == 10 && items_.empty();
}

bool Screen::isStopQuestion() const {
  if (isHome() || isRouteMenu() || isManual()) return false;
  return rowItems(52, 56, 0, 40) == 1 && rowItems(52, 56, 41, 84) == 1 && rowItems(52, 56, 85, 127) == 1;
}

bool Screen::drawn() const {
  if (!whole_) return false;
  if (isHome()) return !valueAt(54).empty();                         // the battery's voltage
  if (isRouteMenu() || isMainMenu()) return highlightedRow() >= 0;   // the selection
  return isQuestion();                                               // the answer on the right
}

std::string Screen::language() const {
  static const char* const nl[] = {"vlg rit", "actienr", "ritnr", "accu", "handm. route", "werken", "testen",
                                   "instellingen", "alarmen", "handbediening", "veiligheid", "tijdpad", "nee"};
  static const char* const en[] = {"nextrun", "act.nr", "runnr", "battery", "manual route", "settings",
                                   "alarms", "manual control", "safety warning", "timepath", "confirm?"};
  const std::string shown = lower(text());
  const auto found = [&shown](const char* word) { return shown.find(word) != std::string::npos; };
  const auto n = std::count_if(std::begin(nl), std::end(nl), found), e = std::count_if(std::begin(en), std::end(en), found);
  return n > e ? "nl" : e > n ? "en" : "";
}

Status parseStatus(const Screen& s) {
  Status st;
  st.language = s.language();
  st.driving = s.isDriving();
  st.stopQuestion = s.isStopQuestion();
  st.schedule = s.schedule();
  if (st.schedule < 0 && (s.isRouteMenu() || s.isManual() || s.isCharger())) st.schedule = 0;   // it only gets there with it off
  st.busy = !(s.isHome() || s.isRouteMenu());
  const auto lines = s.lines();
  const auto clock = std::find_if(lines.begin(), lines.end(), startsWithClock);
  if (clock != lines.end()) st.clock = clock->substr(0, 8);
  const auto number = [](const std::string& v) {   // -1 for anything else
    return !v.empty() && v.size() <= 6 && std::all_of(v.begin(), v.end(), [](unsigned char c) { return std::isdigit(c); }) ? std::stoi(v) : -1;
  };
  // by position, whatever its labels say
  if (s.isHome()) {
    st.nextRun = s.valueAt(14);
    st.route = s.valueAt(22);
    st.action = s.valueAt(30);
    st.step = number(s.valueAt(38));
    st.number = number(s.valueAt(46));
    st.batteryMv = number(s.valueAt(54));
    st.driving = st.schedule == 1 && st.step >= 0;   // a run of its schedule: the home screen stays, with the step it is at
  } else if (st.driving) {
    std::vector<std::string> values;
    for (auto& l : lines)
      if (const size_t colon = l.find(':'); colon != std::string::npos) values.push_back(trim(l.substr(colon + 1)));
    values.resize(4);   // the route, the number of the run, the action, its number
    st.route = values[0];
    st.action = values[2];
    st.step = number(values[3]);
    st.number = number(values[1]);
  }
  return st;
}

}  // namespace discovery
