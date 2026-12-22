#pragma once
// Tiny order-preserving JSON value (parse + dump). No dependencies.
// Order is preserved and unknown keys survive a load/save round trip, so the
// PC Camera2 config files can be shared with the Quest port without losing data.
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace c2 {

struct Json {
  enum class Type { Null, Bool, Num, Str, Arr, Obj };
  Type t = Type::Null;
  bool b = false;
  double n = 0;
  std::string s;
  std::vector<Json> a;
  std::vector<std::pair<std::string, Json>> o;

  Json() = default;
  static Json null() { return Json(); }
  static Json boolean(bool v) { Json j; j.t = Type::Bool; j.b = v; return j; }
  static Json number(double v) { Json j; j.t = Type::Num; j.n = v; return j; }
  static Json string(std::string v) { Json j; j.t = Type::Str; j.s = std::move(v); return j; }
  static Json array() { Json j; j.t = Type::Arr; return j; }
  static Json object() { Json j; j.t = Type::Obj; return j; }

  bool isObj() const { return t == Type::Obj; }
  bool isArr() const { return t == Type::Arr; }
  bool isNum() const { return t == Type::Num; }
  bool isStr() const { return t == Type::Str; }
  bool isBool() const { return t == Type::Bool; }

  // Case-insensitive lookup (Newtonsoft behaves the same way when reading)
  const Json* find(std::string_view key) const;
  Json* find(std::string_view key);
  // Creates the key (and turns *this into an object) if missing
  Json& at(std::string_view key);
  void erase(std::string_view key);
  void push(Json v);

  double num(double def = 0) const { return t == Type::Num ? n : (t == Type::Bool ? (b ? 1 : 0) : def); }
  bool asBool(bool def = false) const {
    if (t == Type::Bool) return b;
    if (t == Type::Str) return s == "true" || s == "True";
    return def;
  }
  std::string str(const std::string& def = "") const { return t == Type::Str ? s : def; }

  static bool parse(std::string_view text, Json& out, std::string* err = nullptr);
  std::string dump(int indent = 2) const;
};

}  // namespace c2
