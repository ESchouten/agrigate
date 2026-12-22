// JSON: read into a tree, built as a tree, written as text. Small and without dependencies, so it
// also builds for a microcontroller. A missing key or index gives a null value, so a driver reads
// a["data"]["name"].str() without checking each step.
#pragma once

#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace agrigate {

struct Json {
  enum Type { Null, Bool, Number, String, Array, Object } type = Null;
  std::string text;   // a string's text; a number or boolean as written
  std::vector<Json> items;
  std::vector<std::pair<std::string, Json>> members;

  Json() = default;
  Json(const char* s) : type(String), text(s) {}
  Json(std::string s) : type(String), text(std::move(s)) {}
  Json(bool b) : type(Bool), text(b ? "true" : "false") {}
  template <class N, std::enable_if_t<std::is_integral_v<N> && !std::is_same_v<N, bool>, int> = 0>
  Json(N n) : type(Number), text(std::to_string(n)) {}
  Json(double n);
  Json(const std::optional<double>& n) { if (n) *this = Json(*n); }
  static Json object(std::initializer_list<std::pair<const char*, Json>> members);
  static Json array() { Json j; j.type = Array; return j; }
  void add(Json item) { items.push_back(std::move(item)); }
  void set(const char* key, Json value) { members.emplace_back(key, std::move(value)); }

  /** Null (and [ok] false) for text that is not JSON. */
  static Json parse(const std::string& text, bool* ok = nullptr);
  std::string dump() const;

  /** The member [key]; exactly as written, else ignoring ASCII case. */
  const Json& operator[](const char* key) const;
  const Json& at(size_t index) const;
  bool isNull() const { return type == Null; }
  /** A string, number or boolean as text; "" for anything else. */
  const std::string& str() const;
  bool isTrue() const { return type == Bool && text == "true"; }
  double num(double fallback) const { return number().value_or(fallback); }
  std::optional<double> number() const;
};

/** Text that is not known ("") is null. */
inline Json known(const std::string& s) { return s.empty() ? Json() : Json(s); }

/** An object with a "tag": a word that stays the same as long as it says the same (when it was "updated"
 *  is not news). */
Json tagged(Json object);

/** Adds the character [codepoint] to [out] as UTF-8. */
void utf8(std::string& out, unsigned codepoint);

/** [s] as a JSON string, quotes included. */
std::string quote(const std::string& s);

}  // namespace agrigate
