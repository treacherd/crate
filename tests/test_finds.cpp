// test_finds.cpp -- the month each track was found (finds.hpp), against a
// store as tracks_data/months.py writes it. Each rule on a case from the
// library copy (2026-12-12):
//
//   1. the track: its tidied title and its artist in a record's title
//   2. the track: the Bandcamp page that sold it, though the artist tag
//      names only the seller
//   3. another version of it: the title before the bracket, and the artist
//   4. its release: an EP previewed in one upload, by the album's buy link
//   5. a sibling: a track on a release another of its tracks was found by,
//      where nothing names the release itself (else it is met as one)
//   6. the title alone: likely, never sure
//   7. a single's album is its title: it confirms nothing
//   8. an album named only after its artist meets nothing by release
//   9. "Unknown Artist" is nobody's name: in the tag and the record, still
//      only the title meets
//  10. found in two months: the earliest, both kept
//  11. a track met by nothing has no month; a file that is not the store is refused
#include "finds.hpp"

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

struct File {
  std::string path, artist, title, album, comment;
};

const char* kStore = R"JSON({
  "sc:1": {"platform": "soundcloud", "title": "PREMIERE: Nofex - Green Room [NXW004]", "uploader": "Kiosk",
           "artist": null, "buy_url": "https://nofex.bandcamp.com/album/shapes-ep-nxw004-2",
           "months": ["2026-05"], "side": {}, "playlists": ["26/05"]},
  "sc:2": {"platform": "soundcloud", "title": "PREMIERE: Adam Dado - Toreh", "uploader": "Verzila",
           "artist": null, "buy_url": "https://wiweka.bandcamp.com/album/wiweka-5th-anniversary-compilation",
           "months": ["2026-09"], "side": {}, "playlists": ["26/09"]},
  "sc:3": {"platform": "soundcloud", "title": "PREMIERE: 2020 Soundsystem - Falling (Random Factor Dub) [Artlab]",
           "uploader": "x", "artist": null, "buy_url": "https://www.deejay.de/Various_Artlab",
           "months": ["2026-05"], "side": {}, "playlists": ["26/05"]},
  "sc:4": {"platform": "soundcloud", "title": "NYF014: Otawanta - Everybody Moved (Incl. Mike Sharon, Thonis & AZIZ Remixes)",
           "uploader": "Nymfield", "artist": null, "buy_url": "https://nymfieldrecords.bandcamp.com/album/everybody-moved",
           "months": ["2026-06"], "side": {}, "playlists": ["26/06"]},
  "sc:5": {"platform": "soundcloud", "title": "PREMIERE: Coco Ventura - Get Down [NSM003]", "uploader": "y",
           "artist": null, "buy_url": null, "months": ["2024-11"], "side": {}, "playlists": ["24/11"]},
  "sc:6": {"platform": "soundcloud", "title": "A1. Kirik & Alia Palant - Day Or Night", "uploader": "z",
           "artist": null, "buy_url": null, "months": ["2025-11"], "side": {}, "playlists": ["25/11"]},
  "sc:7": {"platform": "soundcloud", "title": "Ragga Twins - Inherent (Radio Version)", "uploader": "w",
           "artist": null, "buy_url": "https://pannacotta.bandcamp.com/album/etzu-mahkayah",
           "months": ["2024-07"], "side": {}, "playlists": ["24/07"]},
  "sc:8": {"platform": "soundcloud", "title": "Unknown Artist - Mind Splinter Dub", "uploader": "v",
           "artist": null, "buy_url": null, "months": ["2026-02"], "side": {}, "playlists": ["26/02"]},
  "sc:9": {"platform": "soundcloud", "title": "Texture", "uploader": "Carlo Gambino", "artist": "Carlo Gambino",
           "buy_url": null, "months": ["2026-06"], "side": {"minimal": ["2025-05"]}, "playlists": ["26/06", "25/05-m"]},
  "sc:11": {"platform": "soundcloud", "title": "PREMIERE: Leon - Moonwalk [LP005]", "uploader": "t", "artist": null,
            "buy_url": null, "months": ["2024-12"], "side": {}, "playlists": ["24/12"]},
  "sc:10": {"platform": "soundcloud", "title": "Gone From Every Playlist", "uploader": "u", "artist": null,
            "buy_url": null, "months": [], "side": {}, "playlists": []}
})JSON";

}  // namespace

