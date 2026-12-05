// json.hpp -- the little JSON crate reads and writes: the catalogue. Objects
// keep their keys in the order written, so a catalogue rewritten unchanged
// is the same file, and git shows only what changed.
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace crate {

struct Json {
  enum Type { Null, Bool, Number, String, Array, Object } type = Null;
  bool b = false;
  double n = 0;
  std::string s;
  std::vector<Json> a;
  std::vector<std::pair<std::string, Json>> o;

  Json() = default;
  Json(bool v) : type(Bool), b(v) {}
  Json(int v) : type(Number), n(v) {}
  Json(long v) : type(Number), n(static_cast<double>(v)) {}
  Json(long long v) : type(Number), n(static_cast<double>(v)) {}
  Json(double v) : type(Number), n(v) {}
  Json(const char* v) : type(String), s(v) {}
  Json(std::string v) : type(String), s(std::move(v)) {}
  static Json array() { Json j; j.type = Array; return j; }
  static Json object() { Json j; j.type = Object; return j; }

  // objects: the value at `key`, or null
  const Json* get(const std::string& key) const;
  Json& set(const std::string& key, Json v);  // replaces, or appends in order
  void push(Json v) { a.push_back(std::move(v)); }

  std::string str(const std::string& key, const std::string& or_else = "") const;
  double num(const std::string& key, double or_else = 0) const;

  // indent > 0: one value per line, objects' short arrays of scalars kept on one
  std::string dump(int indent = 1) const;
};

// false, with the reason and where, on anything that is not JSON
bool parse_json(const std::string& text, Json& out, std::string& err);

std::string json_quote(const std::string& utf8);

}  // namespace crate
