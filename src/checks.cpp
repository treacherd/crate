// checks.cpp -- see checks.hpp.
#include "checks.hpp"

#include <algorithm>
#include <map>
#include <set>

namespace crate {

namespace {

std::string name(const Catalogue& c, const Track& t) {
  const Tags& g = c.tags(t);
  return (g.artist.empty() ? "?" : g.artist) + " - " + (g.title.empty() ? c.files[t.lead].path : g.title);
}

std::string pct(size_t a, size_t b) { return b ? std::to_string(a * 100 / b) + "%" : "-"; }

}  // namespace

Report check(const Catalogue& c) {
  Report r;
  auto add = [&](const std::string& k, const std::string& w) { r.findings.push_back({k, w}); };

  size_t unreadable = 0;
  for (const FileRec& f : c.files)
    if (!f.media.error.empty()) ++unreadable, add("unreadable", f.path + ": " + f.media.error);

  size_t both = 0, mood_only = 0, filed_only = 0, with_mood = 0, from_comment = 0, from_folder = 0;
  size_t bpm = 0, key = 0, label = 0;
  std::map<std::string, size_t> moods;
  for (const Track& t : c.tracks) {
    const Tags& g = c.tags(t);
    both += t.filed && t.in_mood;
    mood_only += !t.filed;
    filed_only += t.filed && !t.in_mood;
    if (!t.mood.empty()) ++with_mood, ++moods[t.mood];
    from_comment += t.mood_from == "comment";
    from_folder += t.mood_from == "folder";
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
    if (t.artists.size() > 1) add("artists-joined", name(c, t) + " -> " + std::to_string(t.artists.size()) + " artists");
  }

  const size_t n = c.tracks.size();
  std::string s = "# crate: " + c.root + "\n\nScanned " + c.scanned + ".\n\n";
  s += "- " + std::to_string(c.files.size()) + " files, " + std::to_string(n) + " tracks (" +
       std::to_string(c.files.size() - n - unreadable) + " copies folded), " + std::to_string(unreadable) +
       " unreadable\n";
  s += "- filed and in a mood folder " + std::to_string(both) + ", filed only " + std::to_string(filed_only) +
       ", in a mood folder only " + std::to_string(mood_only) + "\n";
  s += "- a mood: " + std::to_string(with_mood) + " (" + pct(with_mood, n) + "; from the comment " +
       std::to_string(from_comment) + ", from the folder " + std::to_string(from_folder) + "):";
  for (auto& m : moods) s += " " + m.first + " " + std::to_string(m.second);
  s += "\n- tags: BPM " + pct(bpm, n) + ", key " + pct(key, n) + ", label " + pct(label, n) + "\n";

  static const char* order[][2] = {
      {"unreadable", "Files crate could not read"},
      {"copies", "The same audio filed more than once (not counting mood-folder copies)"},
      {"same-track", "One track in different audio files (a re-download or a re-encode): keep one"},
      {"mood-disagrees", "The comment's mood and the mood folder disagree"},
      {"mood-in-album", "A mood code where the release belongs"},
      {"mood-maybe", "A mood code inside a longer comment (not used)"},
      {"untagged", "No artist or title"},
      {"no-mood", "No mood"},
      {"artists-joined", "Several artists in one artist tag (split in the catalogue)"}};
  for (auto& o : order) {
    std::vector<const Finding*> fs;
    for (const Finding& f : r.findings)
      if (f.kind == o[0]) fs.push_back(&f);
    if (fs.empty()) continue;
    s += "\n## " + std::string(o[1]) + " (" + std::to_string(fs.size()) + ")\n\n";
    const size_t show = std::string(o[0]) == "artists-joined" || std::string(o[0]) == "no-mood" ? 20 : 200;
    for (size_t i = 0; i < fs.size() && i < show; ++i) s += "- " + fs[i]->what + "\n";
    if (fs.size() > show) s += "- ... and " + std::to_string(fs.size() - show) + " more\n";
  }
  r.text = s;
  return r;
}

}  // namespace crate
