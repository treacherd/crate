// app.cpp -- see app.hpp.
#include "app.hpp"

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

void mono(const Theme& t, const char* s, ImU32 ink) {
  if (t.mono) ImGui::PushFont(t.mono);
  ImGui::TextColored(v4(ink), "%s", s);
  if (t.mono) ImGui::PopFont();
}

const char* kViews[] = {"all", "mood", "month", "shelf"};

}  // namespace

// ── the catalogue ────────────────────────────────────────────────────────

App::~App() {
  if (measure_) measure_->stop = true;  // the job's future then waits a block of audio at most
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
  loaded();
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
  report = check(cat);
  ++version_;
  rows_key_.clear();
  groups_key_.clear();
  if (selected >= static_cast<long>(cat.tracks.size())) selected = -1;
}

void App::rescan(const std::string& root) {
  if (scanning()) return;
  error.clear();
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
}

// ── the views ────────────────────────────────────────────────────────────

std::string App::group_of(const Track& tr) const {
  switch (by) {
    case 1: return tr.mood.empty() ? "none" : tr.mood;
    case 2: return tr.month.empty() ? "none" : tr.month;
    case 3: return tr.shelf.empty() ? "none" : tr.shelf;
    default: return "all";
  }
}

const std::vector<std::pair<std::string, size_t>>& App::groups() {
  const std::string key = std::to_string(version_) + "/" + std::to_string(by);
  if (key == groups_key_) return groups_;
  groups_key_ = key;
  std::map<std::string, size_t> n;
  for (const Track& tr : cat.tracks) ++n[group_of(tr)];
  groups_.assign(n.begin(), n.end());
  auto none_last = [](const std::string& a, const std::string& b) { return (a == "none") < (b == "none"); };
  std::sort(groups_.begin(), groups_.end(), [&](const auto& a, const auto& b) {
    if (a.first == "none" || b.first == "none") return none_last(a.first, b.first);
    if (by == 1) return mood_rank(a.first) < mood_rank(b.first);
    if (by == 2) return a.first > b.first;  // the newest month first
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
    if (by != 0 && group_of(tr) != group) continue;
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
      case 6: return tr.month;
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
                    const std::string& chosen, const std::vector<std::string>& tips, int& clicked) {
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
    const bool empty = items[i].second == 0;
    dl->AddText(ImVec2(p.x + 2 * g.u, p.y + (lh - ts.y) * 0.5f), on || hov ? t.text : empty ? kit::alpha(t.dim, 0.5f) : t.dim,
                items[i].first.c_str());
    ImFont* mf = t.mono ? t.mono : ImGui::GetFont();
    const float msz = mf->FontSize * ImGui::GetIO().FontGlobalScale;
    const std::string n = std::to_string(items[i].second);
    const ImVec2 ns = mf->CalcTextSizeA(msz, 1e9f, 0, n.c_str());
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
    const char* tabs[] = {"LIBRARY", "CHECKS"};
    for (int i = 0; i < 2; ++i) {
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
  if (tab == 0) draw_library(t, scale);
  else draw_checks(t, scale);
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
  } else if (!cat.root.empty()) {
    if (kit::action(t, "rescan", false, 0, true)) rescan(cat.root);
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip("Read the folder again: new, changed and gone files. Files unchanged since the last read "
                        "are taken from the catalogue. Writes the catalogue only, never an audio file.");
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
  const ImGuiStyle& st = ImGui::GetStyle();
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  const ImVec2 avail = ImGui::GetContentRegionAvail();
  const float col_w = 60 * g.u;  // the view's four choices, and room
  const float track_h = ImGui::GetTextLineHeightWithSpacing() * 11 + st.WindowPadding.y * 2;
  const float main_w = avail.x - col_w - g.region;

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
                                 "By shelf: A, the main body; B, the older minimal set"});
    if (hit >= 0 && hit != by) by = hit, group.clear();
    ImGui::Dummy(ImVec2(0, g.u));
    if (by == 0) return;
    ImGui::BeginChild("groups", ImGui::GetContentRegionAvail());
    int clicked;
    std::vector<std::string> tips;
    if (by == 1)
      for (const auto& x : gs) tips.push_back(x.first == "none" ? "No mood: no TREKK_MOOD, comment or mood folder" : "");
    draw_list(t, scale, gs, group, tips, clicked);
    if (clicked >= 0) group = gs[static_cast<size_t>(clicked)].first;
    ImGui::EndChild();
  });

  // ── the table, the track ──
  ImGui::SetCursorScreenPos(ImVec2(origin.x + col_w + g.region, origin.y));
  ImGui::BeginGroup();
  section(t, "tracks", ImVec2(main_w, avail.y - track_h - g.region), [&] {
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

    const ImGuiTableFlags tf = ImGuiTableFlags_Sortable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable |
                               ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg;
    if (ImGui::BeginTable("t", 10, tf, ImGui::GetContentRegionAvail())) {
      // every column stretches, by weight: the names take what the numbers
      // leave (a fixed width proved proportional under ScrollY, squeezing them)
      ImGui::TableSetupScrollFreeze(0, 1);
      const ImGuiTableColumnFlags st = ImGuiTableColumnFlags_WidthStretch;
      const ImGuiTableColumnFlags down = st | ImGuiTableColumnFlags_PreferSortDescending;
      ImGui::TableSetupColumn("artist", st | ImGuiTableColumnFlags_DefaultSort, 3.0f);
      ImGui::TableSetupColumn("title", st, 3.6f);
      ImGui::TableSetupColumn("label", st, 2.0f);
      ImGui::TableSetupColumn("bpm", down, 0.7f);
      ImGui::TableSetupColumn("key", st, 0.7f);
      ImGui::TableSetupColumn("mood", st, 0.8f);
      ImGui::TableSetupColumn("month", down, 0.9f);
      ImGui::TableSetupColumn("length", st, 0.95f);
      ImGui::TableSetupColumn("kbps", down, 0.8f);
      ImGui::TableSetupColumn("copies", down, 1.0f);
      ImGui::TableHeadersRow();
      int col = 0;
      bool asc = true;
      if (ImGuiTableSortSpecs* ss = ImGui::TableGetSortSpecs())
        if (ss->SpecsCount > 0)
          col = ss->Specs[0].ColumnIndex, asc = ss->Specs[0].SortDirection != ImGuiSortDirection_Descending;
      make_rows(col, asc);
      ImGuiListClipper clip;
      clip.Begin(static_cast<int>(rows_.size()));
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
          if (ImGui::Selectable(artist.c_str(), selected == static_cast<long>(i),
                                ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap))
            selected = static_cast<long>(i);
          ImGui::PopID();
          ImGui::TableSetColumnIndex(1);
          ImGui::TextUnformatted(tg.title.empty() ? cat.files[tr.lead].path.c_str() : tg.title.c_str());
          ImGui::TableSetColumnIndex(2);
          {
            const LabelFound* lf = nullptr;
            const std::string label = label_of(i, &lf);
            ImGui::TextColored(v4(lf ? t.dim : t.text), "%s", label.c_str());
            if (lf && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", label_tip(*lf).c_str());
          }
          ImGui::TableSetColumnIndex(3);
          draw_bpm(t, tr);
          ImGui::TableSetColumnIndex(4);
          mono(t, tg.key.c_str(), t.text);
          ImGui::TableSetColumnIndex(5);
          mono(t, tr.mood.c_str(), tr.mood_from == "folder" ? t.dim : t.text);
          if (tr.mood_from == "folder" && ImGui::IsItemHovered())
            ImGui::SetTooltip("From its mood folder: neither TREKK_MOOD nor the comment holds one");
          ImGui::TableSetColumnIndex(6);
          mono(t, tr.month.c_str(), t.dim);
          ImGui::TableSetColumnIndex(7);
          mono(t, mmss(m.seconds).c_str(), t.dim);
          ImGui::TableSetColumnIndex(8);
          mono(t, std::to_string(m.kbps).c_str(), t.dim);
          ImGui::TableSetColumnIndex(9);
          mono(t, std::to_string(tr.copies.size()).c_str(), tr.copies.size() > 1 ? t.text : t.dim);
        }
      ImGui::EndTable();
    }
  });
  ImGui::Dummy(ImVec2(0, g.region - 2 * st.ItemSpacing.y));
  draw_track(t, scale, track_h);
  ImGui::EndGroup();
}

