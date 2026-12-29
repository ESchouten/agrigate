#include "Json.h"

#include <algorithm>
#include <cctype>
#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "Bytes.h"

namespace agrigate {

struct Json::Parser {
  const char* p;
  const char* end;
  bool ok = true;

  void space() { while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++; }
  bool take(char c) { space(); if (p < end && *p == c) { p++; return true; } return false; }
  bool word(const char* w) { size_t n = strlen(w); if ((size_t)(end - p) >= n && !memcmp(p, w, n)) { p += n; return true; } return false; }

  /** The four digits of a \u; -1 for anything else. */
  int hex4() {
    const auto two = unhex(std::string(p, std::min<size_t>(4, end - p)));
    if (!two || two->size() != 2) return -1;
    p += 4;
    return (uint8_t)(*two)[0] << 8 | (uint8_t)(*two)[1];
  }
  /** After \u. Half a pair alone is no character. */
  unsigned codepoint() {
    const int c = hex4();
    if (c < 0) ok = false;
    if (c < 0xD800 || c > 0xDFFF) return (unsigned)std::max(c, 0);
    const char* const after = p;
    if (c < 0xDC00 && end - p >= 2 && p[0] == '\\' && p[1] == 'u') {
      p += 2;
      if (const int low = hex4(); low >= 0xDC00 && low <= 0xDFFF) return 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00);
      p = after;
    }
    return 0xFFFD;
  }
  std::string string() {   // after the opening quote
    std::string o;
    while (p < end && *p != '"') {
      char c = *p++;
      if (c != '\\') { o += c; continue; }
      if (p >= end) break;
      switch (c = *p++) {
        case 'n': o += '\n'; break;
        case 't': o += '\t'; break;
        case 'r': o += '\r'; break;
        case 'b': o += '\b'; break;
        case 'f': o += '\f'; break;
        case 'u': utf8(o, codepoint()); break;
        default: o += c;   // \" \\ \/
      }
    }
    if (p >= end) ok = false; else p++;
    return o;
  }
  bool digits() {
    const char* const from = p;
    while (p < end && *p >= '0' && *p <= '9') p++;
    return p > from;
  }
  bool either(char a, char b) { return p < end && (*p == a || *p == b) && p++; }
  bool number() {   // -12.5e+3
    either('-', '-');
    if (!either('0', '0') && !digits()) return false;
    if (either('.', '.') && !digits()) return false;
    if (!either('e', 'E')) return true;
    either('+', '-');
    return digits();
  }
  Json value(int depth) {
    Json j;
    space();
    if (p >= end || depth > 64) { ok = false; return j; }
    if (*p == '{') {
      p++;
      j = Json::object({});
      if (take('}')) return j;
      do {
        if (!take('"')) { ok = false; return j; }
        std::string key = string();
        if (!take(':')) { ok = false; return j; }
        j.set(std::move(key), value(depth + 1));
      } while (ok && take(','));
      if (!take('}')) ok = false;
    } else if (*p == '[') {
      p++;
      j = Json::array();
      if (take(']')) return j;
      do j.add(value(depth + 1)); while (ok && take(','));
      if (!take(']')) ok = false;
    } else if (*p == '"') {
      p++;
      j = string();
    } else if (word("true") || word("false")) {
      j = p[-2] == 'u';
    } else if (!word("null")) {
      const char* const from = p;
      if (number()) j.is_ = Number{std::string(from, p)};
      else ok = false;
    }
    return j;
  }
};

namespace {

/** How many bytes the character at [s][at] takes; 0 when it is not UTF-8. */
size_t character(const std::string& s, size_t at) {
  static constexpr unsigned kLeast[] = {0, 0, 0x80, 0x800, 0x10000};
  const unsigned char first = (unsigned char)s[at];
  if (first < 0x80) return 1;
  const size_t n = first >> 5 == 6 ? 2 : first >> 4 == 14 ? 3 : first >> 3 == 30 ? 4 : 0;
  if (!n || at + n > s.size()) return 0;
  unsigned c = first & (0x7F >> n);
  for (size_t i = 1; i < n; i++) {
    const unsigned char next = (unsigned char)s[at + i];
    if (next >> 6 != 2) return 0;
    c = c << 6 | (next & 0x3F);
  }
  return c < kLeast[n] || c > 0x10FFFF || (c >= 0xD800 && c < 0xE000) ? 0 : n;
}

void quoteTo(std::string& o, const std::string& s) {
  o += '"';
  for (size_t i = 0, n; i < s.size(); i += std::max<size_t>(n, 1)) {
    n = character(s, i);
    const char c = s[i];
    if (!n) {
      utf8(o, 0xFFFD);
    } else if (n > 1) {
      o.append(s, i, n);
    } else if (c == '"' || c == '\\') {
      (o += '\\') += c;
    } else if (c == '\n' || c == '\r' || c == '\t') {
      (o += '\\') += c == '\n' ? 'n' : c == '\r' ? 'r' : 't';
    } else if ((unsigned char)c < 0x20) {
      char b[8];
      snprintf(b, sizeof b, "\\u%04x", c);
      o += b;
    } else {
      o += c;
    }
  }
  o += '"';
}

void write(const Json& j, std::string& o) {
  bool first = true;
  if (j.isObject()) {
    o += '{';
    for (const auto& [key, value] : j.members()) {
      if (!std::exchange(first, false)) o += ',';
      quoteTo(o, key);
      o += ':';
      write(value, o);
    }
    o += '}';
  } else if (j.isArray()) {
    o += '[';
    for (const Json& item : j.items()) {
      if (!std::exchange(first, false)) o += ',';
      write(item, o);
    }
    o += ']';
  } else if (j.isNull()) {
    o += "null";
  } else if (j.isText()) {
    quoteTo(o, j.str());
  } else {
    o += j.str();
  }
}

}  // namespace

