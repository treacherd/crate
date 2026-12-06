// test_names.cpp -- a track's name, tidied (names.hpp): the rule on the
// library's own cases (the Mac's copy, 2026-12-06), the store's renaming,
// and the write itself on made files of each kind.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "make_files.hpp"
#include "media.hpp"
#include "names.hpp"
#include "tagwrite.hpp"
#include "text.hpp"

namespace fs = std::filesystem;

namespace {

int failures = 0;
void check(bool ok, const std::string& what) {
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++failures;
}

void rule(const std::string& artist, const std::string& title, const std::string& label, const std::string& want_artist,
          const std::string& want_title) {
  const crate::Tidy t = crate::tidy_name(artist, title, label);
  std::string why;
  for (const auto& w : t.why) why += (why.empty() ? "" : ", ") + w;
  const bool same = want_artist == artist && want_title == title;
  check(t.artist == want_artist && t.title == want_title && t.changed == !same,
        "\"" + artist + "\" / \"" + title + "\" -> \"" + t.artist + "\" / \"" + t.title + "\"" +
            (why.empty() ? "" : "  (" + why + ")"));
}

crate::Tags tags_of(const fs::path& p) {
  crate::Media m;
  crate::read_media(p.u8string(), m);
  return m.tags;
}

std::string audio_of(const fs::path& p) {
  crate::Media m;
  crate::read_media(p.u8string(), m);
  return m.audio;
}

}  // namespace

