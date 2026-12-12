// app.hpp -- crate's window, drawn with ImGui on the suite's look
// (software/shared/look, the rules in software/precession/app/DESIGN.md).
// It shows the catalogue and the checks, and writes the catalogue -- after a
// rescan, and as tempos are measured (tactus, tempo.hpp), which it does in
// the background for every track not yet measured. Into the library it
// writes the names and the moods. Each time it reads the library -- a
// folder dropped, rescan -- it tidies the names by itself (names.hpp; the
// user, 2026-12-06: "a programme that automatically corrects these on drag
// in"): the title and artist tags, each file renamed to match where it
// carries the store's name, every change in a log (tidylog.hpp) that CHECKS
// "names tidied" shows and can undo. The moods: below.
//
// Three tabs. LIBRARY: the tracks by a view -- all, by mood, by month, by
// shelf -- a group of the view chosen in the column, the group's tracks in a
// table (sorted by any column, narrowed by the filter), the chosen track's
// facts and copies in a column at its right (2026-12-06: the table the full
// height). CHECKS: the kinds of finding in the column, the chosen kind's
// findings in the table, the track a finding is about at its right. STICK (2026-12-06, stick.hpp): a profile, a way to sync and a
// drive in the column; the plan in the table -- made in the background
// whenever one of them changes, reading only -- and BUILD under it, the one
// place the window writes anything but its catalogue: copies onto the stick.
//
// LIBRARY's mood cells take a mood (2026-12-06, the user: "click the mood
// field in the browser, type mood tag and press enter, this writes it to
// TREKK_MOOD"): i-v and Enter writes it into every copy, in the background,
// and the next track down the table with no mood opens -- playing, if one
// was playing -- so a new month is gone through by ear. A click elsewhere,
// or Esc, closes it with nothing written.
//
// Under every tab, the PLAYER (2026-12-06, player.hpp): a track out loud on
// the system's default output -- double-click a row, or Enter; Space plays
// and pauses -- with the usual transport, the time, the volume, and the
// track's overview to seek on. Next and previous follow the list it was
// played from, as it stood then.
//
// Everything is drawn from the App, never from a window, so --shot draws
// what the window would (window.hpp).
#pragma once

#include <atomic>
#include <deque>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "catalogue.hpp"
#include "checks.hpp"
#include "finds.hpp"
#include "intake.hpp"
#include "labels.hpp"
#include "names.hpp"
#include "player.hpp"
#include "stick.hpp"

struct Theme;

namespace crate {

class App {
 public:
  ~App();   // stops a tempo measurement within a block of audio
  std::string path;       // the catalogue's file
  Catalogue cat;
  Report report;
  std::string error;      // why the last load or scan failed, if one did

  int theme_i = 1;  // Elektron, as precession's and scenelab's windows open (the user, 2026-12-06:
                    // "base the gui on the other guis ... more orange, slightly larger font")
  int tab = 0, want_tab = -1;   // 0 LIBRARY, 1 CHECKS, 2 STICK
  int by = 1;                   // the view: 0 all, 1 mood, 2 month, 3 shelf
  std::string group;            // the view's group chosen ("" = the first)
  int kind = -1;                // CHECKS: the kind chosen (-1 = the first found)
  long selected = -1;           // the track shown at the table's right
  char filter[160] = {};

  // the labels looked up for tracks whose tags name none (labels.hpp):
  // found beside the catalogue or in the repo's tracks_data/ on open, or a
  // labels.json dropped on the window (kept beside the catalogue)
  Labels labels;
  std::string labels_error;
  // a labels.json; `keep` copies it beside the catalogue, to be found again
  bool use_labels(const std::string& file, bool keep);
  // a track's label: its tag's, else the one looked up (`found` set), else ""
  std::string label_of(size_t track, const LabelFound** found = nullptr) const;

  // the month each track was FOUND (finds.hpp), from the SoundCloud month
  // playlists' store: months.json beside the catalogue or the repo's
  // tracks_data/months/tracks.json on open, or a store dropped on the
  // window (kept beside the catalogue as months.json). Shown, never written
  Finds finds;
  std::string finds_error;
  bool use_finds(const std::string& file, bool keep);
  const Find& find_of(size_t track) const;  // its month "" if none

  // a catalogue file; one not there yet is an empty library, and a rescan
  // (or a folder dropped on the window) fills it
  bool open(const std::string& catalogue);
  // read `root` again (unchanged files from the catalogue), in the
  // background; pump() takes the result and saves it to `path`
  void rescan(const std::string& root);
  bool scanning() const { return job_.valid(); }
  // the tempos of the tracks not yet measured, in the background (all but
  // one of the cores); each lands in the catalogue as it comes, saved every
  // few seconds. The window starts it on opening and after each rescan
  void measure();
  bool measuring() const { return tempo_job_.valid(); }
  // a frame's housekeeping: a scan finished, tempos measured
  void pump();
  void draw(float scale);

