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
#include <variant>
#include <vector>

namespace agrigate {

class Json {
 public:
  using Items = std::vector<Json>;
  using Members = std::vector<std::pair<std::string, Json>>;
  struct Member;

  Json() = default;
  Json(const char* s) : is_(std::string(s)) {}
  Json(std::string s) : is_(std::move(s)) {}
  Json(bool b) : is_(b) {}
  template <class N, std::enable_if_t<std::is_integral_v<N> && !std::is_same_v<N, bool>, int> = 0>
  Json(N n) : is_(Number{std::to_string(n)}) {}
  Json(double n);
  Json(const std::optional<double>& n) { if (n) *this = Json(*n); }
  static Json object(std::initializer_list<Member> members);
  static Json array() { Json j; j.is_ = Items(); return j; }
  /** Of an array. */
  void add(Json item) { std::get<Items>(is_).push_back(std::move(item)); }
  /** Of an object. */
  void set(std::string key, Json value) { std::get<Members>(is_).emplace_back(std::move(key), std::move(value)); }

  /** Null (and [ok] false) for text that is not JSON. */
  static Json parse(const std::string& text, bool* ok = nullptr);
  std::string dump() const;

  /** The member [key]; exactly as written, else ignoring ASCII case. */
  const Json& operator[](const char* key) const;
  const Json& at(size_t index) const;
  bool isNull() const { return is<std::monostate>(); }
  bool isNumber() const { return is<Number>(); }
  bool isText() const { return is<std::string>(); }
  bool isArray() const { return is<Items>(); }
  bool isObject() const { return is<Members>(); }
  bool isTrue() const { return is<bool>() && std::get<bool>(is_); }
  /** A string, number or boolean as text; "" for anything else. */
  const std::string& str() const;
  std::optional<double> number() const;
  double num(double fallback) const { return number().value_or(fallback); }
  /** What is in an array, or an object; empty for anything else. */
  const Items& items() const&;
  const Items& items() && = delete;
  const Members& members() const&;
  const Members& members() && = delete;   // it would be gone before a loop over them begins

 private:
  struct Parser;
  struct Number { std::string text; };   // as written
  template <class T> bool is() const { return std::holds_alternative<T>(is_); }

  std::variant<std::monostate, bool, Number, std::string, Items, Members> is_;
};

/** One of [Json::object]; its value is moved from here to there: a microcontroller has little room for two. */
struct Json::Member {
  const char* key;
  mutable Json value;
};

/** Text that is not known ("") is null. */
inline Json known(const std::string& s) { return s.empty() ? Json() : Json(s); }

/** An object with a "tag": a word that stays the same as long as it says the same (when it was "updated"
 *  is not news). */
Json tagged(Json object);

/** The number that [text] begins with, 0 for none. As JSON writes it, with a point: the C library goes by the
 *  language that a program set, and Java sets that of the computer ("13,5"). */
double toNumber(std::string text);

/** Adds the character [codepoint] to [out] as UTF-8. */
void utf8(std::string& out, unsigned codepoint);

/** [s] as a JSON string, quotes included. What is not UTF-8 in it is U+FFFD: the answer is, whatever a source says. */
std::string quote(const std::string& s);

}  // namespace agrigate
