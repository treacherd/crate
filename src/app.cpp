// app.cpp -- see app.hpp.
#include "app.hpp"
#include "tagwrite.hpp"

#include "../../precession/core/src/trekk_root.hpp"  // exe_path

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <set>
#include <thread>

#include "imgui.h"
#include "kit.hpp"
#include "text.hpp"
#include "themes.hpp"

namespace crate {

namespace {

ImVec4 v4(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

template <class F>
void section(const Theme& t, const char* id, ImVec2 size, F body) {
  ImGui::PushStyleColor(ImGuiCol_ChildBg, v4(t.panel));
  ImGui::BeginChild(id, size, ImGuiChildFlags_AlwaysUseWindowPadding,
                    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
  body();
  ImGui::EndChild();
  ImGui::PopStyleColor();
}

std::string mmss(double s) {
  const int n = static_cast<int>(std::lround(s));
  char b[16];
  std::snprintf(b, sizeof b, "%d:%02d", n / 60, n % 60);
  return b;
}

int mood_rank(const std::string& m) {
  for (int i = 0; i < 5; ++i)
    if (m == kMoods[i]) return i;
  return 9;
}

double number(const std::string& s) { return s.empty() ? -1 : std::atof(s.c_str()); }

// what a looked-up label rests on, for its tooltip
std::string label_tip(const LabelFound& f) {
  std::string s = "Not from the tags: looked up (tracks_data/labels.py), from the Bandcamp purchase this track's "
                  "album or title names.\n";
  s += f.self && f.sure == "sure" ? "A SELF-RELEASE: the artist's own."
       : f.self ? "Most likely a SELF-RELEASE: sold from the artist's own page, and nothing names a label."
       : f.sure == "likely" ? "LIKELY: sold from a page that is not the artist's, nothing else known about it."
                            : "SURE.";
  if (!f.why.empty()) s += "\n" + f.why;
  if (!f.source.empty()) s += "\n" + f.source;
  return s;
}

// TRACK's column at a tab's right: under a quarter of it, 64u at least (a
// long album or path wraps), 110u at most -- the table keeps the rest
float info_width(float avail, const Grid& g) { return std::clamp(avail * 0.23f, 64 * g.u, 110 * g.u); }

// a table row you are on: filled `accent` as a list's chosen row, hovered or not
void push_on(const Theme& t) {
  const ImU32 c = kit::alpha(t.accent, 0.75f);
  ImGui::PushStyleColor(ImGuiCol_Header, c);
  ImGui::PushStyleColor(ImGuiCol_HeaderHovered, c);
  ImGui::PushStyleColor(ImGuiCol_HeaderActive, c);
}

void mono(const Theme& t, const char* s, ImU32 ink) {
  if (t.mono) ImGui::PushFont(t.mono);
  ImGui::TextColored(v4(ink), "%s", s);
  if (t.mono) ImGui::PopFont();
}

const char* kViews[] = {"all", "mood", "month", "shelf", "inbox"};

// the inbox view's groups, in this order (intake.hpp's statuses)
const char* kInboxGroups[] = {"ready", "month to type", "tags to fix", "filed already"};
int inbox_rank(const std::string& s) {
  for (int k = 0; k < 4; ++k)
    if (s == kInboxGroups[k]) return k;
  return 4;
}

}  // namespace

// ── the catalogue ────────────────────────────────────────────────────────

App::~App() {
  if (measure_) measure_->stop = true;   // the job's future then waits a block of audio at most
  if (build_pr_) build_pr_->stop = true; // a build stops after the block it is writing
}

bool App::open(const std::string& catalogue) {
  if (measuring()) {  // another catalogue's tempos: stopped, not merged into this one
    measure_->stop = true;
    tempo_job_.wait();
    tempo_job_ = std::future<void>();
    measure_.reset();
  }
  path = catalogue;
  error.clear();
  tidy_log_ = read_tidy_log(tidy_log_path(path));
  std::error_code ec;
  if (!std::filesystem::exists(std::filesystem::u8path(catalogue), ec)) {
    cat = Catalogue();
    loaded();
    return true;
  }
  Catalogue c;
  if (!load(catalogue, c, error)) return false;
  cat = std::move(c);
  if (labels.path.empty()) {
    const std::string found = find_labels(catalogue, trekk::exe_path().u8string());
    if (!found.empty()) use_labels(found, false);
  }
  if (finds.path.empty()) {
    const std::string found = find_finds(catalogue, trekk::exe_path().u8string());
    if (!found.empty()) use_finds(found, false);
  }
  loaded();
  find_sticks();
  return true;
}

bool App::use_labels(const std::string& file, bool keep) {
  Labels l;
  if (!load_labels(file, l, labels_error)) return false;
  labels_error.clear();
  labels = std::move(l);
  if (keep && !path.empty()) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path beside = fs::u8path(path).parent_path() / "labels.json";
    if (!fs::equivalent(fs::u8path(file), beside, ec)) {
      fs::copy_file(fs::u8path(file), beside, fs::copy_options::overwrite_existing, ec);
      if (!ec) labels.path = beside.u8string();
    }
  }
  loaded();
  return true;
}

bool App::use_finds(const std::string& file, bool keep) {
  Finds f;
  if (!load_finds(file, f, finds_error)) return false;
  finds_error.clear();
  finds = std::move(f);
  if (keep && !path.empty()) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path beside = fs::u8path(path).parent_path() / "months.json";
    if (!fs::equivalent(fs::u8path(file), beside, ec)) {
      fs::copy_file(fs::u8path(file), beside, fs::copy_options::overwrite_existing, ec);
      if (!ec) finds.path = beside.u8string();
    }
  }
  loaded();
  return true;
}

const Find& App::find_of(size_t track) const {
  static const Find kNone;
  return track < finds_.size() ? finds_[track] : kNone;
}

std::string App::label_of(size_t track, const LabelFound** found) const {
  if (found) *found = nullptr;
  const Tags& g = cat.tags(cat.tracks[track]);
  if (!g.label.empty()) return g.label;
  if (track >= label_found_.size() || label_found_[track] < 0) return "";
  const LabelFound& f = labels.found[static_cast<size_t>(label_found_[track])];
  if (found) *found = &f;
  return f.label;
}

void App::loaded() {
  label_found_.assign(cat.tracks.size(), -1);
  for (size_t i = 0; i < cat.tracks.size(); ++i)
    if (const LabelFound* f = labels.of(cat.tags(cat.tracks[i])))
      label_found_[i] = static_cast<long>(f - labels.found.data());
  finds_ = finds.path.empty() ? std::vector<Find>(cat.tracks.size()) : finds.match(cat, &labels);
  intake_ = plan_intake(cat, finds_, &labels);
  intake_status_.assign(cat.tracks.size(), "");
  for (const IntakeItem& it : intake_.items) intake_status_[it.track] = it.status;
  report = check(cat, &labels, &tidy_log_);
  ++version_;
  rows_key_.clear();
  groups_key_.clear();
  if (selected >= static_cast<long>(cat.tracks.size())) selected = -1;
  playing_ = queue_.empty() ? -1 : track_of(queue_[qi_]);
}

void App::rescan(const std::string& root) {
  if (scanning() || writing_moods() || tidying() || filing()) return;
  error.clear();
  tidy_said_.clear();
  scan_root_ = root;
  done_ = std::make_shared<std::atomic<size_t>>(0);
  total_ = std::make_shared<std::atomic<size_t>>(0);
  auto prev = std::make_shared<Catalogue>(cat);
  auto done = done_, total = total_;
  const int threads = static_cast<int>(std::max(1u, std::thread::hardware_concurrency()));
  job_ = std::async(std::launch::async, [root, prev, done, total, threads] {
    return scan(root, prev.get(), threads, [done, total](size_t d, size_t n) {
      *done = d;
      *total = n;
    });
  });
}

void App::measure() {
  if (measuring() || !have_tempo() || cat.root.empty()) return;
  std::vector<std::pair<std::string, std::string>> todo;  // audio, file
  const std::filesystem::path base = std::filesystem::u8path(cat.root);
  for (const Track& tr : cat.tracks) {
    const FileRec& f = cat.files[tr.lead];
    if (f.tempo.by == kTempoBy || f.media.audio.empty()) continue;
    todo.emplace_back(f.media.audio, (base / std::filesystem::u8path(f.path)).u8string());
  }
  if (todo.empty()) return;
  measure_ = std::make_shared<Measure>();
  measure_->total = todo.size();
  auto m = measure_;
  // all but one core: the window stays quick
  const int threads = std::max(1, static_cast<int>(std::thread::hardware_concurrency()) - 1);
  tempo_job_ = std::async(std::launch::async, [m, todo = std::move(todo), threads] {
    std::atomic<size_t> next{0};
    auto work = [&] {
      for (size_t k; !m->stop && (k = next++) < todo.size();) {
        Tempo t;
        std::string err;
        if (!measure_tempo(todo[k].second, t, err, &m->stop)) {
          if (m->stop) return;
          t = Tempo();  // cannot be decoded: no tempo, and not tried again
          t.by = kTempoBy;
        }
        {
          std::lock_guard<std::mutex> l(m->lock);
          m->results.emplace_back(todo[k].first, t);
        }
        ++m->done;
      }
    };
    std::vector<std::thread> pool;
    for (int i = 1; i < threads; ++i) pool.emplace_back(work);
    work();
    for (auto& th : pool) th.join();
  });
}

// the tempos measured since the last frame, into every file with that audio;
// the catalogue saved (and the tracks and checks made again) every few
// seconds, and at the end
void App::take_tempos(bool finished) {
  std::vector<std::pair<std::string, Tempo>> got;
  {
    std::lock_guard<std::mutex> l(measure_->lock);
    got.swap(measure_->results);
  }
  if (!got.empty()) {
    const std::map<std::string, Tempo> by(got.begin(), got.end());
    for (FileRec& f : cat.files) {
      auto it = by.find(f.media.audio);
      if (it != by.end()) f.tempo = it->second;
    }
    unsaved_ = true;
  }
  const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
  if (unsaved_ && (finished || now - saved_at_ > 5.0)) {
    fold(cat);  // the same tracks in the same order: the selection stands
    std::string err;
    if (!save(path, cat, err)) error = err;
    saved_at_ = now;
    unsaved_ = false;
    loaded();
  }
}

void App::pump() {
  player.pump();
  if (player.ended() && qi_ + 1 < queue_.size()) play_at(qi_ + 1, true);  // on down the list, as a player does
  if (plan_job_.valid() && plan_job_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    plan_ = plan_job_.get();
    plan_cat_ = plan_job_cat_;
    plan_key_ = plan_job_key_;
  }
  if (build_job_.valid() && build_job_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    const std::string why = build_job_.get();
    build_result_ = why.empty() ? "built" : why;
    problems_ = *build_problems_;
    ++builds_;  // the stick changed: planned again
  }
  if (mood_job_.valid() && mood_job_.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
    take_mood(mood_job_.get());
  if (!mood_job_.valid() && !mood_queue_.empty() && !scanning() && !tidying() && !filing()) {
    MoodWrite w = std::move(mood_queue_.front());
    mood_queue_.pop_front();
    mood_job_ = std::async(std::launch::async, [root = cat.root, w] {
      namespace fs = std::filesystem;
      MoodDone d{w.lead, w.mood, w.field, {}, {}};
      for (const std::string& rel : w.rels) {
        std::string err;
        if (!write_fields((fs::u8path(root) / fs::u8path(rel)).u8string(), {{w.field, w.mood}}, err)) {
          d.problems.push_back(rel + ": " + err);
          continue;
        }
        FileRec f;
        f.path = rel;
        if (reread(root, f)) d.files.push_back(std::move(f));
        else d.problems.push_back(rel + ": written, but not read again: rescan");
      }
      return d;
    });
  }
  if (filing() && file_job_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) take_filed(file_job_.get());
  if (rescan_wanted_ && !scanning() && !writing_moods() && !tidying() && !filing()) {
    rescan_wanted_ = false;
    rescan(cat.root);
  }
  if (tidy_wanted_ && !scanning() && !tidying() && !writing_moods() && !filing()) {
    tidy_wanted_ = false;
    tidy_all();
  }
  if (tidying() && tidy_job_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    tidy_job_.get();
    take_tidy();
  }
  if (measuring()) {
    const bool finished = tempo_job_.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    take_tempos(finished);
    if (finished) {
      tempo_job_.get();
      measure_.reset();
      measure();  // tracks a rescan brought in meanwhile
    }
  }
  if (!job_.valid() || job_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
  Catalogue c = job_.get();
  if (c.files.empty()) {
    error = "no audio files found in " + scan_root_;
    return;
  }
  std::string err;
  if (!save(path, c, err)) error = err;
  cat = std::move(c);
  selected = -1;
  loaded();
  measure();
  tidy_wanted_ = true;   // its names, tidied by themselves (the user: "automatically corrects these on drag in")
}

// ── the views ────────────────────────────────────────────────────────────

std::string App::group_of(const Track& tr) const {
  switch (by) {
    case 1: return tr.mood.empty() ? "none" : tr.mood;
    case 2: return tr.month.empty() ? "none" : tr.month;
    case 3: return tr.shelf.empty() ? "none" : tr.shelf;
    case 4: {   // "" for a track not in the inbox: in no group
      const size_t i = static_cast<size_t>(&tr - cat.tracks.data());
      return i < intake_status_.size() ? intake_status_[i] : "";
    }
    default: return "all";
  }
}

const std::vector<std::pair<std::string, size_t>>& App::groups() {
  const std::string key = std::to_string(version_) + "/" + std::to_string(by);
  if (key == groups_key_) return groups_;
  groups_key_ = key;
  std::map<std::string, size_t> n;
  for (const Track& tr : cat.tracks)
    if (const std::string g = group_of(tr); !g.empty()) ++n[g];
  groups_.assign(n.begin(), n.end());
  auto none_last = [](const std::string& a, const std::string& b) { return (a == "none") < (b == "none"); };
  std::sort(groups_.begin(), groups_.end(), [&](const auto& a, const auto& b) {
    if (a.first == "none" || b.first == "none") return none_last(a.first, b.first);
    if (by == 1) return mood_rank(a.first) < mood_rank(b.first);
    if (by == 2) return a.first > b.first;  // the newest month first
    if (by == 4) return inbox_rank(a.first) < inbox_rank(b.first);
    return a.first < b.first;
  });
  return groups_;
}

void App::make_rows(int col, bool asc) {
  const std::string key = std::to_string(version_) + "/" + std::to_string(tab) + "/" + std::to_string(by) + "/" +
                          group + "/" + std::to_string(kind) + "/" + filter + "/" + std::to_string(col) +
                          (asc ? "+" : "-");
  if (key == rows_key_) return;
  rows_key_ = key;
  rows_.clear();
  std::vector<std::string> words;
  {
    const std::string f = norm(filter);
    for (size_t a = 0, b; a < f.size(); a = b + 1) {
      b = f.find(' ', a);
      if (b == std::string::npos) b = f.size();
      if (b > a) words.push_back(f.substr(a, b - a));
    }
  }
  auto matches = [&](const std::string& hay) {
    for (const std::string& w : words)
      if (hay.find(w) == std::string::npos) return false;
    return true;
  };
  if (tab == 1) {
    const std::string id = kind >= 0 && kind < static_cast<int>(kKindCount) ? kKinds[kind].id : "";
    for (size_t i = 0; i < report.findings.size(); ++i)
      if (report.findings[i].kind == id && matches(norm(report.findings[i].what))) rows_.push_back(i);
    return;
  }
  for (size_t i = 0; i < cat.tracks.size(); ++i) {
    const Track& tr = cat.tracks[i];
    if (by != 0 && (group.empty() || group_of(tr) != group)) continue;
    if (!words.empty()) {
      const Tags& g = cat.tags(tr);
      if (!matches(norm(g.artist + " " + g.title + " " + g.album + " " + label_of(i) + " " + g.genre + " " + tr.comment)))
        continue;
    }
    rows_.push_back(i);
  }
  auto text = [&](size_t i) -> std::string {
    const Track& tr = cat.tracks[i];
    const Tags& g = cat.tags(tr);
    switch (col) {
      case 0: return norm(g.artist);
      case 1: return norm(g.title);
      case 2: return norm(label_of(i));
      case 4: return g.key;
      case 6: return tr.month.empty() ? find_of(i).month : tr.month;  // a track found, not yet filed, by that month
      default: return "";
    }
  };
  auto value = [&](const Track& tr) -> double {
    switch (col) {
      case 3: return cat.tags(tr).bpm.empty() ? tr.tempo.bpm : number(cat.tags(tr).bpm);
      case 5: return mood_rank(tr.mood);
      case 7: return cat.media(tr).seconds;
      case 8: return cat.media(tr).kbps;
      case 9: return static_cast<double>(tr.copies.size());
      default: return 0;
    }
  };
  const bool textual = col == 0 || col == 1 || col == 2 || col == 4 || col == 6;
  std::stable_sort(rows_.begin(), rows_.end(), [&](size_t a, size_t b) {
    const Track &x = cat.tracks[a], &y = cat.tracks[b];
    if (textual) {
      const std::string p = text(a), q = text(b);
      if (p.empty() != q.empty()) return q.empty();  // the empty last, either way
      return asc ? p < q : q < p;
    }
    const double p = value(x), q = value(y);
    return asc ? p < q : q < p;
  });
}

// ── drawing ──────────────────────────────────────────────────────────────

// the BPM column: the tag; tactus's tempo, dim, where there is no tag; the
// tag hot where it and a steady tempo differ by more than 1 bpm
void App::draw_bpm(const Theme& t, const Track& tr) {
  const Tags& g = cat.tags(tr);
  const bool steady = tr.tempo.bpm > 0 && tr.tempo.steady >= kSteadyEnough;
  char b[32];
  std::snprintf(b, sizeof b, "%.2f", tr.tempo.bpm);
  if (g.bpm.empty()) {
    if (!steady) return;
    mono(t, b, t.dim);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("No BPM tag: the tempo tactus counts through the track");
    return;
  }
  const bool off = steady && std::fabs(number(g.bpm) - tr.tempo.bpm) > 1.0;
  mono(t, g.bpm.c_str(), off ? t.hot : t.text);
  if (off && ImGui::IsItemHovered())
    ImGui::SetTooltip("The tag says %s; tactus counts %s through the track", g.bpm.c_str(), b);
}

void App::draw_list(const Theme& t, float scale, const std::vector<std::pair<std::string, size_t>>& items,
                    const std::string& chosen, const std::vector<std::string>& tips, int& clicked,
                    const std::vector<std::string>* right, const std::vector<bool>* hot) {
  const Grid g = grid(scale);
  const float lh = ImGui::GetFrameHeight();
  clicked = -1;
  for (size_t i = 0; i < items.size(); ++i) {
    const bool on = items[i].first == chosen;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    ImGui::PushID(static_cast<int>(i));
    if (ImGui::InvisibleButton("g", ImVec2(w, lh))) clicked = static_cast<int>(i);
    const bool hov = ImGui::IsItemHovered();
    ImGui::PopID();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (on) dl->AddRectFilled(p, ImVec2(p.x + w, p.y + lh), kit::alpha(t.accent, 0.75f), t.rounding);
    else if (hov) dl->AddRectFilled(p, ImVec2(p.x + w, p.y + lh), t.step_off, t.rounding);
    const ImVec2 ts = ImGui::CalcTextSize(items[i].first.c_str());
    const bool empty = items[i].second == 0 && !right;
    const bool is_hot = hot && i < hot->size() && (*hot)[i];
    ImFont* mf = t.mono ? t.mono : ImGui::GetFont();
    const float msz = mf->FontSize * ImGui::GetIO().FontGlobalScale;
    const std::string n = right && i < right->size() ? (*right)[i] : std::to_string(items[i].second);
    const ImVec2 ns = mf->CalcTextSizeA(msz, 1e9f, 0, n.c_str());
    // the name, cut short of the figure at the right (its whole self in the tooltip)
    dl->PushClipRect(p, ImVec2(p.x + w - 4 * g.u - ns.x, p.y + lh), true);
    dl->AddText(ImVec2(p.x + 2 * g.u, p.y + (lh - ts.y) * 0.5f),
                is_hot ? t.hot : on || hov ? t.text : empty ? kit::alpha(t.dim, 0.5f) : t.dim, items[i].first.c_str());
    dl->PopClipRect();
    dl->AddText(mf, msz, ImVec2(p.x + w - 2 * g.u - ns.x, p.y + (lh - ns.y) * 0.5f), on ? t.text : t.dim, n.c_str());
    if (hov && i < tips.size() && !tips[i].empty()) ImGui::SetTooltip("%s", tips[i].c_str());
  }
}

void App::draw(float scale) {
  const Theme& t = theme(theme_i);
  const Grid g = grid(scale);
  ImGuiViewport* vp = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(vp->Pos);
  ImGui::SetNextWindowSize(vp->Size);
  if (t.font) ImGui::PushFont(t.font);
  ImGui::Begin("crate", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                   ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoSavedSettings);
  draw_bar(t, scale);
  ImGui::Dummy(ImVec2(0, g.u - ImGui::GetStyle().ItemSpacing.y));
  if (ImGui::BeginTabBar("tabs")) {
    const char* tabs[] = {"LIBRARY", "CHECKS", "STICK"};
    for (int i = 0; i < 3; ++i) {
      const ImGuiTabItemFlags f = want_tab == i ? ImGuiTabItemFlags_SetSelected : 0;
      if (ImGui::BeginTabItem(tabs[i], nullptr, f)) {
        tab = i;
        ImGui::EndTabItem();
      }
    }
    ImGui::EndTabBar();
  }
  want_tab = -1;
  ImGui::Dummy(ImVec2(0, g.region - 2 * ImGui::GetStyle().ItemSpacing.y));
  if (tab != 0 && mood_edit_ >= 0) edit_mood(-1);
  if (tab != 0 && month_edit_ >= 0) edit_month(-1);
  if (tab == 2 && last_tab_ != 2) find_sticks();  // profiles edited, a stick put in, meanwhile
  last_tab_ = tab;
  // the tab over the player, which is under every tab
  const ImGuiStyle& st = ImGui::GetStyle();
  const float player_h = st.WindowPadding.y * 2 + ImGui::GetFrameHeight() + 18 * g.u;
  const ImVec2 at = ImGui::GetCursorPos();
  const float tab_h = ImGui::GetContentRegionAvail().y - player_h - g.region;
  ImGui::BeginChild("tab", ImVec2(0, tab_h), ImGuiChildFlags_None,
                    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground);
  if (tab == 0) draw_library(t, scale);
  else if (tab == 1) draw_checks(t, scale);
  else draw_stick(t, scale);
  ImGui::EndChild();
  ImGui::SetCursorPos(ImVec2(at.x, at.y + tab_h + g.region));
  draw_player(t, scale, player_h);
  // the keys a music player answers to, unless a field is being typed in:
  // Space plays and pauses, Enter plays the chosen track. Space pauses in a
  // mood cell too: a mood has no space, and it is typed while listening
  if ((!ImGui::GetIO().WantTextInput || mood_edit_ >= 0) && ImGui::IsKeyPressed(ImGuiKey_Space, false)) play_pause();
  if (!ImGui::GetIO().WantTextInput) {
    if ((ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) && selected >= 0)
      play_track(selected, tab == 0 ? &rows_ : nullptr);
  }
  ImGui::End();
  if (t.font) ImGui::PopFont();
}

void App::draw_bar(const Theme& t, float scale) {
  const Grid g = grid(scale);
  const ImU32 dot = !error.empty() ? t.hot : scanning() ? t.dim : cat.files.empty() ? t.dim : t.accent;
  ImGui::AlignTextToFramePadding();
  if (kit::status_dot(t, dot)) {
    std::string tip = scanning()           ? "Reading the library."
                      : cat.files.empty() ? "No library read yet: drop its folder on the window."
                                          : "The catalogue, " + path + ", read " + cat.scanned + ".";
    if (!error.empty()) tip += "\n" + error;
    ImGui::SetTooltip("%s", tip.c_str());
  }
  ImGui::SameLine();
  ImGui::TextUnformatted("CRATE");
  ImGui::SameLine(0, g.gap * 3);
  if (!cat.root.empty()) {
    ImGui::TextColored(v4(t.dim), "%s", cat.root.c_str());
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip("The library's folder. Drop another folder on the window to read that one instead.");
    ImGui::SameLine(0, g.gap * 3);
  }
  char b[96];
  std::snprintf(b, sizeof b, "%zu tracks  %zu files", cat.tracks.size(), cat.files.size());
  mono(t, b, t.text);
  if (ImGui::IsItemHovered())
    ImGui::SetTooltip("Every audio file, and the tracks they fold into: a copy (the same audio, retagged or not) or "
                      "a second download (the same artist, title and length) is the same track.");
  ImGui::SameLine(0, g.gap * 3);
  if (scanning()) {
    std::snprintf(b, sizeof b, "read %zu of %zu", done_ ? done_->load() : 0, total_ ? total_->load() : 0);
    mono(t, b, t.dim);
  } else if (tidying()) {
    std::snprintf(b, sizeof b, "%s %zu of %zu", tidy_run_->undo ? "undo" : "tidy", tidy_run_->done.load(),
                  tidy_run_->total);
    mono(t, b, t.dim);
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip("%s", tidy_run_->undo ? "Names being put back as they were."
                                              : "Names being tidied: each title down to the track's own name.");
  } else if (filing()) {
    std::snprintf(b, sizeof b, "file %zu of %zu", file_done_->load(), intake_.ready);
    mono(t, b, t.dim);
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip("The inbox's ready tracks being filed: each one's fields written, then moved into the store.");
  } else if (writing_moods()) {
    std::snprintf(b, sizeof b, "write %zu", mood_queue_.size() + (mood_job_.valid() ? 1 : 0));
    mono(t, b, t.dim);
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip("Moods and months typed, being written into their files (TREKK_MOOD, TREKK_MONTH), a "
                        "track at a time.");
  } else if (!cat.root.empty()) {
    if (kit::action(t, "rescan", false, 0, true)) rescan(cat.root);
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip("Read the folder again: new, changed and gone files. Files unchanged since the last read "
                        "are taken from the catalogue. Then the names are tidied, as after every read (CHECKS > "
                        "names tidied).");
  }
  if (!tidy_said_.empty() && !tidying()) {   // a read's tidy: what it did, a click away
    ImGui::SameLine(0, g.gap * 3);
    if (kit::action(t, tidy_said_.c_str(), false)) {
      want_tab = 1;
      for (size_t k = 0; k < kKindCount; ++k)
        if (std::string(kKinds[k].id) == "tidied") kind = static_cast<int>(k);
    }
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip("Names tidied as the library was read: each title down to the track's own name. Click for "
                        "the list, where undo puts any back.");
  }
  if (measuring()) {
    ImGui::SameLine(0, g.gap * 3);
    std::snprintf(b, sizeof b, "tempo %zu of %zu", measure_->done.load(), measure_->total.load());
    mono(t, b, t.dim);
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip("tactus is counting each track's tempo through the whole track, a few at a time; each "
                        "lands in the table as it comes, and the catalogue is saved as it goes. Only new tracks "
                        "are measured next time.");
  }
  if (!mood_problems_.empty()) {
    ImGui::SameLine(0, g.gap * 3);
    std::snprintf(b, sizeof b, "%zu not written", mood_problems_.size());
    mono(t, b, t.hot);
    if (ImGui::IsItemHovered()) {
      std::string all;
      for (size_t i = 0; i < mood_problems_.size() && i < 30; ++i) all += mood_problems_[i] + "\n";
      ImGui::SetTooltip("%s", all.c_str());
    }
  }
  if (!error.empty()) {
    ImGui::SameLine(0, g.gap * 2);
    ImGui::TextColored(v4(t.hot), "can't read");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", error.c_str());
  }
  const float right = ImGui::GetWindowContentRegionMax().x;
  const float theme_w = 130 * scale;
  const float here = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + 18 * scale;
  ImGui::SameLine(std::max(right - theme_w, here));
  ImGui::SetNextItemWidth(theme_w);
  if (ImGui::BeginCombo("##theme", theme(theme_i).name)) {
    for (int i = 0; i < theme_count(); ++i)
      if (ImGui::Selectable(theme(i).name, i == theme_i)) theme_i = i;
    ImGui::EndCombo();
  }
}

void App::draw_library(const Theme& t, float scale) {
  const Grid g = grid(scale);
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  const ImVec2 avail = ImGui::GetContentRegionAvail();
  // the view's five choices on one row, and room
  float choices = 0;
  for (const char* v : kViews) choices += ImGui::CalcTextSize(v).x + 2 * ImGui::GetStyle().FramePadding.x + 1;
  const float col_w = std::max(60 * g.u, choices + 2 * ImGui::GetStyle().WindowPadding.x + 2 * g.u);
  const float info_w = info_width(avail.x, g);   // TRACK, a column at the right
  const float main_w = avail.x - col_w - info_w - 2 * g.region;

  // ── the column: the view and its groups ──
  const auto& gs = groups();
  if (by != 0 && std::none_of(gs.begin(), gs.end(), [&](const auto& x) { return x.first == group; }))
    group = gs.empty() ? "" : gs.front().first;
  section(t, "view", ImVec2(col_w, avail.y), [&] {
    kit::heading(t, "VIEW",
                 "The same tracks, grouped: by its mood (TREKK_MOOD; for a file without one, the comment, then its "
                 "mood folder), by the month it was filed in, by its shelf (A, the main body; B, the older minimal set). A view is computed from the "
                 "catalogue: no file is copied or moved for it.");
    ImGui::Dummy(ImVec2(0, g.u));
    const int hit = kit::choice(t, "by", std::vector<const char*>(std::begin(kViews), std::end(kViews)), by,
                                {"Every track", "By mood, i to v", "By the month filed, newest first",
                                 "By shelf: A, the main body; B, the older minimal set",
                                 "The new tracks in _inbox/: those ready to file, and what the rest wait on"});
    if (hit >= 0 && hit != by) by = hit, group.clear();
    ImGui::Dummy(ImVec2(0, g.u));
    if (by == 4) draw_file_inbox(t, scale);
    if (by == 0) return;
    ImGui::BeginChild("groups", ImGui::GetContentRegionAvail());
    int clicked;
    std::vector<std::string> tips;
    if (by == 1)
      for (const auto& x : gs) tips.push_back(x.first == "none" ? "No mood: no TREKK_MOOD, comment or mood folder" : "");
    if (by == 4)
      for (const auto& x : gs)
        tips.push_back(x.first == "ready"           ? "A month and a name: file puts them into the store."
                       : x.first == "month to type" ? "In no month playlist, or found by the title alone: type the "
                                                      "month it was found into its month cell."
                       : x.first == "tags to fix"   ? "No artist or title tag: nothing to name its file by."
                                                    : "Its audio is in the library already: a second download, "
                                                      "left for you to delete.");
    draw_list(t, scale, gs, group, tips, clicked);
    if (clicked >= 0) group = gs[static_cast<size_t>(clicked)].first;
    ImGui::EndChild();
  });

  // ── the table, the track ──
  ImGui::SetCursorScreenPos(ImVec2(origin.x + col_w + g.region, origin.y));
  ImGui::BeginGroup();
  section(t, "tracks", ImVec2(main_w, avail.y), [&] {
    const float head_y = ImGui::GetCursorPosY();
    char head[64];
    std::snprintf(head, sizeof head, "TRACKS");
    kit::heading(t, head,
                 "The view's group, a row a track. Click a column's name to sort by it, again to turn it round. "
                 "The filter keeps the tracks whose artist, title, album, label, genre or comment hold every word "
                 "typed.");
    ImGui::SameLine(0, g.gap);
    char n[32];
    std::snprintf(n, sizeof n, "%zu", rows_.size());
    mono(t, n, t.dim);
    // the filter at the heading's right: text in the mono face, as the code pane
    const float fw = 3 * g.knob;
    const float keep_y = ImGui::GetCursorPosY();
    ImGui::SetCursorPos(ImVec2(ImGui::GetWindowContentRegionMax().x - fw, head_y));
    ImGui::SetNextItemWidth(fw);
    if (t.mono) ImGui::PushFont(t.mono);
    ImGui::InputTextWithHint("##filter", "filter", filter, sizeof filter);
    if (t.mono) ImGui::PopFont();
    ImGui::SetCursorPosY(std::max(keep_y, ImGui::GetCursorPosY()));
    ImGui::Dummy(ImVec2(0, g.u));

    // Hideable: a right-click on a heading shows or hides a column
    const ImGuiTableFlags tf = ImGuiTableFlags_Sortable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable |
                               ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg | ImGuiTableFlags_Hideable;
    if (mood_edit_ >= 0 && std::find(rows_.begin(), rows_.end(), static_cast<size_t>(mood_edit_)) == rows_.end())
      edit_mood(-1);   // its row filtered away, or the group changed
    if (month_edit_ >= 0 && std::find(rows_.begin(), rows_.end(), static_cast<size_t>(month_edit_)) == rows_.end())
      edit_month(-1);
    if (ImGui::BeginTable("t", 10, tf, ImGui::GetContentRegionAvail())) {
      // the names stretch, by weight, into what the numbers leave; each
      // number is as wide as its widest value or its heading (and the sort
      // arrow), so none is cut when TRACK takes the right of the tab
      ImGui::TableSetupScrollFreeze(0, 1);
      const ImGuiTableColumnFlags st = ImGuiTableColumnFlags_WidthStretch;
      ImFont* mf = t.mono ? t.mono : ImGui::GetFont();
      const float msz = mf->FontSize * ImGui::GetIO().FontGlobalScale;
      auto fixed = [&](const char* name, const char* widest, ImGuiTableColumnFlags more = 0) {
        const float w = std::max(mf->CalcTextSizeA(msz, 1e9f, 0, widest).x,
                                 ImGui::CalcTextSize(name).x + ImGui::GetFontSize());
        ImGui::TableSetupColumn(name, ImGuiTableColumnFlags_WidthFixed | more, w);
      };
      const ImGuiTableColumnFlags down = ImGuiTableColumnFlags_PreferSortDescending;
      ImGui::TableSetupColumn("artist", st | ImGuiTableColumnFlags_DefaultSort, 3.0f);
      ImGui::TableSetupColumn("title", st, 3.6f);
      ImGui::TableSetupColumn("label", st, 2.0f);
      fixed("bpm", "000.00", down);
      fixed("key", "Abmin");
      fixed("mood", "iii");
      fixed("month", "0000-00?", down);
      fixed("length", "00:00");
      // in TRACK at the right, so hidden at first, for the names' room
      fixed("kbps", "000", down | ImGuiTableColumnFlags_DefaultHide);
      fixed("copies", "0", down | ImGuiTableColumnFlags_DefaultHide);
      ImGui::TableHeadersRow();
      int col = 0;
      bool asc = true;
      if (ImGuiTableSortSpecs* ss = ImGui::TableGetSortSpecs())
        if (ss->SpecsCount > 0)
          col = ss->Specs[0].ColumnIndex, asc = ss->Specs[0].SortDirection != ImGuiSortDirection_Descending;
      make_rows(col, asc);
      mood_cells_.clear();
      month_cells_.clear();
      ImGuiListClipper clip;
      clip.Begin(static_cast<int>(rows_.size()));
      if (scroll_to_ >= 0) {   // the track the player's name was clicked for, drawn so it can be scrolled to
        const auto it = std::find(rows_.begin(), rows_.end(), static_cast<size_t>(scroll_to_));
        if (it == rows_.end()) scroll_to_ = -1;
        else clip.IncludeItemByIndex(static_cast<int>(it - rows_.begin()));
      }
      while (clip.Step())
        for (int r = clip.DisplayStart; r < clip.DisplayEnd; ++r) {
          const size_t i = rows_[static_cast<size_t>(r)];
          const Track& tr = cat.tracks[i];
          const Tags& tg = cat.tags(tr);
          const Media& m = cat.media(tr);
          ImGui::TableNextRow();
          ImGui::TableSetColumnIndex(0);
          ImGui::PushID(static_cast<int>(i));
          const std::string artist = tg.artist.empty() ? "-" : tg.artist;
          const bool on = selected == static_cast<long>(i);
          // the track playing, in the accent ("transport running") where it is not the chosen row
          const bool sounding = playing_ == static_cast<long>(i) && !on;
          if (on) push_on(t);  // the track you are on: accent, as a list's row (DESIGN.md "on")
          if (sounding) ImGui::PushStyleColor(ImGuiCol_Text, v4(t.accent));
          if (ImGui::Selectable(artist.c_str(), on, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap))
            selected = static_cast<long>(i);
          if (sounding) ImGui::PopStyleColor();
          if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
            play_track(static_cast<long>(i), &rows_);
          if (on) ImGui::PopStyleColor(3);
          if (scroll_to_ == static_cast<long>(i)) ImGui::SetScrollHereY(0.5f), scroll_to_ = -1;
          ImGui::PopID();
          // on the orange row, what is dim elsewhere reads in full
          Theme lit;
          if (on) lit = t, lit.dim = t.text;
          const Theme& rt = on ? lit : t;
          ImGui::TableSetColumnIndex(1);
          ImGui::TextColored(v4(sounding ? t.accent : rt.text), "%s",
                             tg.title.empty() ? cat.files[tr.lead].path.c_str() : tg.title.c_str());
          ImGui::TableSetColumnIndex(2);
          {
            const LabelFound* lf = nullptr;
            const std::string label = label_of(i, &lf);
            ImGui::TextColored(v4(lf ? rt.dim : rt.text), "%s", label.c_str());
            if (lf && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", label_tip(*lf).c_str());
          }
          ImGui::TableSetColumnIndex(3);
          draw_bpm(rt, tr);
          ImGui::TableSetColumnIndex(4);
          mono(rt, tg.key.c_str(), rt.text);
          ImGui::TableSetColumnIndex(5);
          draw_mood_cell(t, rt, i);
          ImGui::TableSetColumnIndex(6);
          draw_month_cell(t, rt, i);
          ImGui::TableSetColumnIndex(7);
          mono(rt, mmss(m.seconds).c_str(), rt.dim);
          ImGui::TableSetColumnIndex(8);
          mono(rt, std::to_string(m.kbps).c_str(), rt.dim);
          ImGui::TableSetColumnIndex(9);
          mono(rt, std::to_string(tr.copies.size()).c_str(), tr.copies.size() > 1 ? rt.text : rt.dim);
        }
      ImGui::EndTable();
    }
  });
  ImGui::EndGroup();
  ImGui::SetCursorScreenPos(ImVec2(origin.x + col_w + g.region + main_w + g.region, origin.y));
  draw_track(t, scale, info_w, avail.y);
}

void App::draw_checks(const Theme& t, float scale) {
  const Grid g = grid(scale);
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  const ImVec2 avail = ImGui::GetContentRegionAvail();
  const float col_w = 60 * g.u;  // the view's four choices, and room
  const float info_w = info_width(avail.x, g);   // TRACK, a column at the right
  const float main_w = avail.x - col_w - info_w - 2 * g.region;

  std::vector<std::pair<std::string, size_t>> kinds;
  std::vector<std::string> tips;
  for (size_t k = 0; k < kKindCount; ++k) {
    size_t n = 0;
    for (const Finding& f : report.findings) n += f.kind == kKinds[k].id;
    kinds.emplace_back(kKinds[k].name, n);
    tips.push_back(kKinds[k].about);
  }
  if (kind < 0)
    for (size_t k = 0; k < kinds.size() && kind < 0; ++k)
      if (kinds[k].second) kind = static_cast<int>(k);
  section(t, "kinds", ImVec2(col_w, avail.y), [&] {
    kit::heading(t, "CHECKS",
                 "What is worth a look in the library, found by reading it. crate fixes one kind itself: the names, "
                 "tidied each time it reads the library -- names tidied lists them, and undo puts any back. The "
                 "rest are for you to look at.");
    ImGui::Dummy(ImVec2(0, g.u));
    int clicked;
    draw_list(t, scale, kinds, kind >= 0 ? kinds[static_cast<size_t>(kind)].first : "", tips, clicked);
    if (clicked >= 0) kind = clicked;
  });

  ImGui::SetCursorScreenPos(ImVec2(origin.x + col_w + g.region, origin.y));
  ImGui::BeginGroup();
  section(t, "findings", ImVec2(main_w, avail.y), [&] {
    const float head_y = ImGui::GetCursorPosY();
    std::string head = kind >= 0 ? kKinds[kind].name : "findings";
    for (char& c : head) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    kit::heading(t, head.c_str(), kind >= 0 ? kKinds[kind].about : nullptr);
    ImGui::SameLine(0, g.gap);
    mono(t, std::to_string(rows_.size()).c_str(), t.dim);
    if (kind >= 0 && std::string(kKinds[kind].id) == "names") draw_tidy(t, scale);
    if (kind >= 0 && std::string(kKinds[kind].id) == "tidied") draw_undo(t, scale);
    const float fw = 3 * g.knob;
    const float keep_y = ImGui::GetCursorPosY();
    ImGui::SetCursorPos(ImVec2(ImGui::GetWindowContentRegionMax().x - fw, head_y));
    ImGui::SetNextItemWidth(fw);
    if (t.mono) ImGui::PushFont(t.mono);
    ImGui::InputTextWithHint("##filter", "filter", filter, sizeof filter);
    if (t.mono) ImGui::PopFont();
    ImGui::SetCursorPosY(std::max(keep_y, ImGui::GetCursorPosY()));
    ImGui::Dummy(ImVec2(0, g.u));
    make_rows(0, true);
    if (ImGui::BeginTable("f", 1, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg, ImGui::GetContentRegionAvail())) {
      ImGuiListClipper clip;
      clip.Begin(static_cast<int>(rows_.size()));
      while (clip.Step())
        for (int r = clip.DisplayStart; r < clip.DisplayEnd; ++r) {
          const Finding& f = report.findings[rows_[static_cast<size_t>(r)]];
          ImGui::TableNextRow();
          ImGui::TableSetColumnIndex(0);
          const size_t nl = f.what.find('\n');
          const std::string first = f.what.substr(0, nl);
          ImGui::PushID(r);
          const bool on = f.track >= 0 && f.track == selected;
          if (on) push_on(t);
          if (ImGui::Selectable(first.c_str(), on) && f.track >= 0) selected = f.track;
          if (f.track >= 0 && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
            play_track(f.track, nullptr);
          if (on) ImGui::PopStyleColor(3);
          ImGui::PopID();
          if (nl != std::string::npos && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", f.what.c_str());
        }
      ImGui::EndTable();
    }
  });
  ImGui::EndGroup();
  ImGui::SetCursorScreenPos(ImVec2(origin.x + col_w + g.region + main_w + g.region, origin.y));
  draw_track(t, scale, info_w, avail.y);
}

// ── typing a mood (2026-12-06) ────────────────────────────────────────────

void App::edit_mood(long track) {
  mood_edit_ = track >= 0 && track < static_cast<long>(cat.tracks.size()) ? track : -1;
  if (mood_edit_ >= 0) month_edit_ = -1;   // one cell typed in at a time
  mood_frames_ = 0;
  mood_bad_ = false;
  mood_buf_[0] = 0;
  if (mood_edit_ >= 0) {   // what it has, selected: typing replaces it
    const Track& tr = cat.tracks[static_cast<size_t>(mood_edit_)];
    const auto p = mood_pending_.find(cat.files[tr.lead].path);
    std::snprintf(mood_buf_, sizeof mood_buf_, "%s", p != mood_pending_.end() ? p->second.c_str() : tr.mood.c_str());
  }
}

void App::draw_mood_cell(const Theme& t, const Theme& rt, size_t i) {
  const Track& tr = cat.tracks[i];
  if (mood_edit_ == static_cast<long>(i)) {
    if (mood_frames_ == 0) ImGui::SetKeyboardFocusHere();
    if (t.mono) ImGui::PushFont(t.mono);
    // no frame padding: the row keeps its height
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x, 0));
    ImGui::PushStyleColor(ImGuiCol_Text, v4(mood_bad_ ? t.hot : t.text));
    ImGui::SetNextItemWidth(-FLT_MIN);
    // i and v only, lowercased as typed
    auto only = [](ImGuiInputTextCallbackData* d) {
      ImWchar& c = d->EventChar;
      if (c == 'I') c = 'i';
      if (c == 'V') c = 'v';
      return c == 'i' || c == 'v' ? 0 : 1;
    };
    const bool enter = ImGui::InputText("##mood", mood_buf_, sizeof mood_buf_,
                                        ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll |
                                            ImGuiInputTextFlags_CallbackCharFilter,
                                        only);
    const bool active = ImGui::IsItemActive();
    if (ImGui::IsItemEdited()) mood_bad_ = false;   // typed again: no longer the refused one
    {
      const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
      mood_cells_[static_cast<long>(i)] = {(a.x + b.x) / 2, (a.y + b.y) / 2};
    }
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip("Its mood, i-v: Enter writes it, and the next track with none opens. Esc, or a click "
                        "elsewhere, closes it.");
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    if (t.mono) ImGui::PopFont();
    ++mood_frames_;
    if (enter) {
      const std::string m = mood_buf_;
      if (m.empty()) edit_mood(-1);
      else if (!is_mood(m)) mood_bad_ = true, mood_frames_ = 0;   // stays open, in focus again
      else commit_mood(i, m);
    } else if (mood_frames_ > 2 && !active) {
      edit_mood(-1);   // a click elsewhere, or Esc
    }
    return;
  }
  const ImVec2 p0 = ImGui::GetCursorScreenPos();
  const ImVec2 p1(p0.x + ImGui::GetContentRegionAvail().x, p0.y + ImGui::GetTextLineHeight());
  mood_cells_[static_cast<long>(i)] = {(p0.x + p1.x) / 2, (p0.y + p1.y) / 2};
  const auto pend = mood_pending_.find(cat.files[tr.lead].path);
  if (pend != mood_pending_.end()) {
    mono(rt, pend->second.c_str(), rt.dim);
  } else {
    mono(rt, tr.mood.c_str(), tr.mood_from == "folder" ? rt.dim : rt.text);
  }
  // hovered even while another cell is typed in: a click there moves to this one
  if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && ImGui::IsMouseHoveringRect(p0, p1)) {
    ImGui::SetTooltip("%s", pend != mood_pending_.end() ? "Being written into its files."
                            : tr.mood_from == "folder"
                                ? "From its mood folder: neither TREKK_MOOD nor the comment holds one. Click to type it."
                                : "Click to type its mood, i-v; Enter writes it.");
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
      // its row chosen here: the field takes the mouse before the row's own
      // click is let go
      selected = static_cast<long>(i);
      edit_mood(static_cast<long>(i));
    }
  }
}

void App::commit_mood(size_t i, const std::string& m) {
  // the next track down the table with no mood, found before this one has its
  long next = -1;
  const auto at = std::find(rows_.begin(), rows_.end(), i);
  if (at != rows_.end())
    for (auto it = at + 1; it != rows_.end() && next < 0; ++it) {
      const Track& o = cat.tracks[*it];
      if (o.mood.empty() && !mood_pending_.count(cat.files[o.lead].path)) next = static_cast<long>(*it);
    }
  const Track& tr = cat.tracks[i];
  if (tr.own_mood != m || mood_pending_.count(cat.files[tr.lead].path))   // already its own: nothing to write
    queue_write(i, "TREKK_MOOD", m);
  const bool was_playing = player.playing();
  edit_mood(next);
  if (next >= 0) {
    selected = next;
    scroll_to_ = next;
    if (was_playing) play_track(next, &rows_);
  }
}

// a value typed for a track, into every copy, queued behind the others
void App::queue_write(size_t i, const std::string& field, const std::string& value) {
  const Track& tr = cat.tracks[i];
  const std::string lead = cat.files[tr.lead].path;
  bool queued = false;
  for (MoodWrite& q : mood_queue_)
    if (q.lead == lead && q.field == field) q.mood = value, queued = true;   // typed again before it was written
  if (!queued) {
    MoodWrite w{lead, value, {}, field};
    for (size_t c : tr.copies) w.rels.push_back(cat.files[c].path);
    mood_queue_.push_back(std::move(w));
  }
  (field == "TREKK_MONTH" ? month_pending_ : mood_pending_)[lead] = value;
}

void App::take_mood(MoodDone d) {
  // the chosen, open and playing tracks, by their lead files: folding again
  // may number the tracks afresh
  auto lead_of = [&](long ti) {
    return ti >= 0 && ti < static_cast<long>(cat.tracks.size()) ? cat.files[cat.tracks[static_cast<size_t>(ti)].lead].path
                                                                 : std::string();
  };
  const std::string sel = lead_of(selected), open = lead_of(mood_edit_), scroll = lead_of(scroll_to_),
                    open_month = lead_of(month_edit_);
  for (FileRec& f : d.files) {
    auto it = std::lower_bound(cat.files.begin(), cat.files.end(), f.path,
                               [](const FileRec& r, const std::string& p) { return r.path < p; });
    if (it == cat.files.end() || it->path != f.path) continue;   // gone meanwhile
    it->size = f.size, it->stamp = f.stamp, it->mtime = f.mtime, it->media = std::move(f.media);
  }
  fold(cat);
  std::string err;
  if (!save(path, cat, err)) error = err;
  loaded();
  selected = sel.empty() ? -1 : track_of(sel);
  mood_edit_ = open.empty() ? -1 : track_of(open);
  month_edit_ = open_month.empty() ? -1 : track_of(open_month);
  scroll_to_ = scroll.empty() ? -1 : track_of(scroll);
  // a newer value typed for it meanwhile stays pending, its write queued
  bool again = false;
  for (const MoodWrite& w : mood_queue_) again = again || (w.lead == d.lead && w.field == d.field);
  if (!again) (d.field == "TREKK_MONTH" ? month_pending_ : mood_pending_).erase(d.lead);
  for (const std::string& p : d.problems) mood_problems_.push_back(p);
}

// ── typing a month (2026-12-12, the user: "type the month like a mood") ──

void App::edit_month(long track) {
  month_edit_ = track >= 0 && track < static_cast<long>(cat.tracks.size()) ? track : -1;
  if (month_edit_ >= 0) mood_edit_ = -1;
  month_frames_ = 0;
  month_bad_ = false;
  month_buf_[0] = 0;
  if (month_edit_ >= 0) {   // what it has, or the month it was found (likely too), selected: Enter takes it
    const size_t i = static_cast<size_t>(month_edit_);
    const Track& tr = cat.tracks[i];
    const auto p = month_pending_.find(cat.files[tr.lead].path);
    const std::string m = p != month_pending_.end() ? p->second : !tr.month.empty() ? tr.month : find_of(i).month;
    std::snprintf(month_buf_, sizeof month_buf_, "%s", m.c_str());
  }
}

void App::draw_month_cell(const Theme& t, const Theme& rt, size_t i) {
  const Track& tr = cat.tracks[i];
  if (month_edit_ == static_cast<long>(i)) {
    if (month_frames_ == 0) ImGui::SetKeyboardFocusHere();
    if (t.mono) ImGui::PushFont(t.mono);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x, 0));
    ImGui::PushStyleColor(ImGuiCol_Text, v4(month_bad_ ? t.hot : t.text));
    ImGui::SetNextItemWidth(-FLT_MIN);
    auto only = [](ImGuiInputTextCallbackData* d) {   // digits and the dash
      const ImWchar c = d->EventChar;
      return (c >= '0' && c <= '9') || c == '-' ? 0 : 1;
    };
    const bool enter = ImGui::InputText("##month", month_buf_, sizeof month_buf_,
                                        ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll |
                                            ImGuiInputTextFlags_CallbackCharFilter,
                                        only);
    const bool active = ImGui::IsItemActive();
    if (ImGui::IsItemEdited()) month_bad_ = false;
    {
      const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
      month_cells_[static_cast<long>(i)] = {(a.x + b.x) / 2, (a.y + b.y) / 2};
    }
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip("The month it was found: 2026-12, 26-12 or 2612. Enter writes it (TREKK_MONTH), and the "
                        "next track with none opens. Esc, or a click elsewhere, closes it.");
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    if (t.mono) ImGui::PopFont();
    ++month_frames_;
    if (enter) {
      const std::string m = typed_month(month_buf_);
      if (!month_buf_[0]) edit_month(-1);
      else if (m.empty()) month_bad_ = true, month_frames_ = 0;   // stays open, in focus again
      else commit_month(i, m);
    } else if (month_frames_ > 2 && !active) {
      edit_month(-1);
    }
    return;
  }
  const ImVec2 p0 = ImGui::GetCursorScreenPos();
  const ImVec2 p1(p0.x + ImGui::GetContentRegionAvail().x, p0.y + ImGui::GetTextLineHeight());
  month_cells_[static_cast<long>(i)] = {(p0.x + p1.x) / 2, (p0.y + p1.y) / 2};
  const bool on = selected == static_cast<long>(i);
  const auto pend = month_pending_.find(cat.files[tr.lead].path);
  const Find& fd = find_of(i);
  std::string tip;
  if (pend != month_pending_.end()) {
    mono(rt, pend->second.c_str(), rt.dim);
    tip = "Being written into its files.";
  } else if (tr.month.empty() && !fd.month.empty()) {
    // not filed: the month it was found, worked out and not written (accent2, DESIGN.md 3)
    mono(rt, (fd.month + (fd.sure == "sure" ? "" : "?")).c_str(), on ? rt.text : rt.accent2);  // blue on orange reads poorly
    tip = find_tip(finds, fd) + "\n\nClick to type the month it was found; Enter writes it.";
  } else {
    mono(rt, tr.month.c_str(), rt.dim);
    tip = tr.month.empty() ? "In no month playlist. Click to type the month it was found (2026-12); Enter writes it."
                           : "Click to type the month it was found; Enter writes it (TREKK_MONTH).";
  }
  if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && ImGui::IsMouseHoveringRect(p0, p1)) {
    ImGui::SetTooltip("%s", tip.c_str());
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
      selected = static_cast<long>(i);
      edit_month(static_cast<long>(i));
    }
  }
}