int main() {
  crate::Finds finds;
  std::string err;
  expect(crate::load_finds(save_temp("crate_test_finds.json", kStore), finds, err), "months.py's store read (" + err + ")");
  expect(finds.records.size() == 10 && finds.newest == "2026-09", "10 records in a playlist, to 2026-09");

  const File files[] = {
      {"Nofex/Shapes EP/01 - Green Room.mp3", "Nofex", "A1. Green Room [NXW004]", "Shapes EP [NXW004]", ""},
      {"Various/Wiweka 5th/03 - Toreh.mp3", "Wiweka", "Toreh", "Wiweka 5th Anniversary Compilation",
       "Visit https://wiweka.bandcamp.com"},
      {"2020 Soundsystem/Artlab/01 - Falling.mp3", "2020 Soundsystem", "Falling (Random Factor Remix)", "Artlab 10", ""},
      {"Otawanta/Everybody Moved/02 - Nobody Move.mp3", "Otawanta", "Nobody Move (AZIZ Remix)", "Everybody Moved", ""},
      {"Nofex/Shapes EP/02 - Blue Tile.mp3", "Nofex", "Blue Tile", "Shapes EP [NXW004]", ""},
      {"Keeld/Night Bass/04 - Get Down.mp3", "Keeld", "Get Down (Original Mix)", "Night Bass Vol. 13", ""},
      {"Eva Lansberg/Day/01 - Day.mp3", "Eva Lansberg", "Day", "Day", ""},
      {"Etzu Mahkayah/Etzu Mahkayah/01 - JIK.mp3", "Etzu Mahkayah", "JIK", "Etzu Mahkayah", ""},
      {"Unknown Artist/Mind/01 - Mind Splinter.mp3", "Unknown Artist", "Mind Splinter", "Mind", ""},
      {"Carlo Gambino/Texture/01 - Texture.mp3", "Carlo Gambino", "Texture", "Texture", ""},
      {"Loy/By Myself/01 - By Myself.mp3", "Loy", "By Myself", "By Myself", ""},
      {"Leon/Night Lines/01 - Moonwalk.mp3", "Leon", "Moonwalk", "Night Lines", ""},
      {"Leon/Night Lines/02 - Daybreak.mp3", "Leon", "Daybreak", "Night Lines", ""},
  };
  crate::Catalogue c;
  int n = 0;
  for (const File& f : files) {
    crate::FileRec r;
    r.path = f.path;
    r.media.tags.artist = f.artist;
    r.media.tags.title = f.title;
    r.media.tags.album = f.album;
    r.media.tags.comment = f.comment;
    if (!f.comment.empty()) r.media.tags.comments.push_back(f.comment);
    ++n;
    r.media.audio = std::string(38, '0') + (n < 10 ? "0" : "") + std::to_string(n);
    r.media.seconds = 300 + n;
    c.files.push_back(r);
  }
  crate::fold(c);
  const std::vector<crate::Find> got = finds.match(c, nullptr);
  auto of = [&](const std::string& title) -> const crate::Find& {
    for (size_t t = 0; t < c.tracks.size(); ++t)
      if (c.tags(c.tracks[t]).title == title) return got[t];
    static const crate::Find none;
    std::printf("FAIL  no track titled %s\n", title.c_str());
    ++failures;
    return none;
  };
  auto is = [&](const std::string& title, const std::string& month, const std::string& how, const std::string& sure,
                const std::string& what) {
    const crate::Find& f = of(title);
    expect(f.month == month && f.how == how && f.sure == sure,
           what + ": " + (f.month.empty() ? "nothing" : f.month + " " + f.how + " " + f.sure));
  };

  is("A1. Green Room [NXW004]", "2026-05", "track", "sure", "1. the title tidied, the artist in the record");
  is("Toreh", "2026-09", "track", "sure", "2. sold by the page the record's buy link names");
  is("Falling (Random Factor Remix)", "2026-05", "version", "sure", "3. another version: the Dub for the Remix");
  is("Nobody Move (AZIZ Remix)", "2026-06", "release", "sure", "4. the EP's upload, by its buy link");
  is("Blue Tile", "2026-05", "release", "sure", "4. its album in Green Room's buy link: the release");
  is("Moonwalk", "2024-12", "track", "sure", "the track");
  is("Daybreak", "2024-12", "sibling", "sure", "5. Moonwalk's release, which nothing names");
  is("Get Down (Original Mix)", "2024-11", "title", "likely", "6. the title alone");
  is("Day", "", "", "", "7. a single's album confirms nothing: 'Day Or Night' is not 'Day'");
  is("JIK", "", "", "", "8. an album named after its artist: no release met");
  is("Mind Splinter", "2026-02", "title", "likely", "9. 'Unknown Artist' in both names nobody: the title alone");
  const crate::Find& tex = of("Texture");
  expect(tex.month == "2025-05" && tex.months.size() == 1 && tex.how == "track",
         "10. in two playlists, 25/05-m and 26/06: the earliest, 2025-05");
  is("By Myself", "", "", "", "11. in no playlist: no month");
  expect(!crate::find_tip(finds, of("Blue Tile")).empty(), "a find says what it rests on");

  crate::Finds bad;
  expect(!crate::load_finds(save_temp("crate_test_not_finds.json", R"({"purchases": []})"), bad, err) &&
             err.find("not the month playlists' store") != std::string::npos,
         "a labels file is not the store, and says so");
  expect(crate::is_finds_store(save_temp("crate_test_finds2.json", kStore)), "a dropped store is known as one");

  std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
  return failures ? 1 : 0;
}
