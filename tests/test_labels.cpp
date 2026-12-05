// test_labels.cpp -- the labels looked up for tracks whose tags name none
// (labels.hpp), from a labels.json as tracks_data/labels.py writes it:
//
//   1. a file whose album tag names a purchase gets its label
//   2. else its title tag; names compared as norm() compares them
//   3. a name two purchases with different labels share gives nothing
//   4. a purchase with no label (a distributor's page) gives nothing
//   5. a file that is not labels.py's is refused, with why
#include "labels.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace {

int failures = 0;
void expect(bool ok, const std::string& what) {
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++failures;
}

std::string save_temp(const std::string& name, const std::string& text) {
  const std::filesystem::path p = std::filesystem::temp_directory_path() / name;
  std::ofstream(p, std::ios::binary) << text;
  return p.u8string();
}

crate::Tags tags(const std::string& album, const std::string& title) {
  crate::Tags t;
  t.album = album;
  t.title = title;
  return t;
}

}  // namespace

int main() {
  const std::string file = save_temp("crate_test_labels.json", R"({"purchases": [
    {"label": "Dobro", "sure": "sure", "rule": "found", "why": "Traxsource", "source": "https://x",
     "albums": ["Stogov - \"Shine\" LP"], "titles": ["Stogov - Everybody", "Everybody"]},
    {"label": "Caesar", "sure": "open", "rule": "own page", "self": true, "albums": ["EP014"], "titles": ["Heart"]},
    {"label": "Pirka", "sure": "sure", "albums": ["Same Name"], "titles": []},
    {"label": "Other", "sure": "sure", "albums": ["Same Name"], "titles": []},
    {"label": null, "sure": "open", "albums": ["Sold By A Distributor"], "titles": []}
  ], "labels": []})");
  crate::Labels l;
  std::string err;
  expect(crate::load_labels(file, l, err), "labels.py's file read (" + err + ")");

  const crate::LabelFound* f = l.of(tags("Stogov - \"Shine\" LP", "Imagine"));
  expect(f && f->label == "Dobro" && f->sure == "sure" && f->source == "https://x", "by the album tag: Dobro");
  f = l.of(tags("", "everybody"));
  expect(f && f->label == "Dobro", "by the title tag, case aside: Dobro");
  f = l.of(tags("ep 014", "Unknown"));
  expect(!f, "EP014 against 'ep 014': not the same name, nothing");
  f = l.of(tags("EP014", "Heart"));
  expect(f && f->label == "Caesar" && f->self && f->sure == "open", "an own page: a self-release, open");
  expect(!l.of(tags("Same Name", "")), "a name two purchases with different labels share: nothing");
  expect(!l.of(tags("Sold By A Distributor", "")), "a purchase with no label: nothing");
  expect(!l.of(tags("Nobody Bought This", "Nor This")), "no purchase: nothing");

  const std::string junk = save_temp("crate_test_not_labels.json", R"({"files": []})");
  crate::Labels j;
  err.clear();
  expect(!crate::load_labels(junk, j, err) && err.find("not a labels file") != std::string::npos,
         "a catalogue is not a labels file (" + err + ")");

  std::filesystem::remove(std::filesystem::u8path(file));
  std::filesystem::remove(std::filesystem::u8path(junk));
  std::printf("%s\n", failures ? "FAILED" : "all passed");
  return failures ? 1 : 0;
}