void App::commit_month(size_t i, const std::string& m) {
  // the next track down the table with no month, nor one found for sure
  long next = -1;
  const auto at = std::find(rows_.begin(), rows_.end(), i);
  if (at != rows_.end())
    for (auto it = at + 1; it != rows_.end() && next < 0; ++it) {
      const Track& o = cat.tracks[*it];
      if (o.month.empty() && find_of(*it).sure != "sure" && !month_pending_.count(cat.files[o.lead].path))
        next = static_cast<long>(*it);
    }
  const Track& tr = cat.tracks[i];
  const std::string lead = cat.files[tr.lead].path;
  if (own_field(cat.tags(tr), "TREKK_MONTH") != m || month_pending_.count(lead)) queue_write(i, "TREKK_MONTH", m);
  const bool was_playing = player.playing();
  edit_month(next);
  if (next >= 0) {
    selected = next;
    scroll_to_ = next;
    if (was_playing) play_track(next, &rows_);
  }
}

// ── filing the inbox (2026-12-12, intake.hpp) ────────────────────────────

void App::file_inbox() {
  if (filing() || scanning() || tidying() || writing_moods() || !intake_.ready || cat.root.empty()) return;
  stop_measuring();   // tactus off the files: Windows will not move a file it has open
  file_result_.clear();
  file_problems_.clear();
  file_done_ = std::make_shared<std::atomic<size_t>>(0);
  file_job_ = std::async(std::launch::async, [root = cat.root, plan = intake_, done = file_done_] {
    return file_intake(root, plan, [&](size_t k, size_t) { *done = k; });
  });
}

