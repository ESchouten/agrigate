#include "Json.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace agrigate {

struct Json::Parser {
  const char* p;
  const char* end;
  bool ok = true;

  void space() { while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++; }
  bool take(char c) { space(); if (p < end && *p == c) { p++; return true; } return false; }
  bool word(const char* w) { size_t n = strlen(w); if ((size_t)(end - p) >= n && !memcmp(p, w, n)) { p += n; return true; } return false; }

  bool hex4(unsigned& c) {
    if (end - p < 4) return false;
    char b[5] = {p[0], p[1], p[2], p[3], 0};
    char* e;
    c = (unsigned)strtoul(b, &e, 16);
    p += 4;
    return e == b + 4;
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
        case 'u': {
          unsigned u, low;
          if (!hex4(u)) { ok = false; return o; }
          if (u >= 0xD800 && u < 0xDC00 && end - p >= 6 && p[0] == '\\' && p[1] == 'u') {   // a pair
            p += 2;
            if (!hex4(low)) { ok = false; return o; }
            u = 0x10000 + ((u - 0xD800) << 10) + (low - 0xDC00);
          }
          utf8(o, u);
          break;
        }
        default: o += c;   // \" \\ \/
      }
    }
    if (p >= end) ok = false; else p++;
    return o;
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
      const char* from = p;
      while (p < end && *p && (strchr("+-.eE", *p) || (*p >= '0' && *p <= '9'))) p++;
      if (p == from) { ok = false; return j; }
      j.is_ = Number{std::string(from, p)};
    }
    return j;
  }
};

namespace {

void write(const Json& j, std::string& o) {
  const char* between = "";
  if (j.isObject()) {
    o += '{';
    for (const auto& [key, value] : j.members()) {
      o += std::exchange(between, ",") + quote(key) + ':';
      write(value, o);
    }
    o += '}';
  } else if (j.isArray()) {
    o += '[';
    for (const Json& item : j.items()) {
      o += std::exchange(between, ",");
      write(item, o);
    }
    o += ']';
  } else {
    o += j.isNull() ? "null" : j.isText() ? quote(j.str()) : j.str();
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
  return strtod(str().c_str(), nullptr);
}

Json::Json(double n) {
  char b[32];
  snprintf(b, sizeof b, "%.10g", n);
  is_ = Number{b};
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
  std::string o = "\"";
  for (char c : s) {
    switch (c) {
      case '"': o += "\\\""; break;
      case '\\': o += "\\\\"; break;
      case '\n': o += "\\n"; break;
      case '\r': o += "\\r"; break;
      case '\t': o += "\\t"; break;
      default:
        if ((unsigned char)c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o += c;
    }
  }
  return o + "\"";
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
