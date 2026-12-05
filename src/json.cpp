// json.cpp -- see json.hpp.
#include "json.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace crate {

const Json* Json::get(const std::string& key) const {
  for (const auto& kv : o)
    if (kv.first == key) return &kv.second;
  return nullptr;
}

Json& Json::set(const std::string& key, Json v) {
  type = Object;
  for (auto& kv : o)
    if (kv.first == key) return kv.second = std::move(v);
  o.emplace_back(key, std::move(v));
  return o.back().second;
}

std::string Json::str(const std::string& key, const std::string& or_else) const {
  const Json* v = get(key);
  return v && v->type == String ? v->s : or_else;
}

double Json::num(const std::string& key, double or_else) const {
  const Json* v = get(key);
  return v && v->type == Number ? v->n : or_else;
}

std::string json_quote(const std::string& s) {
  std::string out = "\"";
  for (unsigned char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          char b[8];
          std::snprintf(b, sizeof b, "\\u%04x", c);
          out += b;
        } else {
          out += static_cast<char>(c);  // UTF-8 kept as it is
        }
    }
  }
  return out + "\"";
}

namespace {

std::string number(double v) {
  if (std::isfinite(v) && v == std::floor(v) && std::fabs(v) < 1e15) {
    char b[32];
    std::snprintf(b, sizeof b, "%.0f", v);
    return b;
  }
  char b[32];
  std::snprintf(b, sizeof b, "%.10g", v);
  return b;
}

bool scalar(const Json& j) { return j.type != Json::Array && j.type != Json::Object; }

void dump(const Json& j, int indent, int depth, std::string& out) {
  const std::string pad = indent > 0 ? "\n" + std::string(static_cast<size_t>(indent * (depth + 1)), ' ') : "";
  const std::string end = indent > 0 ? "\n" + std::string(static_cast<size_t>(indent * depth), ' ') : "";
  switch (j.type) {
    case Json::Null: out += "null"; break;
    case Json::Bool: out += j.b ? "true" : "false"; break;
    case Json::Number: out += number(j.n); break;
    case Json::String: out += json_quote(j.s); break;
    case Json::Array: {
      bool flat = j.a.size() <= 8;
      for (const Json& v : j.a) flat = flat && scalar(v);
      if (j.a.empty()) { out += "[]"; break; }
      out += "[";
      for (size_t i = 0; i < j.a.size(); ++i) {
        out += i ? "," : "";
        out += flat ? (i ? " " : "") : pad;
        dump(j.a[i], indent, depth + 1, out);
      }
      out += flat ? "]" : end + "]";
      break;
    }
    case Json::Object: {
      if (j.o.empty()) { out += "{}"; break; }
      out += "{";
      for (size_t i = 0; i < j.o.size(); ++i) {
        out += i ? "," : "";
        out += pad + json_quote(j.o[i].first) + (indent > 0 ? ": " : ":");
        dump(j.o[i].second, indent, depth + 1, out);
      }
      out += end + "}";
      break;
    }
  }
}

struct Parser {
  const std::string& t;
  size_t i = 0;
  std::string err;

  void ws() {
    while (i < t.size() && (t[i] == ' ' || t[i] == '\n' || t[i] == '\r' || t[i] == '\t')) ++i;
  }
  bool fail(const std::string& what) {
    if (err.empty()) err = what + " at byte " + std::to_string(i);
    return false;
  }
  bool lit(const char* w) {
    size_t n = std::char_traits<char>::length(w);
    if (t.compare(i, n, w) != 0) return false;
    i += n;
    return true;
  }
  static void utf8(unsigned cp, std::string& out) {
    if (cp < 0x80) out += static_cast<char>(cp);
    else if (cp < 0x800) out += static_cast<char>(0xC0 | (cp >> 6)), out += static_cast<char>(0x80 | (cp & 0x3F));
    else if (cp < 0x10000)
      out += static_cast<char>(0xE0 | (cp >> 12)), out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)),
          out += static_cast<char>(0x80 | (cp & 0x3F));
    else
      out += static_cast<char>(0xF0 | (cp >> 18)), out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F)),
          out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)), out += static_cast<char>(0x80 | (cp & 0x3F));
  }
  bool hex4(unsigned& v) {
    if (i + 4 > t.size()) return fail("a short \\u escape");
    v = 0;
    for (int k = 0; k < 4; ++k) {
      const char c = t[i++];
      v = v * 16 + static_cast<unsigned>(c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                         : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 99);
      if (v > 0xFFFF) return fail("a bad \\u escape");
    }
    return true;
  }
  bool string(std::string& out) {
    if (i >= t.size() || t[i] != '"') return fail("expected a string");
    ++i;
    while (i < t.size() && t[i] != '"') {
      if (t[i] != '\\') { out += t[i++]; continue; }
      if (++i >= t.size()) break;
      const char c = t[i++];
      switch (c) {
        case '"': out += '"'; break;
        case '\\': out += '\\'; break;
        case '/': out += '/'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case 'u': {
          unsigned cp;
          if (!hex4(cp)) return false;
          if (cp >= 0xD800 && cp < 0xDC00 && lit("\\u")) {
            unsigned lo;
            if (!hex4(lo)) return false;
            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
          }
          utf8(cp, out);
          break;
        }
        default: return fail("a bad escape");
      }
    }
    if (i >= t.size()) return fail("an unterminated string");
    ++i;
    return true;
  }
  bool value(Json& v, int depth) {
    if (depth > 64) return fail("too deep");
    ws();
    if (i >= t.size()) return fail("unexpected end");
    const char c = t[i];
    if (c == '{') {
      v = Json::object();
      ++i, ws();
      if (i < t.size() && t[i] == '}') return ++i, true;
      for (;;) {
        std::string k;
        ws();
        if (!string(k)) return false;
        ws();
        if (i >= t.size() || t[i] != ':') return fail("expected ':'");
        ++i;
        Json x;
        if (!value(x, depth + 1)) return false;
        v.o.emplace_back(std::move(k), std::move(x));
        ws();
        if (i < t.size() && t[i] == ',') { ++i; continue; }
        if (i < t.size() && t[i] == '}') return ++i, true;
        return fail("expected ',' or '}'");
      }
    }
    if (c == '[') {
      v = Json::array();
      ++i, ws();
      if (i < t.size() && t[i] == ']') return ++i, true;
      for (;;) {
        Json x;
        if (!value(x, depth + 1)) return false;
        v.a.push_back(std::move(x));
        ws();
        if (i < t.size() && t[i] == ',') { ++i; continue; }
        if (i < t.size() && t[i] == ']') return ++i, true;
        return fail("expected ',' or ']'");
      }
    }
    if (c == '"') {
      v = Json("");
      return string(v.s);
    }
    if (lit("true")) return v = Json(true), true;
    if (lit("false")) return v = Json(false), true;
    if (lit("null")) return v = Json(), true;
    const char* start = t.c_str() + i;
    char* stop = nullptr;
    const double d = std::strtod(start, &stop);
    if (stop == start) return fail("unexpected character");
    i += static_cast<size_t>(stop - start);
    v = Json(d);
    return true;
  }
};

}  // namespace

std::string Json::dump(int indent) const {
  std::string out;
  crate::dump(*this, indent, 0, out);
  return out;
}

bool parse_json(const std::string& text, Json& out, std::string& err) {
  Parser p{text, 0, {}};
  out = Json();
  if (!p.value(out, 0)) {
    err = p.err;
    return false;
  }
  p.ws();
  if (p.i != text.size()) {
    err = "trailing text at byte " + std::to_string(p.i);
    return false;
  }
  return true;
}

}  // namespace crate