void App::take_filed(std::vector<IntakeDone> done) {
  // the play list follows the files moved, then the library is read again
  // (its names then tidied, as after every read)
  std::map<std::string, std::string> moved;
  size_t n = 0;
  for (const IntakeDone& d : done) {
    if (d.moved) moved[d.from] = d.to, ++n;
    if (!d.problem.empty()) file_problems_.push_back(d.from + ": " + d.problem);
  }
  auto through = [&](const std::string& p) {
    const auto it = moved.find(p);
    return it == moved.end() ? p : it->second;
  };
  for (std::string& q : queue_) q = through(q);
  // a mood or month typed meanwhile is written at the file's new place
  for (MoodWrite& w : mood_queue_) {
    w.lead = through(w.lead);
    for (std::string& r : w.rels) r = through(r);
  }
  for (auto* pending : {&mood_pending_, &month_pending_}) {
    std::map<std::string, std::string> to;
    for (const auto& [lead, v] : *pending) to[through(lead)] = v;
    pending->swap(to);
  }
  file_result_ = "filed " + std::to_string(n);
  if (writing_moods()) rescan_wanted_ = true;
  else rescan(cat.root);
}

void App::draw_file_inbox(const Theme& t, float scale) {
  const Grid g = grid(scale);
  char b[64];
  if (filing()) {
    std::snprintf(b, sizeof b, "filing %zu of %zu", file_done_->load(), intake_.ready);
    mono(t, b, t.text);
  } else {
    const bool can = intake_.ready > 0 && !scanning() && !tidying() && !writing_moods();
    std::snprintf(b, sizeof b, "file %zu", intake_.ready);
    if (kit::action(t, b, can, 0, true) && can) file_inbox();
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip("%s", !intake_.ready ? "Nothing ready: a track needs a month (found, or typed) to be filed."
                              : !can ? "Waiting for the reading or writing under way."
                                     : "Files the ready tracks into the store. Each one's month, shelf A, and a label "
                                       "only where labels.py is sure of it, are written into it (TRACK, writes), "
                                       "then it moves to its place (TRACK, to). Then the library is read again, "
                                       "which tidies their names. Nothing is deleted.");
  }
  if (!file_result_.empty()) {
    ImGui::SameLine(0, g.gap * 2);
    mono(t, file_result_.c_str(), file_problems_.empty() ? t.dim : t.hot);
    if (!file_problems_.empty() && ImGui::IsItemHovered()) {
      std::string all;
      for (size_t i = 0; i < file_problems_.size() && i < 30; ++i) all += file_problems_[i] + "\n";
      ImGui::SetTooltip("%s", all.c_str());
    }
  }
  if (!intake_.zips.empty()) {
    ImGui::Dummy(ImVec2(0, g.u));
    std::snprintf(b, sizeof b, "%zu to unzip", intake_.zips.size());
    ImGui::TextColored(v4(t.hot), "%s", b);
    if (ImGui::IsItemHovered()) {
      std::string all = "Zip files in _inbox/: unpack each where it is, then rescan.\n";
      for (const std::string& z : intake_.zips) all += "\n" + z;
      ImGui::SetTooltip("%s", all.c_str());
    }
  }
  ImGui::Dummy(ImVec2(0, g.u));
}

