#include "core/json.hpp"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace c2 {

static bool ieq(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); i++)
    if (std::tolower((unsigned char)a[i]) != std::tolower((unsigned char)b[i])) return false;
  return true;
}

const Json* Json::find(std::string_view key) const {
  if (t != Type::Obj) return nullptr;
  for (auto& kv : o)
    if (kv.first == key) return &kv.second;
  for (auto& kv : o)
    if (ieq(kv.first, key)) return &kv.second;
  return nullptr;
}
Json* Json::find(std::string_view key) { return const_cast<Json*>(static_cast<const Json*>(this)->find(key)); }

Json& Json::at(std::string_view key) {
  if (t != Type::Obj) { *this = Json::object(); }
  if (auto* f = find(key)) return *f;
  o.emplace_back(std::string(key), Json());
  return o.back().second;
}

void Json::erase(std::string_view key) {
  if (t != Type::Obj) return;
  for (size_t i = 0; i < o.size(); i++)
    if (o[i].first == key) { o.erase(o.begin() + i); return; }
}

void Json::push(Json v) {
  if (t != Type::Arr) { *this = Json::array(); }
  a.push_back(std::move(v));
}

namespace {
struct Parser {
  std::string_view in;
  size_t p = 0;
  std::string err;
  int depth = 0;

  void ws() {
    while (p < in.size()) {
      char c = in[p];
      if (c == ' ' || c == '\t' || c == '\n' || c == '\r') p++;
      else if (c == '/' && p + 1 < in.size() && in[p + 1] == '/') { while (p < in.size() && in[p] != '\n') p++; }
      else break;
    }
  }
  bool fail(const char* m) { if (err.empty()) err = std::string(m) + " at offset " + std::to_string(p); return false; }

  static void utf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) out += (char)cp;
    else if (cp < 0x800) { out += (char)(0xC0 | (cp >> 6)); out += (char)(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) { out += (char)(0xE0 | (cp >> 12)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F)); }
    else { out += (char)(0xF0 | (cp >> 18)); out += (char)(0x80 | ((cp >> 12) & 0x3F)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F)); }
  }
  bool hex4(uint32_t& v) {
    if (p + 4 > in.size()) return false;
    v = 0;
    for (int i = 0; i < 4; i++) {
      char c = in[p++];
      v <<= 4;
      if (c >= '0' && c <= '9') v |= c - '0';
      else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
      else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
      else return false;
    }
    return true;
  }

  bool str(std::string& out) {
    if (in[p] != '"') return fail("expected string");
    p++;
    while (p < in.size()) {
      char c = in[p++];
      if (c == '"') return true;
      if (c == '\\') {
        if (p >= in.size()) break;
        char e = in[p++];
        switch (e) {
          case '"': out += '"'; break;
          case '\\': out += '\\'; break;
          case '/': out += '/'; break;
          case 'b': out += '\b'; break;
          case 'f': out += '\f'; break;
          case 'n': out += '\n'; break;
          case 'r': out += '\r'; break;
          case 't': out += '\t'; break;
          case 'u': {
            uint32_t cp;
            if (!hex4(cp)) return fail("bad \\u escape");
            if (cp >= 0xD800 && cp < 0xDC00 && p + 1 < in.size() && in[p] == '\\' && in[p + 1] == 'u') {
              p += 2;
              uint32_t lo;
              if (!hex4(lo)) return fail("bad \\u escape");
              cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
            }
            utf8(out, cp);
            break;
          }
          default: return fail("bad escape");
        }
      } else out += c;
    }
    return fail("unterminated string");
  }

  bool value(Json& j) {
    ws();
    if (p >= in.size()) return fail("unexpected end");
    if (++depth > 64) return fail("too deep");
    struct D { int& d; ~D() { d--; } } _{depth};
    char c = in[p];
    if (c == '{') {
      p++;
      j = Json::object();
      ws();
      if (p < in.size() && in[p] == '}') { p++; return true; }
      for (;;) {
        ws();
        std::string k;
        if (p >= in.size() || !str(k)) return fail("expected key");
        ws();
        if (p >= in.size() || in[p] != ':') return fail("expected ':'");
        p++;
        Json v;
        if (!value(v)) return false;
        j.o.emplace_back(std::move(k), std::move(v));
        ws();
        if (p < in.size() && in[p] == ',') { p++; continue; }
        if (p < in.size() && in[p] == '}') { p++; return true; }
        return fail("expected ',' or '}'");
      }
    }
    if (c == '[') {
      p++;
      j = Json::array();
      ws();
      if (p < in.size() && in[p] == ']') { p++; return true; }
      for (;;) {
        Json v;
        if (!value(v)) return false;
        j.a.push_back(std::move(v));
        ws();
        if (p < in.size() && in[p] == ',') { p++; continue; }
        if (p < in.size() && in[p] == ']') { p++; return true; }
        return fail("expected ',' or ']'");
      }
    }
    if (c == '"') { j.t = Json::Type::Str; return str(j.s); }
    if (in.substr(p, 4) == "true") { p += 4; j = Json::boolean(true); return true; }
    if (in.substr(p, 5) == "false") { p += 5; j = Json::boolean(false); return true; }
    if (in.substr(p, 4) == "null") { p += 4; j = Json(); return true; }
    if (in.substr(p, 3) == "NaN") { p += 3; j = Json::number(std::nan("")); return true; }
    // number (also accepts "Infinity" / "-Infinity" which Newtonsoft can emit)
    {
      size_t s = p;
      if (in[p] == '-' || in[p] == '+') p++;
      if (in.substr(p, 8) == "Infinity") {
        bool neg = in[s] == '-';
        p += 8;
        j = Json::number(neg ? -INFINITY : INFINITY);
        return true;
      }
      while (p < in.size() && (std::isdigit((unsigned char)in[p]) || in[p] == '.' || in[p] == 'e' || in[p] == 'E' || in[p] == '-' || in[p] == '+')) p++;
      if (p == s) return fail("unexpected character");
      std::string tmp(in.substr(s, p - s));
      char* end = nullptr;
      double d = std::strtod(tmp.c_str(), &end);
      if (end == tmp.c_str()) return fail("bad number");
      j = Json::number(d);
      return true;
    }
  }
};

