// labels.cpp -- see labels.hpp.
#include "labels.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>

#include "json.hpp"
#include "text.hpp"

namespace crate {

namespace fs = std::filesystem;

const LabelFound* Labels::of(const Tags& t) const {
  for (const auto* index : {&by_album, &by_title}) {
    const std::string key = norm(index == &by_album ? t.album : t.title);
    if (key.empty()) continue;
    const auto it = index->find(key);
    if (it == index->end()) continue;
    if (it->second == kAmbiguous) return nullptr;
    return &found[it->second];
  }
  return nullptr;
}

bool load_labels(const std::string& path, Labels& out, std::string& err) {
  std::ifstream in(fs::u8path(path), std::ios::binary);
  if (!in) {
    err = "cannot read " + path;
    return false;
  }
  std::stringstream ss;
  ss << in.rdbuf();
  Json j;
  if (!parse_json(ss.str(), j, err)) {
    err = path + ": " + err;
    return false;
  }
  const Json* purchases = j.get("purchases");
  if (!purchases || purchases->type != Json::Array) {
    err = path + " is not a labels file (tracks_data/labels.py's): no purchases";
    return false;
  }
  Labels l;
  l.path = path;
  auto index = [&](std::unordered_map<std::string, size_t>& m, const Json* names, size_t i) {
    if (!names || names->type != Json::Array) return;
    for (const Json& n : names->a) {
      const std::string key = norm(n.s);
      if (key.empty()) continue;
      const auto it = m.find(key);
      if (it == m.end()) m[key] = i;
      else if (it->second != i && l.found[it->second].label != l.found[i].label) it->second = Labels::kAmbiguous;
    }
  };
  for (const Json& p : purchases->a) {
    LabelFound f;
    f.label = p.str("label");
    if (f.label.empty()) continue;  // a distributor's page: nothing named
    f.sure = p.str("sure");
    f.rule = p.str("rule");
    f.why = p.str("why");
    f.source = p.str("source");
    const Json* self = p.get("self");
    f.self = self && self->type == Json::Bool && self->b;
    l.found.push_back(f);
    const size_t i = l.found.size() - 1;
    index(l.by_album, p.get("albums"), i);
    index(l.by_title, p.get("titles"), i);
  }
  out = std::move(l);
  return true;
}

std::string find_labels(const std::string& catalogue, const std::string& program) {
  std::error_code ec;
  auto is_file = [&](const fs::path& p) { return fs::is_regular_file(p, ec); };
  if (!catalogue.empty()) {
    const fs::path beside = fs::u8path(catalogue).parent_path() / "labels.json";
    if (is_file(beside)) return beside.u8string();
  }
  for (const std::string& start : {catalogue, program}) {
    if (start.empty()) continue;
    fs::path d = fs::absolute(fs::u8path(start), ec).parent_path();
    for (int up = 0; up < 8 && !d.empty(); ++up) {
      const fs::path p = d / "tracks_data" / "labels.json";
      if (is_file(p)) return p.u8string();
      if (d == d.parent_path()) break;
      d = d.parent_path();
    }
  }
  return "";
}

}  // namespace crate