// ── tidying names (2026-12-06, names.hpp) ───────────────────────────────

void App::tidy(const std::vector<size_t>& findings) { tidy_tracks(findings, false); }

void App::tidy_all() {
  std::vector<size_t> all;
  for (size_t i = 0; i < report.findings.size(); ++i)
    if (report.findings[i].kind == "names") all.push_back(i);
  if (!all.empty()) tidy_tracks(all, true);
}

void App::tidy_tracks(const std::vector<size_t>& findings, bool automatic) {
  if (tidying() || scanning() || writing_moods() || filing() || cat.root.empty()) return;
  namespace fs = std::filesystem;
  auto jobs = std::make_shared<std::vector<TidyJob>>();
  const std::string playing_path = player.path();
  auto run = std::make_shared<TidyRun>();
  run->automatic = automatic;
  for (size_t fi : findings) {
    if (fi >= report.findings.size()) continue;
    const Finding& f = report.findings[fi];
    if (f.kind != "names" || f.track < 0) continue;
    const size_t track = static_cast<size_t>(f.track);
    for (TidyJob& j : tidy_jobs(cat, track, label_for_names(cat.tags(cat.tracks[track]), &labels))) {
      const fs::path full = fs::u8path(cat.root) / fs::u8path(j.rel);
      if (!playing_path.empty() && full == fs::u8path(playing_path))
        run->problems.push_back(j.rel + ": in the player, so left -- the next read tidies it");
      else
        jobs->push_back(std::move(j));
    }
  }
  if (jobs->empty() && automatic) return;   // nothing a read need say
  // tactus off the files while they are written and renamed (Windows will
  // not rename a file it has open); on again once they are
  stop_measuring();
  run->total = jobs->size();
  tidy_run_ = run;
  tidy_result_.clear();
  tidy_problems_.clear();
  tidy_job_ = std::async(std::launch::async, [root = cat.root, log = tidy_log_path(path), when = now_stamp(), jobs, run] {
    for (const TidyJob& j : *jobs) {
      std::string to, err, note;
      if (!apply_tidy(root, j.rel, j.old_title, j.tidy, to, err, note)) {
        run->problems.push_back(j.rel + ": " + err);
      } else {
        ++run->written;
        if (to != j.rel) ++run->renamed;
        if (!note.empty()) run->problems.push_back(j.rel + ": " + note);
        if (!append_tidy_log(log, {tidy_entry(j, to, when)}, err)) run->problems.push_back(j.rel + ": " + err);
        TidyRun::Done d{j.rel, to, {}, false};
        d.file.path = to;
        d.read = reread(root, d.file);
        run->files.push_back(std::move(d));
      }
      ++run->done;
    }
  });
}