int main() {
  std::printf("-- the rule\n");
  // an artist in front, the artist tag the seller's, or every artist on the EP
  rule("Jyoel \xE2\x9D\x83 Constand \xE2\x9D\x83 Etzu Mahkayah \xE2\x9D\x83 Nektar Agu", "Jyoel - Bungee Jumping [WNG009]", "",
       "Jyoel", "Bungee Jumping");
  rule("Intelligent Sound", "Beiger - Quartz Sonic Dub", "", "Beiger", "Quartz Sonic Dub");
  rule("Metronome Records", "Masupilami - Doc Steez (Original Mix)", "", "Masupilami", "Doc Steez");
  rule("CASSIM", "Steve Bug, Huxley - Come On (CASSIMM Remix)", "", "Steve Bug, Huxley", "Come On (CASSIMM Remix)");
  rule("Gsxtavo./ Diego Krause", "Gsxtavo. - Apneia (Diego Krause Remix)", "", "Gsxtavo.", "Apneia (Diego Krause Remix)");
  rule("Liquid Mechanics, Zoux", "[PNH126] Liquid Mechanics - Spacecraft", "", "Liquid Mechanics", "Spacecraft");
  rule("Andrea Giuliani/ Francesco Castelli/ Manuel De Lorenzi",
       "[PNHSPEC032] Andrea Giuliani, Francesco Castelli - Just a Touch", "", "Andrea Giuliani, Francesco Castelli",
       "Just a Touch");
  rule("Vlad Bretan", "Kylie Minogue - Slow (Vlad Bretan Edit) JOKER002", "", "Kylie Minogue", "Slow (Vlad Bretan Edit)");
  rule("Vlad Vod\xC4\x83/ C\xC4\x83liman", "Vlad Vod\xC4\x83 X C\xC4\x83liman - Voyageur [ABL002]", "",
       "Vlad Vod\xC4\x83 X C\xC4\x83liman", "Voyageur");
  rule("Selador", "Dave Seaman - Virgo Ryzin (Joeski Remix) - Selador", "", "Dave Seaman", "Virgo Ryzin (Joeski Remix)");
  // the artist already named: only dropped, the tag's spelling kept
  rule("Vern", "Vern - Faces", "", "Vern", "Faces");
  rule("scon", "Scon - Pursuit", "", "scon", "Pursuit");
  rule("Somesan", "Somesan - Unde e colegu [CBD011]", "", "Somesan", "Unde e colegu");
  rule("Carlo Gambino", "Carlo Gambino - 'Texture'", "", "Carlo Gambino", "Texture");
  // anonymous: Unknown where the artist tag is only the label, else the tag (the user's answers)
  rule("Between Dimensions", "Unknown Artist - Venus", "Between Dimensions", "Unknown", "Venus");
  rule("Ted Amber", "Unknown - Pattern073", "", "Ted Amber", "Pattern073");
  {
    crate::Labels l;   // the lookup, as labels.json has these two: a label's page, and his own
    l.found = {{"Between Dimensions", "sure", "label page", "", "", false}, {"Ted Amber", "open", "own page", "", "", true}};
    l.by_album = {{crate::norm("Unknown Dimensions 001"), 0}, {crate::norm("Unknown - Pattern073"), 1}};
    crate::Tags bd, ta;
    bd.artist = "Between Dimensions", bd.title = "Unknown Artist - Venus", bd.album = "Unknown Dimensions 001";
    ta.artist = "Ted Amber", ta.title = "Unknown - Pattern073", ta.album = "Unknown - Pattern073";
    check(crate::label_for_names(bd, &l) == "Between Dimensions" && crate::label_for_names(ta, &l).empty(),
          "a label looked up counts; an artist's own page does not");
  }
  // vinyl sides, catalogue numbers alone
  rule("Nofex", "A1. Green Room [NXW004]", "", "Nofex", "Green Room");
  rule("OGE Music Group", "A1) Serie 1", "", "OGE Music Group", "Serie 1");
  rule("OGE Music Group", "B1) Sass", "", "OGE Music Group", "Sass");
  // (Original Mix) and its kin; a remix, an edit, a dub stay
  rule("Tarek JR", "Dial-Isis (Original Mix)", "", "Tarek JR", "Dial-Isis");
  rule("Casper Schulz", "Bula [Original Mix]", "", "Casper Schulz", "Bula");
  rule("Rello", "The Base (Original)", "", "Rello", "The Base");
  rule("Someone", "Track - Original Mix", "", "Someone", "Track");
  rule("Alexis Cabrera/ David Gtronic/ Elena Moroder", "Parlami (Dub Mix)", "", "Alexis Cabrera, David Gtronic, Elena Moroder",
       "Parlami (Dub Mix)");
  rule("Taxi Drivers", "Taxi Drivers - Anymore (Enzo Leep Remix)", "", "Taxi Drivers", "Anymore (Enzo Leep Remix)");
  // names the old organiser joined
  rule("Paul Rudder/ Mike Sharon", "Eternity", "", "Paul Rudder, Mike Sharon", "Eternity");
  // left as they are
  rule("20/20 Soundsystem", "Falling (Random Factor Remix)", "", "20/20 Soundsystem", "Falling (Random Factor Remix)");
  rule("Lorenzo Dada", "UNKNOWN I", "", "Lorenzo Dada", "UNKNOWN I");
  rule("Barris Fishman", "On Deck", "", "Barris Fishman", "On Deck");
  rule("Someone", "TB303 Jam", "", "Someone", "TB303 Jam");
  rule("Someone", "Pattern073", "", "Someone", "Pattern073");
  rule("Someone", "Original Mix", "", "Someone", "Original Mix");   // never an empty title
  rule("Someone", "01 - Opener", "", "Someone", "Opener");           // a track number, not an artist

  std::printf("-- the store's names\n");
  check(crate::store_clean("Who: What? \"Yes\"/No.") == "Who - What 'Yes'-No", "store_clean: Windows' characters");
  check(crate::store_clean("con") == "con_", "store_clean: a device name");
  // a title with its accents as separate marks; the store's name composed (NFC)
  check(crate::store_clean("Plusculaar & Root - As\xCC\xA6" "a Ma\xCC\x86") == "Plusculaar & Root - A\xC8\x99" "a M\xC4\x83",
        "store_clean: composed, as the store's names are");
  check(crate::renamed("Saraw/Amphora XIII/02 - Plusculaar & Root - A\xC8\x99" "a M\xC4\x83.mp3",
                       "Plusculaar & Root - As\xCC\xA6" "a Ma\xCC\x86", "As\xCC\xA6" "a Ma\xCC\x86") ==
            "Saraw/Amphora XIII/02 - A\xC8\x99" "a M\xC4\x83.mp3",
        "renamed: a decomposed title found under its composed name");
  check(crate::renamed("Jyoel/Moment of Change EP/02 - Jyoel - Bungee Jumping [WNG009].mp3",
                       "Jyoel - Bungee Jumping [WNG009]", "Bungee Jumping") ==
            "Jyoel/Moment of Change EP/02 - Bungee Jumping.mp3",
        "renamed: the store's name for the old title, renamed");
  check(crate::renamed("Jyoel/Moment of Change EP/02 - Bungee Jumping.mp3", "Jyoel - Bungee Jumping [WNG009]",
                       "Bungee Jumping") == "",
        "renamed: a name given by hand, left");
  check(crate::renamed("Carlo Gambino/Carlo Gambino - 'Texture'.mp3", "Carlo Gambino - 'Texture'", "Texture") ==
            "Carlo Gambino/Texture.mp3",
        "renamed: no album, no number");
  check(crate::renamed("A/B/03 - Vern - Faces (2).mp3", "Vern - Faces", "Faces") == "A/B/03 - Faces (2).mp3",
        "renamed: a clash's number kept");
  check(crate::renamed("A/B/04 - Who - What Comes Next \xE2\x80\xA6.mp3", "Who - What Comes Next Time (Remix)",
                       "What Comes Next Time") == "A/B/04 - What Comes Next Time.mp3",
        "renamed: a shortened name, the new one fitting");
  check(crate::renamed("A/B/04 - Who - What Come\xE2\x80\xA6.mp3", "Who - What Comes Next Time", "What Comes Next Time") ==
            "A/B/04 - What Comes Next\xE2\x80\xA6.mp3",
        "renamed: a shortened name, cut again to the same room");
  check(crate::renamed("A/B/05 - Same.mp3", "Same", "Same").empty(), "renamed: nothing to change");

  std::printf("-- the write\n");
  using namespace mk;
  const fs::path dir = fs::temp_directory_path() / "crate_test_names";
  fs::remove_all(dir);
  fs::create_directories(dir / "Jyoel" / "EP");
  const Bytes audio = frames(40);
  const std::vector<F> tags = {{"TIT2", text(0, "Jyoel - Bungee Jumping [WNG009]")},
                               {"TPE1", text(0, "Jyoel / Constand")},
                               {"TALB", text(0, "Moment of Change EP")},
                               {"TPE2", text(0, "Jyoel / Constand")},
                               {"TRCK", text(0, "2")},
                               {"COMM", comm(0, "", "a comment")},
                               {"TXXX", text(0, std::string("TREKK_MOOD") + '\0' + "ii")}};
  struct Case {
    const char* name;
    Bytes bytes;
  };
  const Case cases[] = {
      {"02 - Jyoel - Bungee Jumping [WNG009].mp3", cat({id3v23(tags), audio, id3v1("Jyoel - Bungee Jumping", "Jyoel", "")})},
      {"03 - Jyoel - Bungee Jumping [WNG009].mp3", cat({id3v24(tags), audio})},
      {"04 - Jyoel - Bungee Jumping [WNG009].flac",
       flac(Bytes(4000, 0x5a), {"TITLE=Jyoel - Bungee Jumping [WNG009]", "ARTIST=Jyoel / Constand", "ALBUM=Moment of Change EP"},
            44100)},
      {"05 - Jyoel - Bungee Jumping [WNG009].wav",
       wav(Bytes(8000, 0x11), {{"INAM", "Jyoel - Bungee Jumping [WNG009]"}, {"IART", "Jyoel / Constand"}, {"ICMT", "ii"}})},
  };
  for (const Case& c : cases) {
    const std::string rel = std::string("Jyoel/EP/") + c.name;
    const fs::path p = dir / fs::u8path(rel);
    write(p.u8string(), c.bytes);
    const crate::Tags before = tags_of(p);
    const std::string audio_before = audio_of(p);
    const crate::Tidy t = crate::tidy_name(before.artist, before.title, "");
    check(t.changed && t.artist == "Jyoel" && t.title == "Bungee Jumping", std::string(c.name) + ": the rule");
    std::string to, err, note;
    const bool ok = crate::apply_tidy(dir.u8string(), rel, before.title, t, to, err, note);
    check(ok && note.empty(), std::string(c.name) + ": written" + (ok ? "" : " (" + err + ")") + note);
    const fs::path q = dir / fs::u8path(to);
    check(!fs::exists(p) && fs::exists(q) && q.filename().u8string().find("Bungee Jumping.") == 5,
          std::string(c.name) + ": renamed to " + q.filename().u8string());
    const crate::Tags after = tags_of(q);
    check(after.title == "Bungee Jumping" && after.artist == "Jyoel", std::string(c.name) + ": read back");
    check(after.album == before.album && after.comment == before.comment && after.track == before.track,
          std::string(c.name) + ": the album, track and comment as they were");
    check(audio_of(q) == audio_before, std::string(c.name) + ": the audio identity unchanged");
  }
  // beyond ASCII in 2.3 (UTF-16 there)
  {
    const fs::path p = dir / "accent.mp3";
    write(p.u8string(), cat({id3v23(tags), audio}));
    std::string err;
    check(crate::write_fields(p.u8string(), {{"artist", "Vlad Vod\xC4\x83 X C\xC4\x83liman"}}, err) &&
              tags_of(p).artist == "Vlad Vod\xC4\x83 X C\xC4\x83liman",
          "MP3 2.3: an artist beyond ASCII, read back");
  }
  // a name there already: the tags written, the file not renamed over it
  {
    fs::create_directories(dir / "Vern" / "EP");
    const std::vector<F> t2 = {{"TIT2", text(0, "Vern - Faces")}, {"TPE1", text(0, "Vern")}};
    write((dir / "Vern/EP/01 - Vern - Faces.mp3").u8string(), cat({id3v23(t2), audio}));
    write((dir / "Vern/EP/01 - Faces.mp3").u8string(), cat({id3v23(t2), frames(40, 7)}));
    const crate::Tidy t = crate::tidy_name("Vern", "Vern - Faces", "");
    std::string to, err, note;
    const bool ok = crate::apply_tidy(dir.u8string(), "Vern/EP/01 - Vern - Faces.mp3", "Vern - Faces", t, to, err, note);
    check(ok && !note.empty() && to == "Vern/EP/01 - Vern - Faces.mp3" &&
              tags_of(dir / "Vern/EP/01 - Vern - Faces.mp3").title == "Faces",
          "a name taken: tags written, not renamed (" + note + ")");
  }
  // only crate's own fields, title and artist
  {
    const fs::path p = dir / "refuse.mp3";
    write(p.u8string(), cat({id3v23(tags), audio}));
    std::string err;
    check(!crate::write_fields(p.u8string(), {{"album", "X"}}, err) && tags_of(p).album == "Moment of Change EP",
          "the album: refused (" + err + ")");
  }

  fs::remove_all(dir);
  std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
  return failures ? 1 : 0;
}