  // CHECKS "names to tidy": the tracks of the rows shown tidied (names.hpp),
  // every copy, in the background, each change logged and read back into
  // the catalogue. The playing file is left (a tidy may rename it, and the
  // player plays it by name): the next read tidies it. A read does this
  // itself, for every name to tidy, once it is done
  void tidy(const std::vector<size_t>& findings);
  // CHECKS "names tidied": the tidies of the rows shown put back -- title,
  // artist, file name -- and the tracks kept as they are from then on
  void undo(const std::vector<size_t>& findings);
  bool tidying() const { return tidy_job_.valid(); }
  // the names tidied, as the log beside the catalogue holds them
  const std::vector<TidyEntry>& tidy_log() const { return tidy_log_; }

  // LIBRARY: the mood cell of `track` opened to type into (-1 closes it)
  void edit_mood(long track);
  long editing_mood() const { return mood_edit_; }
  // LIBRARY: the month cell of `track` opened to type into (-1 closes it),
  // as a mood is (2026-12-12, the user: "type the month like a mood")
  void edit_month(long track);
  long editing_month() const { return month_edit_; }
  const std::map<long, std::pair<float, float>>& month_cells() const { return month_cells_; }
  // moods and months typed and not yet written into their files
  bool writing_moods() const { return mood_job_.valid() || !mood_queue_.empty(); }
  // the moods and months that could not be written ("file: why")
  const std::vector<std::string>& mood_problems() const { return mood_problems_; }
  // where each mood cell was last drawn, its centre on the screen (for a
  // test to click; rows off screen are not there)
  const std::map<long, std::pair<float, float>>& mood_cells() const { return mood_cells_; }

  // LIBRARY's inbox view (intake.hpp): the tracks in _inbox/, what each
  // waits on or where it goes; file_inbox() files the ready ones, in the
  // background, then reads the library again
  const IntakePlan& intake() const { return intake_; }
  void file_inbox();
  bool filing() const { return file_job_.valid(); }
  const std::string& file_result() const { return file_result_; }
  const std::vector<std::string>& file_problems() const { return file_problems_; }

  // the rows of the table as last drawn: tracks (LIBRARY) or findings (CHECKS)
  const std::vector<size_t>& rows() const { return rows_; }

  // STICK: the profiles found (stick.hpp), the one chosen, how to sync, and
  // the drive or folder to build onto
  std::vector<Profile> profiles;
  std::vector<std::string> profile_errors;  // "file: why", for a profile that would not read
  int profile_i = 0;
  int sync_i = 0;               // 0 add, 1 match, 2 fresh
  char stick_path[512] = {};
  bool show_kept = false;       // the plan's kept files in the table too
  void stick_to(const std::string& path);
  // a plan being made or a build running
  bool stick_busy() const { return plan_job_.valid() || build_job_.valid(); }
  const StickPlan& stick_plan() const { return plan_; }

  // the player: `order` the list it is played from (tracks), so next and
  // previous follow it; none, the track alone
  Player player;
  void play_track(long track, const std::vector<size_t>* order, double at = 0);
  void step(int dir);     // the next (1) or previous (-1) in that list
  void play_pause();      // the chosen track when nothing is loaded
  long playing() const { return playing_; }

 private:
  void loaded();          // the catalogue changed: the report, the groups
  void draw_bar(const Theme& t, float scale);
  void draw_library(const Theme& t, float scale);
  void draw_checks(const Theme& t, float scale);
  void draw_stick(const Theme& t, float scale);
  void draw_build(const Theme& t, float scale, float h);
  void find_sticks();     // the profiles again, and the drives
  std::string plan_key() const;
  void draw_track(const Theme& t, float scale, float w, float h);
  void draw_bpm(const Theme& t, const Track& tr);
  // a column's list: each name with its count at the right (or `right`'s
  // text, where given)
  void draw_list(const Theme& t, float scale, const std::vector<std::pair<std::string, size_t>>& items,
                 const std::string& chosen, const std::vector<std::string>& tips, int& clicked,
                 const std::vector<std::string>* right = nullptr, const std::vector<bool>* hot = nullptr);
  std::string group_of(const Track& tr) const;
  void make_rows(int sort_col, bool ascending);

  const std::vector<std::pair<std::string, size_t>>& groups();  // the view's, with their counts

  std::vector<long> label_found_;  // per track: into labels.found, -1 none
  std::vector<Find> finds_;        // per track: where it was found
  std::vector<size_t> rows_;
  std::string rows_key_;   // what rows_ was made for
  std::vector<std::pair<std::string, size_t>> groups_;
  std::string groups_key_;
  int version_ = 0;        // the catalogue's: a load or a scan
  std::future<Catalogue> job_;
  std::shared_ptr<std::atomic<size_t>> done_, total_;
  std::string scan_root_;

  // the tempo measurement: its results, by audio, handed over under the lock
  struct Measure {
    std::mutex lock;
    std::vector<std::pair<std::string, Tempo>> results;
    std::atomic<size_t> done{0}, total{0};
    std::atomic<bool> stop{false};
  };
  std::shared_ptr<Measure> measure_;
  std::future<void> tempo_job_;
  double saved_at_ = 0;    // when measured tempos were last saved
  bool unsaved_ = false;
  void take_tempos(bool finished);