Json Json::parse(const std::string& text, bool* ok) {
  Parser parser{text.data(), text.data() + text.size()};
  Json j = parser.value(0);
  parser.space();
  bool good = parser.ok && parser.p == parser.end;
  if (ok) *ok = good;
  return good ? j : Json();
}

const Json::Items& Json::items() const& {
  static const Items none;
  const Items* all = std::get_if<Items>(&is_);
  return all ? *all : none;
}

const Json::Members& Json::members() const& {
  static const Members none;
  const Members* all = std::get_if<Members>(&is_);
  return all ? *all : none;
}

static const Json kNull;

const Json& Json::operator[](const char* key) const {
  for (const auto& [name, value] : members()) if (name == key) return value;
  // servers differ in case for the same field (T4C's description says "data", a real T4C answers
  // "Data"): a key not found as written is looked up again ignoring ASCII case
  const auto same = [](char a, char b) { return tolower((unsigned char)a) == tolower((unsigned char)b); };
  for (const auto& [name, value] : members())
    if (name.size() == strlen(key) && std::equal(name.begin(), name.end(), key, same)) return value;
  return kNull;
}

const Json& Json::at(size_t index) const { return index < items().size() ? items()[index] : kNull; }

const std::string& Json::str() const {
  static const std::string yes = "true", no = "false", none;
  if (const bool* b = std::get_if<bool>(&is_)) return *b ? yes : no;
  if (const Number* n = std::get_if<Number>(&is_)) return n->text;
  const std::string* text = std::get_if<std::string>(&is_);
  return text ? *text : none;
}

std::optional<double> Json::number() const {
  if (!isNumber()) return std::nullopt;
  return toNumber(str());
}

Json::Json(double n) {
  char b[32];
  snprintf(b, sizeof b, "%.10g", n);
  std::string text = b;
  if (const size_t point = text.find(*std::localeconv()->decimal_point); point != std::string::npos) text[point] = '.';   // toNumber()
  is_ = Number{std::move(text)};
}

double toNumber(std::string text) {
  if (const size_t point = text.find('.'); point != std::string::npos) text[point] = *std::localeconv()->decimal_point;
  return strtod(text.c_str(), nullptr);
}

Json Json::object(std::initializer_list<Member> members) {
  Json j;
  Members all;
  all.reserve(members.size() + 1);   // a tag may follow
  for (const Member& m : members) all.emplace_back(m.key, std::move(m.value));
  j.is_ = std::move(all);
  return j;
}

std::string Json::dump() const {
  std::string o;
  o.reserve(128);
  write(*this, o);
  return o;
}

void utf8(std::string& o, unsigned c) {
  if (c < 0x80) o += (char)c;
  else if (c < 0x800) { o += (char)(0xC0 | c >> 6); o += (char)(0x80 | (c & 0x3F)); }
  else if (c < 0x10000) { o += (char)(0xE0 | c >> 12); o += (char)(0x80 | ((c >> 6) & 0x3F)); o += (char)(0x80 | (c & 0x3F)); }
  else { o += (char)(0xF0 | c >> 18); o += (char)(0x80 | ((c >> 12) & 0x3F)); o += (char)(0x80 | ((c >> 6) & 0x3F)); o += (char)(0x80 | (c & 0x3F)); }
}

std::string quote(const std::string& s) {
  std::string o;
  o.reserve(s.size() + 2);
  quoteTo(o, s);
  return o;
}

namespace {

void digest(const Json& j, uint64_t& h) {
  const auto mix = [&h](const std::string& text) {
    for (unsigned char c : text) h = (h ^ c) * 1099511628211u;
    h = (h ^ 0x100) * 1099511628211u;
  };
  mix(j.isObject() ? "{" : j.isArray() ? "[" : j.isText() ? "\"" : "");
  mix(j.str());
  for (const Json& item : j.items()) digest(item, h);
  for (const auto& [key, value] : j.members())
    if (key != "updated") {
      mix(key);
      digest(value, h);
    }
}

}  // namespace

Json tagged(Json j) {
  uint64_t h = 14695981039346656037u;
  digest(j, h);
  char tag[17];
  snprintf(tag, sizeof tag, "%016llx", (unsigned long long)h);
  j.set("tag", tag);
  return j;
}

}  // namespace agrigate