void escape(std::string& out, const std::string& s) {
  out += '"';
  for (unsigned char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); out += b; }
        else out += (char)c;
    }
  }
  out += '"';
}

std::string fmtNum(double d) {
  if (std::isnan(d)) return "null";
  if (std::isinf(d)) return d > 0 ? "1e308" : "-1e308";
  if (std::fabs(d) < 1e15 && d == std::floor(d)) {
    char b[32];
    std::snprintf(b, sizeof b, "%.0f", d);
    return b;
  }
  char b[40];
  std::snprintf(b, sizeof b, "%.4f", d);  // same 4-decimal resolution as the PC mod
  std::string r = b;
  while (!r.empty() && r.back() == '0') r.pop_back();
  if (!r.empty() && r.back() == '.') r.pop_back();
  if (r == "-0" || r.empty()) r = "0";
  return r;
}

void dumpImpl(const Json& j, std::string& out, int indent, int level) {
  auto nl = [&](int lv) {
    if (indent < 0) return;
    out += '\n';
    out.append((size_t)lv * indent, ' ');
  };
  switch (j.t) {
    case Json::Type::Null: out += "null"; break;
    case Json::Type::Bool: out += j.b ? "true" : "false"; break;
    case Json::Type::Num: out += fmtNum(j.n); break;
    case Json::Type::Str: escape(out, j.s); break;
    case Json::Type::Arr:
      if (j.a.empty()) { out += "[]"; break; }
      out += '[';
      for (size_t i = 0; i < j.a.size(); i++) {
        nl(level + 1);
        dumpImpl(j.a[i], out, indent, level + 1);
        if (i + 1 < j.a.size()) out += ',';
      }
      nl(level);
      out += ']';
      break;
    case Json::Type::Obj:
      if (j.o.empty()) { out += "{}"; break; }
      out += '{';
      for (size_t i = 0; i < j.o.size(); i++) {
        nl(level + 1);
        escape(out, j.o[i].first);
        out += indent < 0 ? ":" : ": ";
        dumpImpl(j.o[i].second, out, indent, level + 1);
        if (i + 1 < j.o.size()) out += ',';
      }
      nl(level);
      out += '}';
      break;
  }
}
}  // namespace

bool Json::parse(std::string_view text, Json& out, std::string* err) {
  // strip UTF-8 BOM (files written by the PC mod have one)
  if (text.size() >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF)
    text.remove_prefix(3);
  Parser ps; ps.in = text;
  Json j;
  if (!ps.value(j)) { if (err) *err = ps.err; return false; }
  ps.ws();
  if (ps.p != text.size()) { if (err) *err = "trailing characters"; return false; }
  out = std::move(j);
  return true;
}

std::string Json::dump(int indent) const {
  std::string out;
  dumpImpl(*this, out, indent, 0);
  return out;
}

}  // namespace c2