void App::undo(const std::vector<size_t>& findings) {
  if (tidying() || scanning() || writing_moods() || cat.root.empty()) return;
  namespace fs = std::filesystem;
  // each track's standing tidy: its copies' lines
  std::set<std::string> paths;
  for (size_t fi : findings) {
    if (fi >= report.findings.size()) continue;
    const Finding& f = report.findings[fi];
    if (f.kind != "tidied" || f.track < 0) continue;
    for (size_t c : cat.tracks[static_cast<size_t>(f.track)].copies) paths.insert(cat.files[c].path);
  }
  auto lines = std::make_shared<std::vector<TidyEntry>>();
  auto run = std::make_shared<TidyRun>();
  run->undo = true;
  const std::string playing_path = player.path();
  for (const TidyEntry& e : standing(tidy_log_)) {
    if (!paths.count(e.to)) continue;
    if (!playing_path.empty() && fs::u8path(cat.root) / fs::u8path(e.to) == fs::u8path(playing_path))
      run->problems.push_back(e.to + ": in the player, so left -- undo it once another track plays");
    else
      lines->push_back(e);
  }
  stop_measuring();   // as for a tidy
  run->total = lines->size();
  tidy_run_ = run;
  tidy_result_.clear();
  tidy_problems_.clear();
  tidy_job_ = std::async(std::launch::async, [root = cat.root, log = tidy_log_path(path), when = now_stamp(), lines, run] {
    for (const TidyEntry& e : *lines) {
      TidyEntry back;
      std::string err, note;
      if (!undo_tidy(root, e, when, back, err, note)) {
        run->problems.push_back(e.to + ": " + err);
      } else {
        ++run->written;
        if (back.to != e.to) ++run->renamed;
        if (!note.empty()) run->problems.push_back(e.to + ": " + note);
        if (!append_tidy_log(log, {back}, err)) run->problems.push_back(e.to + ": " + err);
        TidyRun::Done d{e.to, back.to, {}, false};
        d.file.path = back.to;
        d.read = reread(root, d.file);
        run->files.push_back(std::move(d));
      }
      ++run->done;
    }
  });
}

void App::take_tidy() {
  std::shared_ptr<TidyRun> run = std::move(tidy_run_);
  // the files renamed: the chosen, open and scrolled-to tracks, the play
  // list and the moods waiting to be written, all by file, follow them
  std::map<std::string, std::string> moved;
  for (const TidyRun::Done& d : run->files)
    if (d.to != d.from) moved[d.from] = d.to;
  auto through = [&](const std::string& p) {
    const auto it = moved.find(p);
    return it == moved.end() ? p : it->second;
  };
  auto lead_of = [&](long ti) {
    return ti >= 0 && ti < static_cast<long>(cat.tracks.size()) ? cat.files[cat.tracks[static_cast<size_t>(ti)].lead].path
                                                                 : std::string();
  };
  const std::string sel = through(lead_of(selected)), open = through(lead_of(mood_edit_)),
                    scroll = through(lead_of(scroll_to_)), open_month = through(lead_of(month_edit_));
  for (std::string& q : queue_) q = through(q);
  for (MoodWrite& w : mood_queue_) {
    w.lead = through(w.lead);
    for (std::string& r : w.rels) r = through(r);
  }
  std::map<std::string, std::string> pending, pending_months;
  for (const auto& [lead, m] : mood_pending_) pending[through(lead)] = m;
  mood_pending_.swap(pending);
  for (const auto& [lead, m] : month_pending_) pending_months[through(lead)] = m;
  month_pending_.swap(pending_months);
  // each file written, at its new name, as read again (one not read keeps
  // its old size and time, so the next rescan reads it)
  for (TidyRun::Done& d : run->files) {
    const auto it = std::lower_bound(cat.files.begin(), cat.files.end(), d.from,
                                     [](const FileRec& r, const std::string& p) { return r.path < p; });
    if (it == cat.files.end() || it->path != d.from) continue;
    it->path = d.to;
    if (d.read) it->size = d.file.size, it->stamp = d.file.stamp, it->mtime = d.file.mtime, it->media = std::move(d.file.media);
  }
  std::sort(cat.files.begin(), cat.files.end(), [](const FileRec& a, const FileRec& b) { return a.path < b.path; });
  fold(cat);
  std::string err;
  if (!save(path, cat, err)) error = err;
  tidy_log_ = read_tidy_log(tidy_log_path(path));
  loaded();
  selected = sel.empty() ? -1 : track_of(sel);
  mood_edit_ = open.empty() ? -1 : track_of(open);
  month_edit_ = open_month.empty() ? -1 : track_of(open_month);
  scroll_to_ = scroll.empty() ? -1 : track_of(scroll);
  tidy_result_ = (run->undo ? "put back " : "tidied ") + std::to_string(run->written);
  tidy_problems_ = run->problems;
  if (run->automatic) tidy_said_ = run->written ? "tidied " + std::to_string(run->written) : "";
  measure();   // the tempos still to count, at the files' new names
}

void App::stop_measuring() {
  if (!measuring()) return;
  measure_->stop = true;   // a track half counted is dropped, not marked
  tempo_job_.wait();
  take_tempos(true);       // what was counted, saved
  tempo_job_.get();
  measure_.reset();
}

void App::draw_tidy(const Theme& t, float scale) {
  const Grid g = grid(scale);
  char b[96];
  ImGui::SameLine(0, g.gap * 3);
  if (tidying()) {
    std::snprintf(b, sizeof b, "%zu of %zu", tidy_run_->done.load(), tidy_run_->total);
    mono(t, b, t.dim);
    return;
  }
  const bool can = !rows_.empty() && !scanning();
  std::snprintf(b, sizeof b, "tidy %zu", rows_.size());
  if (kit::action(t, b, false, 0, true) && can) tidy(rows_);
  if (ImGui::IsItemHovered())
    ImGui::SetTooltip("%s", !can ? (scanning() ? "Wait for the rescan." : "Nothing to tidy.")
                                 : "crate tidies names itself each time it reads the library; these were left (in "
                                   "the player then, or a file that could not be written). tidy writes the rows "
                                   "shown now: the title and artist into every copy, each file renamed to match. "
                                   "Each is logged, and names tidied can undo it.");
  draw_tidy_result(t, scale);
}

