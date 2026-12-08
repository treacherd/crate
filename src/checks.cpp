// checks.cpp -- see checks.hpp.
#include "checks.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>

#include "names.hpp"

namespace crate {

namespace {

std::string name(const Catalogue& c, const Track& t) {
  const Tags& g = c.tags(t);
  return (g.artist.empty() ? "?" : g.artist) + " - " + (g.title.empty() ? c.files[t.lead].path : g.title);
}

std::string pct(size_t a, size_t b) { return b ? std::to_string(a * 100 / b) + "%" : "-"; }

// a tag's BPM as a number ("126", "125.98", "126 BPM"); 0 if there is none
double bpm_of(const std::string& s) {
  char* end = nullptr;
  const double v = std::strtod(s.c_str(), &end);
  return end != s.c_str() && v > 0 ? v : 0;
}

std::string fixed(double v, int places) {
  char b[32];
  std::snprintf(b, sizeof b, "%.*f", places, v);
  return b;
}

}  // namespace

const Kind kKinds[] = {
    {"unreadable", "unreadable", "Files crate could not read as audio: why is beside each."},
    {"copies", "filed twice", "The same audio filed more than once outside the mood folders (a mood-folder copy is the stick's, and no finding)."},
    {"same-track", "bought twice", "One track in different audio files -- a re-download or a re-encode, the same artist, title and length: keep one."},
    {"mood-disagrees", "mood disagrees", "The comment's mood and the mood folder the track is filed under, or crate's own TREKK_MOOD field, disagree. TREKK_MOOD wins in the catalogue, then the comment."},
    {"mood-in-album", "mood as album", "A mood code where the release belongs: in the album tag, or as the name of the album's folder."},
    {"mood-maybe", "mood maybe", "A mood code inside a longer comment: not used, since the whole comment must be the code."},
    {"untagged", "untagged", "No artist or no title: the track cannot be matched to another copy by name."},
    {"names", "names to tidy",
     "A title carrying more than the track's own name -- an artist in front (Bandcamp's artist tag names whoever "
     "sells the record, so the one in the title moves into the artist tag), a catalogue number, a vinyl side, "
     "(Original Mix) -- or artists the old organiser joined with \"/ \". Each row: the name it would get, <-, "
     "the name it has. crate tidies them itself each time it reads the library; these are left over -- the "
     "track was playing, or its file could not be written. tidy writes the rows shown."},
    {"tidied", "names tidied",
     "Names crate tidied, newest first (from its log, beside the catalogue): the name now, <-, the name it had. "
     "undo puts the rows shown back -- title, artist and file name -- and keeps them as they are: crate will not "
     "tidy them again (TREKK_NAME=kept in the file)."},
    {"no-mood", "no mood", "Neither the comment, crate's TREKK_MOOD field nor a mood folder gives a mood."},
    {"artists-joined", "artists joined", "Several artists in one artist tag, as the shops write them: split in the catalogue, the file left as it is."},
    {"bpm-off", "BPM off", "The BPM tag and the tempo tactus counts through the track differ by more than 1 bpm -- or the tag is double or half of it. Only tempos tactus held steady through half the track or more."},
    {"no-bpm", "no BPM", "No BPM tag; the tempo tactus counts is beside it, to fill it in with."}};
const size_t kKindCount = sizeof kKinds / sizeof *kKinds;

Report check(const Catalogue& c, const Labels* labels, const std::vector<TidyEntry>* tidied) {
  Report r;
  const std::set<std::string> kept = tidied ? kept_as_is(*tidied) : std::set<std::string>();
  long ti = -1;  // the track being checked
  auto add = [&](const std::string& k, const std::string& w) { r.findings.push_back({k, w, ti}); };

  size_t unreadable = 0;
  for (const FileRec& f : c.files)
    if (!f.media.error.empty()) ++unreadable, add("unreadable", f.path + ": " + f.media.error);

  size_t both = 0, mood_only = 0, filed_only = 0, with_mood = 0, from_comment = 0, from_field = 0, from_folder = 0;
  size_t bpm = 0, key = 0, label = 0;
  size_t measured = 0, steady = 0, compared = 0, agree = 0;
  std::map<std::string, size_t> moods;
  for (const Track& t : c.tracks) {
    ++ti;
    const Tags& g = c.tags(t);
    both += t.filed && t.in_mood;
    mood_only += !t.filed;
    filed_only += t.filed && !t.in_mood;
    if (!t.mood.empty()) ++with_mood, ++moods[t.mood];
    from_comment += t.mood_from == "comment";
    from_folder += t.mood_from == "folder";
    from_field += t.mood_from == "field";
    bpm += !g.bpm.empty(), key += !g.key.empty(), label += !g.label.empty();

    // copies beyond the one-filed-one-mood layout: the same audio filed twice
    std::set<std::string> audios;
    size_t filed = 0;
    for (size_t i : t.copies) {
      audios.insert(c.files[i].media.audio);
      filed += c.files[i].folder.mood.empty();
    }
    if (filed > 1 && audios.size() == 1)
      add("copies", name(c, t) + ": the same audio filed " + std::to_string(filed) + " times");
    if (audios.size() > 1) {
      std::string paths;
      for (size_t i : t.copies) paths += "\n    " + c.files[i].path + " (" + std::to_string(c.files[i].media.kbps) + " kbps)";
      add("same-track", name(c, t) + ": " + std::to_string(audios.size()) + " different audio files" + paths);
    }
    // the mood: the comment against the folder
    std::string tag_mood, maybe;
    mood_code(t.comment, tag_mood, maybe);
    if (!tag_mood.empty() && !t.cdj_folder.empty() && tag_mood != t.cdj_folder)
      add("mood-disagrees", name(c, t) + ": comment " + tag_mood + ", filed under " + t.cdj_folder);
    if (!tag_mood.empty() && !t.own_mood.empty() && tag_mood != t.own_mood)
      add("mood-disagrees", name(c, t) + ": comment " + tag_mood + ", TREKK_MOOD " + t.own_mood);
    if (!t.mood_maybe.empty())
      add("mood-maybe", name(c, t) + ": \"" + t.mood_maybe + "\" inside the comment \"" + t.comment + "\" (not used)");
    if (t.mood.empty())
      add("no-mood", name(c, t) + (t.comment.empty() ? "" : " (comment \"" + t.comment + "\")"));
    // a mood code where a release belongs: the album tag or the album folder
    std::string album = norm(g.album);
    if (is_known(album)) add("mood-in-album", name(c, t) + ": album tag \"" + g.album + "\"");
    for (size_t i : t.copies) {
      const std::string& p = c.files[i].path;
      const size_t slash = p.rfind('/');
      if (slash == std::string::npos || !c.files[i].folder.mood.empty()) continue;
      const size_t prev = p.rfind('/', slash - 1);
      const std::string folder = p.substr(prev == std::string::npos ? 0 : prev + 1,
                                          slash - (prev == std::string::npos ? 0 : prev + 1));
      if (is_known(norm(folder)) && !is_known(album))
        add("mood-in-album", name(c, t) + ": filed in a folder named \"" + folder + "\"");
    }
    if (g.artist.empty() || g.title.empty()) add("untagged", c.files[t.lead].path + ": no " + (g.artist.empty() ? "artist" : "title"));
    // the name: only the track's own (names.hpp)
    bool keep = false;   // undone: kept as it is (the log says so, or the file)
    for (size_t i : t.copies)
      keep = keep || kept.count(c.files[i].media.audio) || own_field(c.files[i].media.tags, "TREKK_NAME") == "kept";
    if (!g.title.empty() && !keep) {
      const Tidy n = tidy_name(g.artist, g.title, label_for_names(g, labels));
      if (n.changed) {
        std::string why;
        for (const std::string& w : n.why) why += (why.empty() ? "" : ", ") + w;
        add("names", n.artist + " - " + n.title + "  <-  " + name(c, t) + "\n" + why);
      }
    }
    if (t.artists.size() > 1) add("artists-joined", name(c, t) + " -> " + std::to_string(t.artists.size()) + " artists");
    // the BPM tag against the tempo tactus counts, where it held one
    measured += t.tempo.by != 0;
    if (t.tempo.bpm > 0 && t.tempo.steady >= kSteadyEnough) {
      ++steady;
      const double tag = bpm_of(g.bpm), m = t.tempo.bpm;
      const std::string counted = "tactus counts " + fixed(m, 2) + " (steady " + pct(static_cast<size_t>(t.tempo.steady * 100), 100) + ")";
      if (tag <= 0) {
        add("no-bpm", name(c, t) + ": " + counted);
      } else {
        ++compared;
        if (std::fabs(tag - m) <= 1.0) ++agree;
        else if (std::fabs(tag - 2 * m) <= 2.0) add("bpm-off", name(c, t) + ": the tag " + g.bpm + " is double: " + counted);
        else if (std::fabs(2 * tag - m) <= 2.0) add("bpm-off", name(c, t) + ": the tag " + g.bpm + " is half: " + counted);
        else add("bpm-off", name(c, t) + ": the tag " + g.bpm + ", " + counted);
      }
    }
  }

  // the names tidied and standing, newest first, a track once
  if (tidied) {
    std::vector<long> owner(c.files.size(), -1);
    for (size_t k = 0; k < c.tracks.size(); ++k)
      for (size_t i : c.tracks[k].copies) owner[i] = static_cast<long>(k);
    std::set<long> shown;
    auto said = [](const std::string& artist, const std::string& title) {
      return artist.empty() ? title : artist + " - " + title;
    };
    for (const TidyEntry& e : standing(*tidied)) {
      const auto it = std::lower_bound(c.files.begin(), c.files.end(), e.to,
                                       [](const FileRec& f, const std::string& p) { return f.path < p; });
      if (it == c.files.end() || it->path != e.to) continue;   // gone, or moved since
      ti = owner[static_cast<size_t>(it - c.files.begin())];
      if (ti < 0 || !shown.insert(ti).second) continue;
      add("tidied", said(e.artist, e.title) + "  <-  " + said(e.artist_was, e.title_was) + "\n" + e.when);
    }
  }

  const size_t n = c.tracks.size();
  std::string s = "# crate: " + c.root + "\n\nScanned " + c.scanned + ".\n\n";
  s += "- " + std::to_string(c.files.size()) + " files, " + std::to_string(n) + " tracks (" +
       std::to_string(c.files.size() - n - unreadable) + " copies folded), " + std::to_string(unreadable) +
       " unreadable\n";
  s += "- filed and in a mood folder " + std::to_string(both) + ", filed only " + std::to_string(filed_only) +
       ", in a mood folder only " + std::to_string(mood_only) + "\n";
  s += "- a mood: " + std::to_string(with_mood) + " (" + pct(with_mood, n) + "; from the comment " +
       std::to_string(from_comment) + ", from TREKK_MOOD " + std::to_string(from_field) + ", from the folder " +
       std::to_string(from_folder) + "):";
  for (auto& m : moods) s += " " + m.first + " " + std::to_string(m.second);
  s += "\n- tags: BPM " + pct(bpm, n) + ", key " + pct(key, n) + ", label " + pct(label, n) + "\n";
  if (measured)
    s += "- tempo (tactus): " + std::to_string(measured) + " tracks measured, " + std::to_string(steady) +
         " held steady; of those with a BPM tag, " + std::to_string(agree) + " of " + std::to_string(compared) +
         " agree within 1 bpm\n";

  for (size_t k = 0; k < kKindCount; ++k) {
    const Kind& o = kKinds[k];
    std::vector<const Finding*> fs;
    for (const Finding& f : r.findings)
      if (f.kind == o.id) fs.push_back(&f);
    if (fs.empty()) continue;
    s += "\n## " + std::string(o.name) + " (" + std::to_string(fs.size()) + ")\n\n" + o.about + "\n\n";
    const size_t show = std::string(o.id) == "artists-joined" || std::string(o.id) == "no-mood" ? 20 : 200;
    for (size_t i = 0; i < fs.size() && i < show; ++i) s += "- " + fs[i]->what + "\n";
    if (fs.size() > show) s += "- ... and " + std::to_string(fs.size() - show) + " more\n";
  }
  r.text = s;
  return r;
}

}  // namespace crate