  // STICK: the plan shown and the catalogue it was made against (a build
  // writes from that one, whatever a rescan does meanwhile), the job making
  // the next, the build running
  std::vector<Drive> drives_;
  double drives_at_ = -1e9;
  int last_tab_ = -1;
  StickPlan plan_;
  std::shared_ptr<const Catalogue> plan_cat_;
  std::string plan_key_, plan_job_key_;
  std::future<StickPlan> plan_job_;
  std::shared_ptr<const Catalogue> plan_job_cat_;
  std::future<std::string> build_job_;
  std::shared_ptr<StickProgress> build_pr_;
  std::shared_ptr<std::vector<std::string>> build_problems_;
  std::string build_result_;            // "built", "stopped", or why it failed; "" before one
  std::vector<std::string> problems_;   // the last build's
  int builds_ = 0;

  // the tidy's (or an undo's): what to write, made on the window's thread;
  // how it went, each file written read again for the catalogue
  struct TidyRun {
    bool undo = false, automatic = false;
    std::atomic<size_t> done{0};
    size_t total = 0, written = 0, renamed = 0;
    std::vector<std::string> problems;   // "file: why"
    struct Done {
      std::string from, to;   // below the root
      FileRec file;           // read again at `to`
      bool read = false;      // false: it could not be (the next rescan will)
    };
    std::vector<Done> files;
  };
  std::future<void> tidy_job_;
  std::shared_ptr<TidyRun> tidy_run_;
  std::string tidy_result_;              // "tidied N" / "put back N" once one has run
  std::vector<std::string> tidy_problems_;
  std::vector<TidyEntry> tidy_log_;      // the log beside the catalogue
  bool tidy_wanted_ = false;             // a read done: its names to tidy, once nothing else writes
  std::string tidy_said_;                // the bar's word after a read's tidy: "tidied N"
  void tidy_all();
  void stop_measuring();   // what it has measured kept; measure() goes on later
  void tidy_tracks(const std::vector<size_t>& findings, bool automatic);
  void take_tidy();
  void draw_tidy(const Theme& t, float scale);
  void draw_undo(const Theme& t, float scale);
  void draw_tidy_result(const Theme& t, float scale);

  // the mood typed into a cell: the one open, and the writes, one track at
  // a time, each re-read into the catalogue when written
  long mood_edit_ = -1;
  char mood_buf_[8] = {};
  int mood_frames_ = 0;     // since it opened: focus lands on the first
  bool mood_bad_ = false;   // Enter on something not i-v
  struct MoodWrite {
    std::string lead, mood;           // the track, by its lead file; the value typed
    std::vector<std::string> rels;    // its copies
    std::string field = "TREKK_MOOD"; // or TREKK_MONTH
  };
  struct MoodDone {
    std::string lead, mood, field;
    std::vector<FileRec> files;       // each copy written, read again
    std::vector<std::string> problems;
  };
  std::deque<MoodWrite> mood_queue_;
  std::future<MoodDone> mood_job_;
  std::map<std::string, std::string> mood_pending_;   // lead -> the mood being written
  std::vector<std::string> mood_problems_;
  std::map<long, std::pair<float, float>> mood_cells_;
  void draw_mood_cell(const Theme& t, const Theme& rt, size_t track);
  void commit_mood(size_t track, const std::string& mood);
  void take_mood(MoodDone d);
  // the month typed into a cell: its own cell, the same queue
  long month_edit_ = -1;
  char month_buf_[16] = {};
  int month_frames_ = 0;
  bool month_bad_ = false;
  std::map<std::string, std::string> month_pending_;   // lead -> the month being written
  std::map<long, std::pair<float, float>> month_cells_;
  void draw_month_cell(const Theme& t, const Theme& rt, size_t track);
  void commit_month(size_t track, const std::string& month);
  void queue_write(size_t track, const std::string& field, const std::string& value);
  // the inbox: its plan, each track's status ("" not in it), the filing
  IntakePlan intake_;
  std::vector<std::string> intake_status_;
  std::future<std::vector<IntakeDone>> file_job_;
  std::shared_ptr<std::atomic<size_t>> file_done_;
  std::string file_result_;
  std::vector<std::string> file_problems_;
  bool rescan_wanted_ = false;   // filed while a typed value waited: read once it is written
  void take_filed(std::vector<IntakeDone> done);
  void draw_file_inbox(const Theme& t, float scale);

  // the player's
  void draw_player(const Theme& t, float scale, float h);
  void play_at(size_t qi, bool play, double at = 0);
  long track_of(const std::string& lead) const;   // by its lead file; -1 none
  std::vector<std::string> queue_;   // the list played from: each track's lead file, below the root
  size_t qi_ = 0;                    // where in it
  long playing_ = -1;                // the track loaded, into cat.tracks (-1: none, or gone)
  long scroll_to_ = -1;              // a track to bring into the table's view
};

}  // namespace crate