void App::draw_undo(const Theme& t, float scale) {
  const Grid g = grid(scale);
  char b[96];
  ImGui::SameLine(0, g.gap * 3);
  if (tidying()) {
    std::snprintf(b, sizeof b, "%zu of %zu", tidy_run_->done.load(), tidy_run_->total);
    mono(t, b, t.dim);
    return;
  }
  const bool can = !rows_.empty() && !scanning() && !writing_moods();
  std::snprintf(b, sizeof b, "undo %zu", rows_.size());
  if (kit::action(t, b, false, 0, true) && can) ImGui::OpenPopup("undo names");
  if (ImGui::IsItemHovered())
    ImGui::SetTooltip("%s", !can ? "Nothing to undo now."
                                 : "Put the rows shown back as they were -- title, artist and file name -- in every "
                                   "copy. They are kept as they are from then on: crate will not tidy them again. "
                                   "Type in filter to undo one.");
  draw_tidy_result(t, scale);
  // are you sure: crate will not tidy them again
  if (ImGui::BeginPopupModal("undo names", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::Text("Put back the names of %zu tracks?", rows_.size());
    ImGui::TextColored(v4(t.dim), "Their title, artist and file name go back to what they were.");
    ImGui::TextColored(v4(t.dim), "crate will not tidy them again.");
    ImGui::Dummy(ImVec2(0, g.u));
    if (kit::action(t, "undo", true, 0, true)) {
      undo(rows_);
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine(0, g.gap * 2);
    if (kit::action(t, "cancel", false, 0, true)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }
}

// the last tidy's or undo's outcome, beside either heading's action
void App::draw_tidy_result(const Theme& t, float scale) {
  const Grid g = grid(scale);
  char b[96];
  if (tidy_result_.empty()) return;
  ImGui::SameLine(0, g.gap * 2);
  mono(t, tidy_result_.c_str(), t.dim);
  if (tidy_problems_.empty()) return;
  ImGui::SameLine(0, g.gap);
  std::snprintf(b, sizeof b, "%zu to look at", tidy_problems_.size());
  mono(t, b, t.hot);
  if (ImGui::IsItemHovered()) {
    std::string all;
    for (size_t i = 0; i < tidy_problems_.size() && i < 30; ++i) all += tidy_problems_[i] + "\n";
    ImGui::SetTooltip("%s", all.c_str());
  }
}

void App::draw_track(const Theme& t, float scale, float w, float h) {
  const Grid g = grid(scale);
  // a column of its own (2026-12-06, the user: "the details panel is too big and track browser too
  // small"): every fact a row, its label beside it, a long value wrapped; it scrolls if it must
  ImGui::PushStyleColor(ImGuiCol_ChildBg, v4(t.panel));
  ImGui::BeginChild("track", ImVec2(w, h), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
  kit::heading(t, "TRACK",
               "The chosen track. Its tags are its richest copy's (the first listed); the mood is its TREKK_MOOD, "
               "else the comment's (a filed copy's first), else its mood folder's. Its audio is the identity: a hash "
               "of the sound as stored, which retagging never changes.");
  if (selected >= 0 && selected < static_cast<long>(cat.tracks.size())) {
    const Track& tr = cat.tracks[static_cast<size_t>(selected)];
    const Tags& tg = cat.tags(tr);
    const Media& m = cat.media(tr);
    const float x0 = ImGui::GetCursorPosX(), lab = ImGui::CalcTextSize("comment").x + 3 * g.u;
    const float right = ImGui::GetContentRegionMax().x;
    auto row = [&](const char* name, const std::string& value, bool is_mono = false, ImU32 ink = 0) {
      ImGui::TextColored(v4(t.dim), "%s", name);
      ImGui::SameLine(x0 + lab);
      ImGui::PushTextWrapPos(right);
      if (is_mono) mono(t, value.empty() ? "-" : value.c_str(), ink ? ink : t.text);
      else ImGui::TextColored(v4(ink ? ink : t.text), "%s", value.empty() ? "-" : value.c_str());
      ImGui::PopTextWrapPos();
    };
    auto gap = [&] { ImGui::Dummy(ImVec2(0, g.u)); };
    ImGui::Dummy(ImVec2(0, g.u));

    // what it is
    std::string artists;
    for (const std::string& a : tr.artists) artists += (artists.empty() ? "" : "  /  ") + a;
    row("title", tg.title);
    row("artist", tr.artists.size() > 1 ? artists : tg.artist);
    row("album", tg.album);
    {
      const LabelFound* lf = nullptr;
      const std::string label = label_of(static_cast<size_t>(selected), &lf);
      const char* how = !lf                  ? ""
                        : lf->self             ? (lf->sure == "sure" ? "   self-release" : "   self-release?")
                        : lf->sure == "likely" ? "   likely"
                                               : "";
      row("label", label + how, false, lf ? t.dim : 0);
      if (lf && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", label_tip(*lf).c_str());
    }
    // what is worth a look about it, near the top: in a short window the
    // column's foot is scrolled to, and this is what CHECKS is for
    for (const Finding& f : report.findings)
      if (f.track == selected) {
        const std::string line = f.what.substr(0, f.what.find('\n'));
        std::string name = f.kind;
        for (size_t k = 0; k < kKindCount; ++k)
          if (f.kind == kKinds[k].id) name = kKinds[k].name;
        const size_t colon = line.find(": "), arrow = line.find("  <-  ");
        if (f.kind == "names" && arrow != std::string::npos) row("check", "tidy to " + line.substr(0, arrow), false, t.hot);
        else if (f.kind == "tidied" && arrow != std::string::npos)
          row("tidied", "from " + line.substr(arrow + 6), false, t.dim);
        else row("check", name + (colon == std::string::npos ? "" : ": " + line.substr(colon + 2)), false, t.hot);
      }
    gap();
    // where it is filed
    std::string mood = tr.mood.empty() ? "-" : tr.mood + "  (" + tr.mood_from + ")";
    if (!tr.mood_maybe.empty()) mood += "  maybe " + tr.mood_maybe;
    row("mood", mood, true);
    std::string months;
    for (const std::string& mo : tr.months) months += (months.empty() ? "" : "  ") + mo;
    row("month", months, true);
    if (const Find& fd = find_of(static_cast<size_t>(selected)); !fd.month.empty()) {
      const std::string how = fd.how == "track"     ? "the track"
                              : fd.how == "version" ? "another version"
                              : fd.how == "release" ? "its release"
                              : fd.how == "sibling" ? "a track on its release"
                                                    : "the title alone -- likely";
      row("found", fd.month + "   " + how, false, t.accent2);
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", find_tip(finds, fd).c_str());
    }
    row("shelf", tr.shelf);
    // a new track in the inbox: where it goes, and what is written; or what it waits on
    if (const IntakeItem* it = intake_.of(static_cast<size_t>(selected))) {
      gap();
      row("inbox", it->status, false, it->status == "ready" ? t.text : t.hot);
      if (!it->to.empty()) row("to", it->to, false, t.accent2);
      std::string w;
      for (const auto& [k, v] : it->fields) w += (w.empty() ? "" : "  ") + (k == "label" ? "label " + v : k.substr(6) + " " + v);
      if (it->status == "ready" && !w.empty()) row("writes", w, false, t.accent2);
      if (!it->why.empty()) row("waits", it->why, false, t.dim);
      if (!it->label_note.empty()) row("", "label: " + it->label_note, false, t.dim);
      for (const std::string& o : it->others) row("", "and " + o + ", left", false, t.dim);
    }
    gap();
    // for mixing
    row("bpm", tg.bpm, true);
    std::string tempo = tr.tempo.by == 0  ? (have_tempo() ? "not measured yet" : "-")
                        : tr.tempo.bpm <= 0 ? "no steady beat"
                                            : "";
    if (tempo.empty()) {
      char tb[64];
      std::snprintf(tb, sizeof tb, "%.2f  steady %.0f%%", tr.tempo.bpm, tr.tempo.steady * 100);
      tempo = tb;
    }
    row("tempo", tempo, true, tr.tempo.bpm > 0 && tr.tempo.steady >= kSteadyEnough ? t.text : t.dim);
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip("The tempo tactus counts through the whole track: the median of the beat it held, and how "
                        "much of the track it held steady (at least 8 beats in a row). Under half: not trusted, and "
                        "not set against the BPM tag.");
    row("key", tg.key, true);
    row("length", mmss(m.seconds), true);
    gap();
    row("genre", tg.genre);
    row("date", tg.date);
    row("comment", tr.comment);
    gap();
    // the file
    char b[128];   // two lines: one would break mid-value in a narrow column
    std::snprintf(b, sizeof b, "%s  %d kbps", m.format.c_str(), m.kbps);
    row("sound", b, true);
    std::snprintf(b, sizeof b, "%d Hz  %d ch", m.rate, m.channels);
    row("", b, true);
    row("audio", m.audio.substr(0, 16), true, t.dim);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", m.audio.c_str());
    std::vector<size_t> copies = {tr.lead};  // the lead first: the tags are its
    for (size_t c : tr.copies)
      if (c != tr.lead) copies.push_back(c);
    for (size_t k = 0; k < copies.size() && k < 3; ++k) {
      const FileRec& f = cat.files[copies[k]];
      row(k == 0 ? (copies.size() > 1 ? "copies" : "file") : "", f.path, false, f.folder.mood.empty() ? t.text : t.dim);
      if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s\n%s%s", f.path.c_str(), f.media.audio.c_str(),
                          f.folder.mood.empty() ? "" : "\nin a mood folder: the stick's browsing copy");
    }
    if (tr.copies.size() > 3) row("", "and " + std::to_string(tr.copies.size() - 3) + " more", false, t.dim);
  }
  ImGui::EndChild();
  ImGui::PopStyleColor();
}

// ── STICK ────────────────────────────────────────────────────────────────

namespace {

std::string human(long long b) {
  if (b < 0) return "?";
  char s[32];
  if (b >= (1LL << 30)) std::snprintf(s, sizeof s, "%.1f GB", static_cast<double>(b) / (1LL << 30));
  else std::snprintf(s, sizeof s, "%.0f MB", static_cast<double>(b) / (1LL << 20));
  return s;
}

double seconds_now() {
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

const char* const kSyncTips[] = {
    "ADD: write what is new or changed, and take nothing off. Quick, before a gig. A track whose mood "
    "changed is then on the stick twice -- its old copy listed as stale until a match.",
    "MATCH: make the stick exactly the profile. Writes what is new or changed, and takes off what crate "
    "wrote that the profile no longer holds: a track moved to another mood, or left out. Only files crate "
    "wrote are ever taken off.",
    "FRESH: take off everything crate wrote, then write it all again. Slow: for a stick you no longer "
    "trust. Files crate did not write are left."};

const char* kind_tip(StickItem::Kind k) {
  switch (k) {
    case StickItem::Add: return "Not on the stick yet: written.";
    case StickItem::Update: return "On the stick, but not as the library has it now (or fresh): written again.";
    case StickItem::Remove: return "Written by crate, but no longer in the profile there: taken off.";
    case StickItem::Keep: return "On the stick as the library has it: left.";
    case StickItem::Stale: return "Written by crate, no longer in the profile there, and left (add takes nothing off): a match takes it off.";
    case StickItem::Blocked: return "A file crate did not write sits where this track goes: it is never replaced, so the track is not written. Move the file off the stick, or rename it.";
    case StickItem::Left: return "In the profile but not placed: a track needs a shelf and a month (TREKK_SHELF, TREKK_MONTH) -- a download still in _inbox, say.";
  }
  return "";
}

std::string profile_sig(const Profile& p) {
  std::string s = p.folders + "|" + p.name_as + "|" + p.no_mood + "|" + std::to_string(p.last);
  for (const auto* v : {&p.months, &p.shelves, &p.moods}) {
    s += "|";
    for (const std::string& x : *v) s += x + ",";
  }
  return s;
}

}  // namespace

void App::stick_to(const std::string& p) { std::snprintf(stick_path, sizeof stick_path, "%s", p.c_str()); }

void App::find_sticks() {
  const std::string keep =
      profile_i >= 0 && profile_i < static_cast<int>(profiles.size()) ? profiles[static_cast<size_t>(profile_i)].name : "";
  profile_errors.clear();
  profiles = find_profiles(path, trekk::exe_path().u8string(), profile_errors, cat.root);
  profile_i = 0;
  for (size_t i = 0; i < profiles.size(); ++i)
    if (profiles[i].name == keep) profile_i = static_cast<int>(i);
  drives_ = removable_drives();
  drives_at_ = seconds_now();
  ++builds_;  // looked at again: planned again
}

std::string App::plan_key() const {
  if (profile_i < 0 || profile_i >= static_cast<int>(profiles.size())) return "";
  const Profile& p = profiles[static_cast<size_t>(profile_i)];
  // not the catalogue's version: measured tempos reload it, and change nothing on a stick
  return p.name + "|" + p.file + "|" + profile_sig(p) + "|" + std::to_string(sync_i) + "|" + stick_path + "|" +
         cat.root + "|" + cat.scanned + "|" + std::to_string(cat.files.size()) + "|" + std::to_string(builds_);
}

void App::draw_stick(const Theme& t, float scale) {
  const Grid g = grid(scale);
  const ImGuiStyle& st = ImGui::GetStyle();
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  const ImVec2 avail = ImGui::GetContentRegionAvail();
  const float col_w = 60 * g.u;
  const float build_h = ImGui::GetTextLineHeightWithSpacing() * 3 + st.WindowPadding.y * 2;
  const float main_w = avail.x - col_w - g.region;
  using K = StickItem;

  // the drives, looked at every two seconds: one put in or pulled out is planned again
  if (seconds_now() - drives_at_ > 2.0 && !build_job_.valid()) {
    std::vector<Drive> d = removable_drives();
    bool changed = d.size() != drives_.size();
    for (size_t i = 0; !changed && i < d.size(); ++i) changed = d[i].path != drives_[i].path;
    drives_ = std::move(d);
    drives_at_ = seconds_now();
    if (changed) ++builds_;
  }
  // a plan for what is chosen now, in the background, unless the stick is being written
  const std::string key = plan_key();
  if (!key.empty() && key != plan_key_ && !plan_job_.valid() && !build_job_.valid()) {
    plan_job_key_ = key;
    plan_job_cat_ = std::make_shared<const Catalogue>(cat);
    const Sync sy = sync_i == 0 ? Sync::Add : sync_i == 1 ? Sync::Match : Sync::Fresh;
    plan_job_ = std::async(std::launch::async, [c = plan_job_cat_, pr = profiles[static_cast<size_t>(profile_i)],
                                                 to = std::string(stick_path), sy] { return plan_stick(*c, pr, to, sy); });
  }

  section(t, "sticks", ImVec2(col_w, avail.y), [&] {
    kit::heading(t, "PROFILE",
                 "What goes on the stick, and how it is laid out. A profile is NAME.toml in the repo's "
                 "tracks_data/sticks/ (or a sticks/ folder beside the catalogue); everything is built in. The "
                 "count: the tracks it takes. Hover one for what it is.");
    ImGui::Dummy(ImVec2(0, g.u));
    std::vector<std::pair<std::string, size_t>> items;
    std::vector<std::string> tips;
    for (const Profile& pr : profiles) {
      items.emplace_back(pr.name, profile_count(cat, pr));
      tips.push_back((pr.about.empty() ? std::string() : pr.about + "\n") + pr.folders + "/" + pr.name_as + "\n" +
                     (pr.file.empty() ? "Built in." : pr.file));
    }
    int clicked;
    ImGui::PushID("profiles");  // two lists in one section: their rows' ids apart
    draw_list(t, scale, items, profiles.empty() ? "" : profiles[static_cast<size_t>(profile_i)].name, tips, clicked);
    ImGui::PopID();
    if (clicked >= 0) profile_i = clicked;
    if (!profile_errors.empty()) {
      ImGui::TextColored(v4(t.hot), "%zu not read", profile_errors.size());
      if (ImGui::IsItemHovered()) {
        std::string all;
        for (const std::string& e : profile_errors) all += e + "\n";
        ImGui::SetTooltip("%s", all.c_str());
      }
    }
    ImGui::Dummy(ImVec2(0, g.region));
    kit::heading(t, "SYNC", "How the stick is brought to the profile: hover each.");
    ImGui::Dummy(ImVec2(0, g.u));
    const int hit = kit::choice(t, "sync", {"add", "match", "fresh"}, sync_i, {kSyncTips[0], kSyncTips[1], kSyncTips[2]});
    if (hit >= 0) sync_i = hit;
    ImGui::Dummy(ImVec2(0, g.region));
    kit::heading(t, "STICK",
                 "Where the profile is built: a removable drive, or any folder typed below. CDJs read FAT32 (and, "
                 "by model, exFAT or HFS+), never NTFS: an NTFS drive is marked. The figure is the room free.");
    ImGui::Dummy(ImVec2(0, g.u));
    std::vector<std::pair<std::string, size_t>> ds;
    std::vector<std::string> room, dtips;
    std::vector<bool> bad;
    std::string chosen;
    auto same_place = [](std::string a, std::string b) {  // "E:" and "E:\", "/Volumes/X/" and "/Volumes/X"
      while (a.size() > 1 && (a.back() == '/' || a.back() == '\\')) a.pop_back();
      while (b.size() > 1 && (b.back() == '/' || b.back() == '\\')) b.pop_back();
      return a == b;
    };
    for (const Drive& d : drives_) {
      // a Mac's volume is named by its folder; a Windows drive by letter and label
      const bool named_by_folder = d.path.size() > d.label.size() &&
                                   d.path.compare(d.path.size() - d.label.size(), d.label.size(), d.label) == 0;
      ds.emplace_back(d.label.empty() ? d.path : named_by_folder ? d.label : d.path + "  " + d.label, 1);
      if (same_place(d.path, stick_path)) chosen = ds.back().first;
      room.push_back(human(d.room));
      bad.push_back(d.format == "NTFS");
      dtips.push_back(d.path + (d.label.empty() ? "" : "  " + d.label) + "\n" + d.format + ", " + human(d.room) +
                      " free of " + human(d.size) + (d.format == "NTFS" ? "\nNTFS: a CDJ cannot read it." : ""));
    }
    ImGui::PushID("drives");
    draw_list(t, scale, ds, chosen, dtips, clicked, &room, &bad);
    ImGui::PopID();
    if (clicked >= 0) stick_to(drives_[static_cast<size_t>(clicked)].path);
    if (drives_.empty()) ImGui::TextColored(v4(t.dim), "no stick in");
    ImGui::Dummy(ImVec2(0, g.u));
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (t.mono) ImGui::PushFont(t.mono);
    ImGui::InputTextWithHint("##stick", "a folder", stick_path, sizeof stick_path);
    if (t.mono) ImGui::PopFont();
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip("The drive or folder the stick is built onto. Never inside the library: crate refuses.");
  });

  ImGui::SetCursorScreenPos(ImVec2(origin.x + col_w + g.region, origin.y));
  ImGui::BeginGroup();
  section(t, "plan", ImVec2(main_w, avail.y - build_h - g.region), [&] {
    const float head_y = ImGui::GetCursorPosY();
    kit::heading(t, "PLAN",
                 "What a build would do: the profile against what is on the stick and crate's list there "
                 "(crate-stick.json). Made again whenever the profile, the way to sync, the stick or the library "
                 "changes. Nothing is written until build.");
    const bool current = plan_key_ == key;
    for (K::Kind k : {K::Add, K::Update, K::Remove, K::Keep, K::Stale, K::Blocked, K::Left}) {
      const size_t n = current ? plan_.count(k) : 0;
      if (n == 0 && k != K::Add) continue;
      ImGui::SameLine(0, g.gap * 3);
      ImGui::TextColored(v4(t.dim), "%s", kind_name(k));
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", kind_tip(k));
      ImGui::SameLine(0, g.gap);
      mono(t, std::to_string(n).c_str(), k == K::Blocked ? t.hot : t.text);
    }
    if (!current) {
      ImGui::SameLine(0, g.gap * 3);
      mono(t, "reading the stick", t.dim);
    }
    const float fw = 3 * g.knob;
    const float keep_y = ImGui::GetCursorPosY();
    const float sw = ImGui::CalcTextSize("kept").x + ImGui::GetFrameHeight() + 4 * g.u;
    ImGui::SetCursorPos(ImVec2(ImGui::GetWindowContentRegionMax().x - fw - g.gap - sw, head_y));
    if (kit::switch_box(t, "kept", show_kept)) show_kept = !show_kept;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("The files left as they are, in the table too.");
    ImGui::SetCursorPos(ImVec2(ImGui::GetWindowContentRegionMax().x - fw, head_y));
    ImGui::SetNextItemWidth(fw);
    if (t.mono) ImGui::PushFont(t.mono);
    ImGui::InputTextWithHint("##sfilter", "filter", filter, sizeof filter);
    if (t.mono) ImGui::PopFont();
    ImGui::SetCursorPosY(std::max(keep_y, ImGui::GetCursorPosY()));
    ImGui::Dummy(ImVec2(0, g.u));
    if (!current) return;
    const std::string needle = norm(filter);
    std::vector<size_t> rows;
    for (size_t i = 0; i < plan_.items.size(); ++i) {
      const StickItem& it = plan_.items[i];
      if (it.kind == K::Keep && !show_kept) continue;
      std::string what = it.path;
      if (it.track >= 0 && plan_cat_) {
        const Tags& tg = plan_cat_->tags(plan_cat_->tracks[static_cast<size_t>(it.track)]);
        what += " " + tg.artist + " " + tg.title;
      }
      if (!needle.empty() && norm(what + " " + it.why + " " + kind_name(it.kind)).find(needle) == std::string::npos)
        continue;
      rows.push_back(i);
    }
    const ImGuiTableFlags tf = ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp;
    if (ImGui::BeginTable("plan", 3, tf, ImGui::GetContentRegionAvail())) {
      ImGui::TableSetupScrollFreeze(0, 1);
      ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthStretch, 1.0f);
      ImGui::TableSetupColumn("on the stick", ImGuiTableColumnFlags_WidthStretch, 7.0f);
      ImGui::TableSetupColumn("why", ImGuiTableColumnFlags_WidthStretch, 3.0f);
      ImGui::TableHeadersRow();
      ImGuiListClipper clip;
      clip.Begin(static_cast<int>(rows.size()));
      while (clip.Step())
        for (int r = clip.DisplayStart; r < clip.DisplayEnd; ++r) {
          const StickItem& it = plan_.items[rows[static_cast<size_t>(r)]];
          const ImU32 ink = it.kind == K::Blocked ? t.hot
                            : it.kind == K::Keep || it.kind == K::Stale || it.kind == K::Left ? t.dim
                                                                                                : t.text;
          ImGui::TableNextRow();
          ImGui::TableSetColumnIndex(0);
          ImGui::TextColored(v4(ink), "%s", kind_name(it.kind));
          ImGui::TableSetColumnIndex(1);
          std::string where = it.path;
          if (where.empty() && it.track >= 0 && plan_cat_) {  // not placed: the track itself
            const Tags& tg = plan_cat_->tags(plan_cat_->tracks[static_cast<size_t>(it.track)]);
            where = tg.artist + " - " + tg.title;
          }
          ImGui::TextColored(v4(ink), "%s", where.c_str());
          ImGui::TableSetColumnIndex(2);
          ImGui::TextColored(v4(t.dim), "%s", it.why.c_str());
        }
      ImGui::EndTable();
    }
  });
  ImGui::Dummy(ImVec2(0, g.region - 2 * st.ItemSpacing.y));
  draw_build(t, scale, build_h);
  ImGui::EndGroup();
}

void App::draw_build(const Theme& t, float scale, float h) {
  const Grid g = grid(scale);
  section(t, "build", ImVec2(ImGui::GetContentRegionAvail().x, h), [&] {
    kit::heading(t, "BUILD",
                 "Writes the plan onto the stick. First it takes off what the plan says (only files crate wrote), "
                 "then copies each track's file from the library -- written beside its place and renamed in, so "
                 "a pulled stick never holds half a file -- keeping crate-stick.json up to date as it goes. The "
                 "library is only read. Eject the stick before pulling it out.");
    char b[160];
    if (build_job_.valid()) {
      ImGui::SameLine(0, g.gap * 3);
      std::snprintf(b, sizeof b, "%zu of %zu   %s of %s", build_pr_->done.load(), build_pr_->total.load(),
                    human(build_pr_->bytes.load()).c_str(), human(build_pr_->total_bytes.load()).c_str());
      mono(t, b, t.text);
      ImGui::SameLine(0, g.gap * 3);
      if (kit::action(t, "stop", false, 0, true)) build_pr_->stop = true;
      if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Stops after the file being written: the stick keeps every finished file, and the next "
                          "plan shows what is still to do.");
      return;
    }
    const bool current = plan_key_ == plan_key();
    const bool can = current && plan_.error.empty() && plan_.work();
    ImGui::SameLine(0, g.gap * 3);
    ImGui::TextColored(v4(t.dim), "write");
    ImGui::SameLine(0, g.gap);
    mono(t, current ? human(plan_.write).c_str() : "-", t.text);
    ImGui::SameLine(0, g.gap * 3);
    ImGui::TextColored(v4(t.dim), "free");
    ImGui::SameLine(0, g.gap);
    mono(t, current ? human(plan_.room).c_str() : "-", t.text);
    ImGui::SameLine(0, g.gap * 3);
    if (kit::action(t, "build", can, 0, true) && can) {
      build_pr_ = std::make_shared<StickProgress>();
      build_problems_ = std::make_shared<std::vector<std::string>>();
      build_result_.clear();
      problems_.clear();
      build_job_ = std::async(std::launch::async, [plan = plan_, c = plan_cat_, pr = build_pr_, pb = build_problems_] {
        return build_stick(plan, *c, pr.get(), *pb);
      });
    }
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip("%s", !current            ? "Waiting for the plan."
                              : !plan_.error.empty() ? plan_.error.c_str()
                              : !plan_.work()        ? "Nothing to do: the stick is as the profile says."
                                                     : "Write the plan onto the stick.");
    // the stick's last build, as its list says; this window's last result
    if (current && plan_.listed) {
      std::string when = plan_.last_built;  // 2026-12-06T13:28:53Z -> 2026-12-06 13:28 UTC
      if (when.size() >= 16 && when[10] == 'T') when = when.substr(0, 10) + " " + when.substr(11, 5) + " UTC";
      std::snprintf(b, sizeof b, "%s  %s", plan_.last_profile.c_str(), when.c_str());
      ImGui::TextColored(v4(t.dim), "last built");
      ImGui::SameLine(0, g.gap);
      mono(t, b, t.dim);
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("The stick's last build, as crate-stick.json on it says (UTC).");
    }
    if (current && !plan_.error.empty()) {
      if (plan_.listed) ImGui::SameLine(0, g.gap * 3);
      ImGui::TextColored(v4(t.hot), "%s", plan_.error.c_str());
    }
    if (!build_result_.empty()) {
      if ((current && plan_.listed) || (current && !plan_.error.empty())) ImGui::SameLine(0, g.gap * 3);
      ImGui::TextColored(v4(build_result_ == "built" && problems_.empty() ? t.text : t.hot), "%s",
                         build_result_.c_str());
      if (!problems_.empty()) {
        ImGui::SameLine(0, g.gap);
        std::snprintf(b, sizeof b, "%zu problems", problems_.size());
        mono(t, b, t.hot);
        if (ImGui::IsItemHovered()) {
          std::string all;
          for (size_t i = 0; i < problems_.size() && i < 30; ++i) all += problems_[i] + "\n";
          ImGui::SetTooltip("%s", all.c_str());
        }
      }
    }
  });
}

}  // namespace crate

// ── the player (2026-12-06) ──────────────────────────────────────────────
// Along the window's foot, under every tab: the transport, the track, the
// time and the volume on one line, the track's overview under it to seek
// on -- precession MASTER's player, laid out the same way.

namespace crate {

namespace {

enum class Glyph { Prev, Play, Pause, Next };

// the transport, drawn as any music player draws it: actions (DESIGN.md 4)
// -- no fill until hovered, dim -- play `accent` while it plays (on: the
// transport running). A frame high, half as wide again
bool transport(const Theme& t, const char* id, Glyph glyph, bool on, float s, const char* tip) {
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const ImVec2 size(s * 1.5f, s);
  const bool hit = ImGui::InvisibleButton(id, size);
  const bool hov = ImGui::IsItemHovered();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  if (hov) dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), t.step_off, t.rounding);
  const ImU32 ink = on ? t.accent : hov ? t.text : t.dim;
  const float cx = p.x + size.x * 0.5f, cy = p.y + size.y * 0.5f, r = s * 0.26f;
  // (each triangle clockwise on screen, for ImGui's smoothed edge)
  switch (glyph) {
    case Glyph::Play:
      dl->AddTriangleFilled(ImVec2(cx - r * 0.8f, cy - r), ImVec2(cx + r, cy), ImVec2(cx - r * 0.8f, cy + r), ink);
      break;
    case Glyph::Pause:
      dl->AddRectFilled(ImVec2(cx - r * 0.8f, cy - r), ImVec2(cx - r * 0.25f, cy + r), ink);
      dl->AddRectFilled(ImVec2(cx + r * 0.25f, cy - r), ImVec2(cx + r * 0.8f, cy + r), ink);
      break;
    case Glyph::Prev:
      dl->AddRectFilled(ImVec2(cx - r, cy - r), ImVec2(cx - r * 0.7f, cy + r), ink);
      dl->AddTriangleFilled(ImVec2(cx + r, cy - r), ImVec2(cx + r, cy + r), ImVec2(cx - r * 0.55f, cy), ink);
      break;
    case Glyph::Next:
      dl->AddTriangleFilled(ImVec2(cx - r, cy - r), ImVec2(cx + r * 0.55f, cy), ImVec2(cx - r, cy + r), ink);
      dl->AddRectFilled(ImVec2(cx + r * 0.7f, cy - r), ImVec2(cx + r, cy + r), ink);
      break;
  }
  if (hov && tip) ImGui::SetTooltip("%s", tip);
  return hit;
}

// a playhead's time: whole seconds passed, never rounded up
std::string clock(double s) {
  const int n = static_cast<int>(std::max(0.0, s));
  char b[16];
  std::snprintf(b, sizeof b, "%d:%02d", n / 60, n % 60);
  return b;
}

}  // namespace

long App::track_of(const std::string& lead) const {
  for (size_t i = 0; i < cat.tracks.size(); ++i)
    if (cat.files[cat.tracks[i].lead].path == lead) return static_cast<long>(i);
  for (size_t i = 0; i < cat.tracks.size(); ++i)   // a rescan chose another copy to lead
    for (size_t f : cat.tracks[i].copies)
      if (cat.files[f].path == lead) return static_cast<long>(i);
  return -1;
}

void App::play_track(long track, const std::vector<size_t>* order, double at) {
  if (track < 0 || track >= static_cast<long>(cat.tracks.size())) return;
  queue_.clear();
  qi_ = 0;
  bool in = false;
  if (order)
    for (size_t k : *order) {
      if (static_cast<long>(k) == track) qi_ = queue_.size(), in = true;
      queue_.push_back(cat.files[cat.tracks[k].lead].path);
    }
  if (!in) queue_ = {cat.files[cat.tracks[static_cast<size_t>(track)].lead].path}, qi_ = 0;
  play_at(qi_, true, at);
}

void App::play_at(size_t qi, bool play, double at) {
  if (qi >= queue_.size()) return;
  qi_ = qi;
  playing_ = track_of(queue_[qi]);
  const std::string full =
      (std::filesystem::u8path(cat.root) / std::filesystem::u8path(queue_[qi])).u8string();
  player.load(full, at, play);
}

void App::step(int dir) {
  if (queue_.empty() || player.loading()) return;
  const bool go = player.playing();
  if (dir < 0) {
    // as every player: back to this one's start, unless just started
    if (player.position() > 3 || qi_ == 0) player.seek(0);
    else play_at(qi_ - 1, go);
  } else if (qi_ + 1 < queue_.size()) {
    play_at(qi_ + 1, go);
  }
}

void App::play_pause() {
  if (player.loading()) return;
  if (player.path().empty() || !player.error().empty()) {   // nothing loaded, or the last load failed
    if (!queue_.empty() && !player.error().empty()) play_at(qi_, true);
    else if (selected >= 0) play_track(selected, tab == 0 ? &rows_ : nullptr);
    return;
  }
  if (player.playing()) player.pause();
  else player.play();
}

void App::draw_player(const Theme& t, float scale, float h) {
  const Grid g = grid(scale);
  section(t, "player", ImVec2(ImGui::GetContentRegionAvail().x, h), [&] {
    const float fh = ImGui::GetFrameHeight();
    const bool have = !player.path().empty() || player.loading();
    const bool sounding = player.playing();
    const Track* tr = playing_ >= 0 && playing_ < static_cast<long>(cat.tracks.size())
                          ? &cat.tracks[static_cast<size_t>(playing_)] : nullptr;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* mf = t.mono ? t.mono : ImGui::GetFont();
    const float msz = mf->FontSize * ImGui::GetIO().FontGlobalScale;

    // ── the line: the transport, the track, and at the right the time and the volume ──
    if (transport(t, "##prev", Glyph::Prev, false, fh,
                  "Previous: back to this track's start; in its first 3 seconds, the one before it in the list "
                  "it was played from"))
      step(-1);
    ImGui::SameLine(0, g.u);
    if (transport(t, "##play", sounding ? Glyph::Pause : Glyph::Play, sounding, fh,
                  sounding ? "Pause (Space)"
                  : have   ? "Play (Space)"
                           : "Play the chosen track (Space or Enter; or double-click a row). It plays to the "
                             "system's default output, as any player does."))
      play_pause();
    ImGui::SameLine(0, g.u);
    if (transport(t, "##next", Glyph::Next, false, fh, "Next in the list it was played from"))
      step(1);
    ImGui::SameLine(0, g.region);

    const double len = player.length() > 0 ? player.length() : tr ? cat.media(*tr).seconds : 0;
    const float time_w = mf->CalcTextSizeA(msz, 1e9f, 0, "00:00 / 00:00").x;
    const float vol_w = 24 * g.u, db_w = mf->CalcTextSizeA(msz, 1e9f, 0, "-40.0 dB").x;
    const float x_right = ImGui::GetWindowContentRegionMax().x - (time_w + g.region + vol_w + g.gap + db_w);
    const float name_w = std::max(1.0f, x_right - g.region - ImGui::GetCursorPosX());

    // the track: artist - title, its mood, tempo and month dim after it; a
    // click chooses it in the table. A failed load or no audio, `hot` there
    {
      const ImVec2 np = ImGui::GetCursorScreenPos();
      if (ImGui::InvisibleButton("##track", ImVec2(name_w, fh)) && tr) {
        selected = playing_, scroll_to_ = playing_, want_tab = 0;
      }
      const bool hov = ImGui::IsItemHovered();
      std::string name, facts, tip;
      ImU32 ink = t.text;
      if (!player.error().empty()) {
        name = player.error().rfind("no audio", 0) == 0 ? "no audio" : "cannot play";
        ink = t.hot;
        tip = player.error() + (player.path().empty() ? "" : "\n" + player.path());
      } else if (have) {
        const Tags* tg = tr ? &cat.tags(*tr) : nullptr;
        name = tg ? (tg->artist.empty() ? "-" : tg->artist) + " - " + tg->title
                  : std::filesystem::u8path(player.path()).filename().u8string();
        if (tr) {
          facts = tr->mood.empty() ? "" : tr->mood;
          if (tr->tempo.bpm > 0 || !tg->bpm.empty()) {
            char b[32];
            std::snprintf(b, sizeof b, "%.0f", tg->bpm.empty() ? tr->tempo.bpm : number(tg->bpm));
            facts += (facts.empty() ? "" : "  ") + std::string(b);
          }
          if (!tr->month.empty()) facts += (facts.empty() ? "" : "  ") + tr->month;
        }
        if (player.loading()) ink = t.dim;
        tip = "Choose it in the table";
        if (!player.output().empty()) tip += "\nPlaying to " + player.output() + ", the system's default output";
      }
      dl->PushClipRect(np, ImVec2(np.x + name_w, np.y + fh), true);
      const ImVec2 ts = ImGui::CalcTextSize(name.c_str());
      dl->AddText(ImVec2(np.x, np.y + (fh - ts.y) * 0.5f), hov && tr ? t.text : ink, name.c_str());
      if (!facts.empty()) {
        const ImVec2 fs = mf->CalcTextSizeA(msz, 1e9f, 0, facts.c_str());
        dl->AddText(mf, msz, ImVec2(np.x + ts.x + 2 * g.gap, np.y + (fh - fs.y) * 0.5f), t.dim, facts.c_str());
      }
      dl->PopClipRect();
      if (hov && !tip.empty()) ImGui::SetTooltip("%s", tip.c_str());
    }

    // the time, mono
    ImGui::SameLine(0, 0);
    ImGui::SetCursorPosX(x_right);
    {
      const ImVec2 tp = ImGui::GetCursorScreenPos();
      ImGui::Dummy(ImVec2(time_w, fh));
      const std::string tm = have ? clock(player.position()) + " / " + clock(len) : "-:-- / -:--";
      const ImVec2 ts = mf->CalcTextSizeA(msz, 1e9f, 0, tm.c_str());
      dl->AddText(mf, msz, ImVec2(tp.x + time_w - ts.x, tp.y + (fh - ts.y) * 0.5f), have ? t.text : t.dim, tm.c_str());
    }

    // the volume: a fader on its side (OUT's, MASTER's), drawn in `text` --
    // the master's identity in a theme without a channel palette. Drag or the
    // wheel; a double-click puts it back to full
    ImGui::SameLine(0, g.region);
    {
      const ImVec2 vp = ImGui::GetCursorScreenPos();
      ImGui::InvisibleButton("##volume", ImVec2(vol_w, fh));
      float v = player.volume();
      if (ImGui::IsItemActive()) v = (ImGui::GetIO().MousePos.x - vp.x) / vol_w;
      if (ImGui::IsItemHovered()) {
        v += ImGui::GetIO().MouseWheel * 0.03f;
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) v = 1.0f;
        std::string tip = "The volume, crate's own: drag, or the wheel; double-click for full.\nIt plays to the "
                          "system's default output (the speaker in the taskbar), and follows it when switched";
        if (!player.output().empty()) tip += "\nnow: " + player.output();
        ImGui::SetTooltip("%s", tip.c_str());
      }
      if (v != player.volume()) player.set_volume(v);
      const float f = player.volume(), wh = 1.5f * g.u, cy = vp.y + fh * 0.5f;
      dl->AddRectFilled(ImVec2(vp.x, cy - wh * 0.5f), ImVec2(vp.x + vol_w, cy + wh * 0.5f), t.step_off, wh * 0.5f);
      dl->AddRectFilled(ImVec2(vp.x, cy - wh * 0.5f), ImVec2(vp.x + vol_w * f, cy + wh * 0.5f), kit::alpha(t.text, 0.8f),
                        wh * 0.5f);
      const float cx = vp.x + vol_w * f;
      dl->AddRectFilled(ImVec2(cx - g.stroke * 1.5f, cy - fh * 0.3f), ImVec2(cx + g.stroke * 1.5f, cy + fh * 0.3f), t.text);
      const float gain = volume_gain(f);
      char b[24];
      if (gain <= 0) std::snprintf(b, sizeof b, "-inf dB");
      else std::snprintf(b, sizeof b, "%.1f dB", 20 * std::log10(gain));
      const ImVec2 bs = mf->CalcTextSizeA(msz, 1e9f, 0, b);
      dl->AddText(mf, msz, ImVec2(vp.x + vol_w + g.gap + db_w - bs.x, cy - bs.y * 0.5f), t.dim, b);
      ImGui::SameLine(0, g.gap);
      ImGui::Dummy(ImVec2(db_w, fh));
    }

    // ── the overview: the track's shape across the whole width; click or
    // drag to move. Coloured by frequency, as the DJ software draws a
    // track (DESIGN.md's exception, MASTER's overview): what has played
    // whole, what is to come faded ──
    ImGui::Dummy(ImVec2(0, g.u * 0.5f));
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float bw = ImGui::GetContentRegionAvail().x, bh = std::max(g.u, ImGui::GetContentRegionAvail().y);
    ImGui::InvisibleButton("##scrub", ImVec2(bw, bh));
    const bool can = !player.path().empty() && !player.loading() && player.error().empty() && len > 0;
    if (can && ImGui::IsItemActive()) {
      const double at = std::clamp((ImGui::GetIO().MousePos.x - p.x) / bw, 0.0f, 1.0f) * len;
      if (std::fabs(at - player.position()) > 0.05) player.seek(at);
    }
    if (can && ImGui::IsItemHovered())
      ImGui::SetTooltip("%s", clock(std::clamp((ImGui::GetIO().MousePos.x - p.x) / bw, 0.0f, 1.0f) * len).c_str());
    dl->AddRectFilled(p, ImVec2(p.x + bw, p.y + bh), t.step_off, t.rounding);
    if (!can) return;
    const float f = static_cast<float>(std::clamp(player.position() / len, 0.0, 1.0));
    if (auto ov = player.overview(); ov && !ov->peak.empty()) {
      const float top = std::max(1e-4f, *std::max_element(ov->peak.begin(), ov->peak.end()));
      const float cy = p.y + bh * 0.5f, half = (bh * 0.5f - 1) / top;
      const size_t n = ov->peak.size();
      for (int x = 0; x < static_cast<int>(bw); ++x) {
        // every column under this pixel: the loudest of each
        const size_t b0 = static_cast<size_t>(x / bw * n), b1 = std::max(b0 + 1, static_cast<size_t>((x + 1) / bw * n));
        float pk = 0, rm = 0, lo = 0, mi = 0, hi = 0;
        for (size_t b = b0; b < std::min(b1, n); ++b) {
          pk = std::max(pk, ov->peak[b]), rm = std::max(rm, ov->rms[b]);
          lo = std::max(lo, ov->lo[b]), mi = std::max(mi, ov->mid[b]), hi = std::max(hi, ov->hi[b]);
        }
        // lows red, mids green, highs blue, by their share -- the loudest
        // band full (the highs weighed up: their energy is far less)
        const float hiw = hi * 2.5f, most = std::max({lo, mi, hiw, 1e-9f});
        const ImU32 col = IM_COL32(static_cast<int>(255 * lo / most), static_cast<int>(230 * mi / most),
                                   static_cast<int>(255 * hiw / most), 255);
        const float k = x < bw * f ? 1.0f : 0.45f;
        // a column a pixel wide, filled: crisp, where a line on the pixel's edge smears into two
        const float x0 = std::floor(p.x) + x, x1 = x0 + 1;
        dl->AddRectFilled(ImVec2(x0, cy - pk * half), ImVec2(x1, cy - rm * half), kit::alpha(col, 0.35f * k));
        dl->AddRectFilled(ImVec2(x0, cy + rm * half), ImVec2(x1, cy + pk * half), kit::alpha(col, 0.35f * k));
        dl->AddRectFilled(ImVec2(x0, cy - rm * half), ImVec2(x1, cy + rm * half), kit::alpha(col, 0.9f * k));
      }
    } else {   // not read yet: how far, in `signal`
      dl->AddRectFilled(p, ImVec2(p.x + bw * f, p.y + bh), kit::alpha(t.signal, 0.5f), t.rounding);
    }
    dl->AddLine(ImVec2(p.x + bw * f, p.y), ImVec2(p.x + bw * f, p.y + bh), t.text, 2 * g.stroke);
  });
}

}  // namespace crate