void App::draw_checks(const Theme& t, float scale) {
  const Grid g = grid(scale);
  const ImGuiStyle& st = ImGui::GetStyle();
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  const ImVec2 avail = ImGui::GetContentRegionAvail();
  const float col_w = 60 * g.u;  // the view's four choices, and room
  const float track_h = ImGui::GetTextLineHeightWithSpacing() * 11 + st.WindowPadding.y * 2;
  const float main_w = avail.x - col_w - g.region;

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
                 "What is worth a look in the library, found by reading it: crate fixes nothing here. Writing tags "
                 "and moving files wait on the plan's questions (docs/plan.md).");
    ImGui::Dummy(ImVec2(0, g.u));
    int clicked;
    draw_list(t, scale, kinds, kind >= 0 ? kinds[static_cast<size_t>(kind)].first : "", tips, clicked);
    if (clicked >= 0) kind = clicked;
  });

  ImGui::SetCursorScreenPos(ImVec2(origin.x + col_w + g.region, origin.y));
  ImGui::BeginGroup();
  section(t, "findings", ImVec2(main_w, avail.y - track_h - g.region), [&] {
    const float head_y = ImGui::GetCursorPosY();
    std::string head = kind >= 0 ? kKinds[kind].name : "findings";
    for (char& c : head) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    kit::heading(t, head.c_str(), kind >= 0 ? kKinds[kind].about : nullptr);
    ImGui::SameLine(0, g.gap);
    mono(t, std::to_string(rows_.size()).c_str(), t.dim);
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
          if (ImGui::Selectable(first.c_str(), f.track >= 0 && f.track == selected) && f.track >= 0)
            selected = f.track;
          ImGui::PopID();
          if (nl != std::string::npos && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", f.what.c_str());
        }
      ImGui::EndTable();
    }
  });
  ImGui::Dummy(ImVec2(0, g.region - 2 * st.ItemSpacing.y));
  draw_track(t, scale, track_h);
  ImGui::EndGroup();
}

