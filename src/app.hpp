// app.hpp -- crate's window, drawn with ImGui on the suite's look
// (software/shared/look, the rules in software/precession/app/DESIGN.md).
// Read-only, as the core is: it shows the catalogue and the checks, and the
// one thing it writes is the catalogue, when a rescan is asked for.
//
// Two tabs. LIBRARY: the tracks by a view -- all, by mood, by month, by
// shelf -- a group of the view chosen in the column, the group's tracks in a
// table (sorted by any column, narrowed by the filter), the chosen track's
// facts and copies under it. CHECKS: the kinds of finding in the column,
// the chosen kind's findings in the table, the track a finding is about
// under it.
//
// Everything is drawn from the App, never from a window, so --shot draws
// what the window would (window.hpp).
#pragma once

#include <atomic>
#include <future>
#include <memory>
#include <string>
#include <vector>

#include "catalogue.hpp"
#include "checks.hpp"

struct Theme;

namespace crate {

class App {
 public:
  std::string path;       // the catalogue's file
  Catalogue cat;
  Report report;
  std::string error;      // why the last load or scan failed, if one did

  int theme_i = 0;
  int tab = 0, want_tab = -1;   // 0 LIBRARY, 1 CHECKS
  int by = 1;                   // the view: 0 all, 1 mood, 2 month, 3 shelf
  std::string group;            // the view's group chosen ("" = the first)
  int kind = -1;                // CHECKS: the kind chosen (-1 = the first found)
  long selected = -1;           // the track shown under the table
  char filter[160] = {};

  // a catalogue file; one not there yet is an empty library, and a rescan
  // (or a folder dropped on the window) fills it
  bool open(const std::string& catalogue);
  // read `root` again (unchanged files from the catalogue), in the
  // background; pump() takes the result and saves it to `path`
  void rescan(const std::string& root);
  bool scanning() const { return job_.valid(); }
  // a frame's housekeeping: a scan finished
  void pump();
  void draw(float scale);

  // the rows of the table as last drawn: tracks (LIBRARY) or findings (CHECKS)
  const std::vector<size_t>& rows() const { return rows_; }

 private:
  void loaded();          // the catalogue changed: the report, the groups
  void draw_bar(const Theme& t, float scale);
  void draw_library(const Theme& t, float scale);
  void draw_checks(const Theme& t, float scale);
  void draw_track(const Theme& t, float scale, float h);
  void draw_list(const Theme& t, float scale, const std::vector<std::pair<std::string, size_t>>& items,
                 const std::string& chosen, const std::vector<std::string>& tips, int& clicked);
  std::string group_of(const Track& tr) const;
  void make_rows(int sort_col, bool ascending);

  const std::vector<std::pair<std::string, size_t>>& groups();  // the view's, with their counts

  std::vector<size_t> rows_;
  std::string rows_key_;   // what rows_ was made for
  std::vector<std::pair<std::string, size_t>> groups_;
  std::string groups_key_;
  int version_ = 0;        // the catalogue's: a load or a scan
  std::future<Catalogue> job_;
  std::shared_ptr<std::atomic<size_t>> done_, total_;
  std::string scan_root_;
};

}  // namespace crate