void App::draw_track(const Theme& t, float scale, float h) {
  const Grid g = grid(scale);
  const float w = ImGui::GetContentRegionAvail().x;
  section(t, "track", ImVec2(w, h), [&] {
    kit::heading(t, "TRACK",
                 "The chosen track. Its tags are its richest copy's (the first listed); the mood is its TREKK_MOOD, "
                 "else the comment's (a filed copy's first), else its mood folder's. Its audio is the identity: a hash of the sound as "
                 "stored, which retagging never changes.");
    if (selected < 0 || selected >= static_cast<long>(cat.tracks.size())) return;
    const Track& tr = cat.tracks[static_cast<size_t>(selected)];
    const Tags& tg = cat.tags(tr);
    const Media& m = cat.media(tr);
    const float half = (ImGui::GetContentRegionAvail().x - g.region) * 0.5f;
    const float lab = 18 * g.u;
    const ImVec2 top = ImGui::GetCursorPos();
    auto row = [&](float x, const char* name, const std::string& value, bool is_mono = false, ImU32 ink = 0) {
      ImGui::SetCursorPosX(x);
      ImGui::TextColored(v4(t.dim), "%s", name);
      ImGui::SameLine(x + lab);
      ImGui::PushTextWrapPos(x + half);
      if (is_mono) mono(t, value.c_str(), ink ? ink : t.text);
      else ImGui::TextColored(v4(ink ? ink : t.text), "%s", value.c_str());
      ImGui::PopTextWrapPos();
    };
    std::string artists;
    for (const std::string& a : tr.artists) artists += (artists.empty() ? "" : "  /  ") + a;
    row(top.x, "title", tg.title);
    row(top.x, "artist", tr.artists.size() > 1 ? artists : tg.artist);
    row(top.x, "album", tg.album);
    {
      const LabelFound* lf = nullptr;
      const std::string label = label_of(static_cast<size_t>(selected), &lf);
      const char* how = !lf                                    ? ""
                        : lf->self                               ? (lf->sure == "sure" ? "   self-release" : "   self-release?")
                        : lf->sure == "likely"                   ? "   likely"
                                                                 : "";
      row(top.x, "label", label + how, false, lf ? t.dim : 0);
      if (lf && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", label_tip(*lf).c_str());
    }
    row(top.x, "genre", tg.genre);
    row(top.x, "date", tg.date);
    row(top.x, "bpm", tg.bpm.empty() ? "-" : tg.bpm, true);
    std::string tempo = tr.tempo.by == 0  ? (have_tempo() ? "not measured yet" : "-")
                        : tr.tempo.bpm <= 0 ? "no steady beat"
                                            : "";
    if (tempo.empty()) {
      char tb[64];
      std::snprintf(tb, sizeof tb, "%.2f  steady %.0f%%", tr.tempo.bpm, tr.tempo.steady * 100);
      tempo = tb;
    }
    row(top.x, "tempo", tempo, true, tr.tempo.bpm > 0 && tr.tempo.steady >= kSteadyEnough ? t.text : t.dim);
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip("The tempo tactus counts through the whole track: the median of the beat it held, and how "
                        "much of the track it held steady (at least 8 beats in a row). Under half: not trusted, and "
                        "not set against the BPM tag.");
    row(top.x, "key", tg.key, true);
    row(top.x, "comment", tr.comment);

    const float x = top.x + half + g.region;
    ImGui::SetCursorPos(ImVec2(x, top.y));
    std::string mood = tr.mood.empty() ? "-" : tr.mood + "  (" + tr.mood_from + ")";
    if (!tr.mood_maybe.empty()) mood += "  maybe " + tr.mood_maybe;
    row(x, "mood", mood, true);
    std::string months;
    for (const std::string& mo : tr.months) months += (months.empty() ? "" : "  ") + mo;
    row(x, "month", months.empty() ? "-" : months, true);
    row(x, "shelf", tr.shelf.empty() ? "-" : tr.shelf);
    char b[128];
    std::snprintf(b, sizeof b, "%s  %s  %d kbps  %d Hz  %d ch", mmss(m.seconds).c_str(), m.format.c_str(), m.kbps,
                  m.rate, m.channels);
    row(x, "sound", b, true);
    row(x, "audio", m.audio.substr(0, 16), true, t.dim);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", m.audio.c_str());
    std::vector<size_t> copies = {tr.lead};  // the lead first: the tags are its
    for (size_t c : tr.copies)
      if (c != tr.lead) copies.push_back(c);
    for (size_t k = 0; k < copies.size() && k < 3; ++k) {
      const FileRec& f = cat.files[copies[k]];
      row(x, k == 0 ? "copies" : "", f.path, false, f.folder.mood.empty() ? t.text : t.dim);
      if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s\n%s%s", f.path.c_str(), f.media.audio.c_str(),
                          f.folder.mood.empty() ? "" : "\nin a mood folder: the stick's browsing copy");
    }
    if (tr.copies.size() > 3) row(x, "", "and " + std::to_string(tr.copies.size() - 3) + " more", false, t.dim);
    for (const Finding& f : report.findings)
      if (f.track == selected) {
        const std::string first = f.what.substr(0, f.what.find('\n'));
        std::string name = f.kind;
        for (size_t k = 0; k < kKindCount; ++k)
          if (f.kind == kKinds[k].id) name = kKinds[k].name;
        const size_t colon = first.find(": ");
        row(x, "check", name + (colon == std::string::npos ? "" : ": " + first.substr(colon + 2)), false, t.hot);
      }
  });
}

}  // namespace crate
