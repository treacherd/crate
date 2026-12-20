# crate

A desktop tool for a DJ's music library, in C++17: every track kept once,
a catalogue above it, and every way of browsing (mood, month, genre, tempo,
a gig's selection) a view computed from that catalogue rather than another
folder of copies. It takes in new purchases (fixes their tags, asks the
mood, files the one copy), checks the library against the catalogue, measures
each track's tempo, plays tracks, and builds the USB stick a CDJ reads from
a chosen cross-section of the library. Mac and Windows; a window and a
command line over the same core.

## Highlights

- **Identity by content.** Each file is identified by a SHA-1 of its
  stored audio, which retagging never changes, so copies are folded into
  one track and a rescan reads only what changed. Its own readers parse
  ID3v1/v2.2-2.4, Vorbis comments and RIFF INFO across MP3, FLAC, WAV and
  AIFF.
- **Careful with the user's files.** Tags are written through TagLib by
  copy, write, check the audio is untouched, then rename into place; a
  rehearsal command (`crate trywrite`) runs it on copies first (380 of 380
  library files passed). Commands that move or copy files (`intake`,
  `stick`) only show what they would do until given `--go`.
- **Tempo by a trained detector.** It runs
  [tactus](https://github.com/treacherd/tactus), a real-time beat detector
  with its own neural network, over every track in the background: 98.6%
  within half a bpm of Beat This! (a published offline beat tracker) on 354
  tracks, and it caught BPM tags in the library that were wrong.
- **One codebase, two platforms.** A Dear ImGui window and a command line
  share one core; the Windows build is cross-compiled and checked on the
  Mac (mingw-w64). `--shot` renders the window to PNGs with no screen, and
  tests drive the window's controls through ImGui's own key and mouse
  events.
- **Tested.** 12 test suites under `ctest`: tag reading and writing, the
  catalogue, intake, name tidying, the stick, tempo, the player and the
  window's controls.

## How it was made

I specified, designed, reviewed and tested crate; the code was written with
Claude Code (AI-assisted development). It replaces an earlier organiser of
mine written in C#. The design and its decisions are in
[docs/plan.md](docs/plan.md), and the project's standing instructions for
the AI are in [CLAUDE.md](CLAUDE.md); the commit history shows the work in
order. Some sections below mention helper scripts (`tracks_data/...`) that
live in the wider project and not in this repository.

crate is one part of a larger set of home music projects (trekk): a
sequencer (precession), a visuals and lighting program (scenelab), and
tactus. This repository is a standalone copy of it.

## Reference

The DJ library as **one store of tracks and a catalogue above it**. Each track
is kept once. Every way of browsing it is a view computed from the catalogue:
mood, month, genre, BPM, a gig's crate. Organising never copies a file. The
CDJ stick is built from those views. A player along the window's foot
plays any track.

It takes in new purchases:
- fills in and fixes their tags;
- asks the mood;
- files the one copy;
- checks the library against the catalogue.

Started 2026-12-05: the design is `docs/plan.md`. **The core is built and
reads only** (2026-12-05): it catalogues a folder and reports on it; no
command writes to or moves one of your audio files. **Tags can be written**
(TagLib, 2026-12-06: "Writing tags" below): `crate tag` writes crate's own
fields into the file it is given. The library is reorganised into crate's
store once, by a script outside it (`tracks_data/reorganise.py`, "The
store" below). **The CDJ stick is built** (2026-12-06, "The stick" below):
copies onto a drive, by a profile.

```
cmake -S . -B build && cmake --build build
ctest --test-dir build

crate scan ROOT [--catalogue FILE] [--report FILE] [--threads N]
crate tempo CATALOGUE [--again] [--threads N] [--report FILE]
crate check CATALOGUE [--report FILE]
crate show FILE
crate trywrite ROOT|FILE
crate tag FILE TREKK_NAME=VALUE...
crate found CATALOGUE [--store FILE] [--all]
crate intake CATALOGUE [--go]
crate stick STICK [--catalogue FILE] [--profile NAME|FILE] [--sync add|match|fresh] [--go]
```

With no command, or `crate window [CATALOGUE]`, it opens a **window** over the
catalogue (`crate.json` beside the program unless one is named): drop the
library's folder on it to read it. LIBRARY shows the tracks by a view -- all,
by mood, by month, by shelf, the inbox -- sorted by any column and narrowed by the
filter, the chosen track's tags, copies and findings in a column at its
right; a click on a track's mood types one ("Typing a mood" below), on its
month the same ("The inbox"), and the inbox view files new tracks. CHECKS
shows the report's findings by kind. STICK builds the CDJ stick ("The stick"
below; `--stick DRIVE` opens on it). `--shot DIR` draws it into PNGs instead,
every theme (how it is seen from a session with no screen). It opens in
Elektron, as precession's and scenelab's windows do. The window
measures the tempo of every track not yet measured, in the background, and
saves each as it comes ("tempo N of M" in the bar).

### Tempo

`crate tempo` runs **[tactus](https://github.com/treacherd/tactus)** (the suite's beat detector)
through each track not yet measured, as it would hear it live. tactus's
trained network finds the kicks, which steer its beat. The tempo is the
median of the beat it held while locked, so a stretch it lost does not pull
the number. How much of the track it held **steady** -- 8 locked beats in a
row or more, each about a beat after the last -- is kept beside it. Under
half, the tempo is shown but not trusted.

It looks between 100 and 150 bpm. That is wider than tactus's own 118-132,
because a library holds more than minimal house.

How close it comes (2026-12-05):
- Against Beat This! (a published beat tracker, run offline) on the 354
  training tracks: 98.6% within half a bpm, 93% within a tenth. Of the 10
  tracks outside 118-132, 8 within 1 bpm. The mean over steady stretches,
  tried first, came to 97.5%: a stretch locked at the wrong tempo pulls a
  mean, not a median.
- Against the BPM tags of the library copy (380 tracks, 157 tagged): 152
  within half a bpm. Of the other five, two tags are wrong (94 and 81 on
  tracks at 126 and 130), and two are tactus's mistakes (124 for a 132,
  129.3 for a 128).
- Every track held steady through half its length or more (median 98%).

The checks set it against the BPM tag:
- **BPM off**: the tag and the tempo differ by more than 1 bpm, or the tag
  is double or half of it.
- **no BPM**: no tag; the tempo is given, to fill it in with.

In the window the BPM column shows the tag, `hot` where it is off, or
tactus's tempo `dim` where there is no tag.

A tempo belongs to the audio, so a retag, a move or a rescan keeps it. One
track is measured once, whatever its copies. Each takes about a fifteenth of
the track's length on one core (a six-minute track, ~23 s); the run uses
every core but one: the 380 tracks of the library copy took 14 minutes on
the Mac's 12. `--again` measures every track again, as after
tactus improves (raising `kTempoBy` in `src/tempo.hpp` does the same for
everyone). `crate show FILE` prints one file's tempo too.

Nothing is written to the audio file. Filling in the BPM tag from the tempo
waits, like every tag write, for TagLib and the plan's questions.

### Labels

A Bandcamp download's tags name no label. `tracks_data/labels.py` names one
for every Bandcamp purchase -- from Bandcamp's own field, the release page's
words ("X presents", "released on X", "X Records 2020"), the page that sold
it where that page is known to be a label, or a store or Discogs listing
found by search (`tracks_data/labels_found.toml`, with sources) -- and says
how sure: *sure*, *likely* (sold from a page that is not the artist's,
nothing else known), or a *self-release*, unconfirmed where nothing names a
label and the artist's own page sold it.

crate reads that `labels.json` and gives a track whose label tag is empty
the label of the ONE purchase its album tag names, else its title tag. The
label column shows the tag, or the looked-up label `dim` (what it rests on,
on hover; TRACK adds `likely` or `self-release?`); the filter and the sort
use it. On the library copy: 157 files tagged, 202 looked up.

It finds `labels.json` beside the catalogue, else `tracks_data/labels.json`
above the catalogue or the program (the repo's own, run from inside it);
or drop one on the window, which keeps a copy beside the catalogue. Shown,
never written (yet: TagLib can now, once a label is to be written).

### The month found

A track is filed under the month it was **found**, not bought ("discovered
is the criterion", the user, 2026-09-14). The digging is in the SoundCloud
month playlists (`YY/MM`; the pad files X and Y there), which
`soundcloud_dev/fetch_months.sh` fetches and `tracks_data/months.py` keeps
in one store, `tracks_data/months/tracks.json`. crate matches each track to
its records and takes the earliest month they name. Its tags are tidied
first, as "Tidying names" tidies them, and a track meets a record:

| how | what meets | sure |
|---|---|---|
| the track | the title (less "(Extended Mix)" and the like) inside the record's title, and the artist there -- or the Bandcamp page that sold the file ("Visit https://X.bandcamp.com", in every Bandcamp download) is the record's buy link, or the album is in its title | sure |
| another version | the title before any bracket, and the artist or the seller | sure |
| its release | the album in the record's title, or the record's Bandcamp link is the album's page (an EP previewed in one upload), with the artist or the seller; never an album named only after its artist | sure |
| a track on its release | another track of the same album, in the same folder, was met one of the ways above | sure |
| the title alone | two words or more, nothing else | *likely* |

On the library copy, of the 309 tracks filed 2024-05 on (the store starts
then): 247 found in the month they are filed under, 8 in another, 54 not
found. Seven of the eight are the right track or release a month either
side, or found a year or more before it was bought (a SoundCloud month is
when it was found, by the user's rule); the eighth is a title alone
(*likely*, "Late Night"). Of the 54, the twenty or so looked for by hand are
in no playlist: found elsewhere (Bandcamp, a store, Radar). Of the 40 tracks of 26-05 and 26-06 moved into an `_inbox/`,
37 found, every one in its folder's month.

The month column shows a track's filed month, `dim`; a track with none --
a download in `_inbox/` -- shows the month found in `accent2` (worked out,
not written), `?` after a *likely* one, and sorts by it. TRACK adds a
`found` row for every track found; the records it rests on, on hover.
`crate found CATALOGUE` lists the tracks with no month and what was found
(`--all`: every track, its filed month beside), and how many agree.

It finds the store as `months.json` beside the catalogue, else
`tracks_data/months/tracks.json` above the catalogue or the program (the
repo's own, run from inside it); or drop `tracks.json` on the window, which
keeps a copy beside the catalogue as `months.json` -- drop it again after a
fetch. Written only as a track is filed from the inbox ("The inbox" below):
a sure month into TREKK_MONTH; a *likely* one is offered as the month to
type, never written by itself.

### Writing tags

crate reads tags with its own reader, and WRITES them with TagLib
(`third_party/`, vendored 2026-12-06, the user's go): `src/tagwrite.*`. Its
own fields are **TREKK_MOOD** (i-v), **TREKK_MONTH** (YYYY-MM, the month a
track was found -- the user's rule; the store's first tracks took their
folder's month) and **TREKK_SHELF** ("A", the main body; "B", the older minimal set -- "A - House"
and "B - Minimal" until 2026-12-06, renamed by `tracks_data/rename_shelves.py`): in an
MP3, WAV or AIFF an ID3v2 user text frame (TXXX) of that name, in a FLAC a
Vorbis comment. crate reads them back: month and shelf from the fields
before the folders; the mood from TREKK_MOOD, else the Comment, else a mood
folder (`library_index.py` the same). Since 2026-12-06 TREKK_MOOD is the
mood's only home: `tracks_data/clear_comment_moods.py` takes it out of the
Comments, once, in place (the user: "remove Comments so we know it fully
works"), where the Comment held exactly the file's TREKK_MOOD. No player has a field for
the month bought; a player or a CDJ ignores a field it does not know and
leaves it be, so a file copied anywhere still says its month and mood.

A write never touches the original until it is proven. The file is copied
beside itself (`NAME.crate-tmp`, which no scan takes for a track), TagLib
writes the copy, the copy's audio identity must equal the original's, and
only then does the copy replace the original, in one rename. Only the tag
written changes:
- an MP3's ID3v2 tag keeps its version (2.4 stays 2.4; 2.3, 2.2 and a new
  tag are written 2.3, which every CDJ reads);
- an ID3v1 or APE tag at the end, a WAV's INFO chunk, the cover art and
  every other frame stay as they are.

`crate trywrite ROOT` rehearses it on real files without touching them: each
is copied into a temporary folder, both fields are written into the copy,
and the copy is checked -- the audio unchanged, every other tag as crate's
reader read it before, the fields read back by crate's reader and by TagLib.
On the library copy (2026-12-06): **380 of 380 files passed**, in 2.5
minutes.

`crate tag FILE TREKK_MOOD=ii TREKK_MONTH=2025-01` writes them into one
file, the same way; an empty value removes a field. Only crate's own
fields: a name not starting TREKK_ is refused.

Since 2026-12-06 the written copy is also checked against the original by
crate's own reader -- every other tag the same, each field read back as
written -- before it replaces it. And two standard fields can be written,
for tidying names (below): the **title** (TIT2, TITLE) and the **artist**
(TPE1, ARTIST). Since 2026-12-12 a third, for the inbox: the **label**
(TPUB, LABEL) -- the user: "Label tag writing is fine but only if we have
reliable enough label assignment", so only one `labels.py` is sure of, and
only into a file with none. No other field is.

### Tidying names

The user, 2026-12-06: "all tracks should be called only the name of the
track, even if the downloaded BC file has the artist name in the metadata
name". `src/names.*` holds the rule, and CHECKS lists every track it would
change as **names to tidy**: the name it would get, `<-`, the name it has.
What comes off a title:

- **an artist in front**, `Jyoel - Bungee Jumping`. Bandcamp's artist tag
  names whoever SELLS the record -- the label (`Intelligent Sound`), or
  every artist on the EP (`Jyoel ❃ Constand ❃ ...`) -- so the artist in the
  title is the track's own and moves into the artist tag; one the tag
  already names is only dropped. `Unknown` in front is an anonymous track:
  its artist becomes `Unknown` where the artist tag is only the label
  (Between Dimensions' Venus), else the tag stays (Ted Amber's Pattern073:
  his own page, a self-release, is no label) -- the user's answers;
- **a catalogue number** at either end: `[WNG009]`, `[PNH126]`, `JOKER002`;
- **a vinyl side**: `A1.`, `B1)`;
- **(Original Mix)**, `[Original Mix]`, `(Original)`, `- Original Mix` (the
  user: "I've never thought that added much in this scene"); a remix's,
  edit's or dub's name stays;
- **the seller's name after the title**, `... - Selador`; quotes round the
  whole title.

And in the artist tag, the old organiser's `Paul Rudder/ Mike Sharon` (it
split at commas and TagLib# wrote the names back joined by `/`) or `A ❃ B`
becomes `Paul Rudder, Mike Sharon`; `20/20 Soundsystem` stays.

The old C# organiser never touched a title: it named each file `NN - ` and
the title as downloaded. Fixes made by hand in a file's NAME were lost when
the store was built from the tags (`reorganise.py`), Jyoel's among them;
tidying the tags fixes them for good, and the store's names follow.

**By itself, on every read** (the user, 2026-12-06: "a programme that
automatically corrects these on drag in"): each time the window reads the
library -- a folder dropped on it, **rescan** -- it tidies every name to
tidy once the read is done, with no question, in the background, and says
**tidied N** in the bar (a click there opens the list). Tempo counting
pauses meanwhile, since Windows will not rename a file tactus has open, and
a rename held a moment by another program (OneDrive uploading) is tried
again for up to ten seconds. Each file written is read again into the
catalogue in place -- no second read -- and the chosen track, the play
list and any mood typed meanwhile follow it to its new name. Opening a
catalogue reads nothing, so tidies nothing. **The track in the player is
left** (a tidy may rename it, and the player plays it by name): the next
read tidies it.

Each file is renamed to match where it carries the store's name for its
OLD title (`NN - Title.ext`, a clash's ` (2)` kept, a shortened name cut
to the same room) -- a name given by hand stays, and a name already taken
is left, said. The store's names are composed Unicode (NFC), as
`reorganise.py` made them; a tag may spell `ș` as `s` + a mark, so the
match normalises with the system's own (Windows `NormalizeString`, macOS
CoreFoundation). The album and album artist are not touched, so the
folders stay.

**names to tidy** then holds only what a read left -- the track that was
playing, a file that could not be written -- and its **tidy** writes the
rows shown at once. `crate tidy CATALOGUE` lists the same from a console,
and `--go` writes it, into the same log.

**The log.** Every change is a line in `NAME.tidied.jsonl` beside the
catalogue (`crate.json` -> `crate.tidied.jsonl`): the file's audio
identity, its path, title and artist before and after, and when. It is
only appended to. CHECKS > **names tidied** lists the tidies standing,
newest first (the name now `<-` the name it had); TRACK shows a track's as
`tidied  from ...`.

**undo**, over names tidied, puts back **the rows shown** (filter for one),
after an "are you sure": title, artist and file name, in every copy (a
file whose old name has been taken since gets its tags back and keeps its
name, said). A track undone is **kept as it is**: no read tidies it again.
The log says so (an undo line), and so does the file -- `TREKK_NAME=kept`
-- so it holds if the log is lost (a catalogue begun again).

`tests/test_tidied.cpp` drives the window with no screen over a library
made in the test, 30 checks: a read tidies (both copies of a track, a
hand-given name kept), the player's track left and tidied by the next
read, an undo putting both copies back and keeping them, a mood typed
during a tidy landing in the renamed file, the log lost and the kept track
still kept. Seen with `--shot` over a scratch copy of 40 library files:
35 tidied and listed, none left.

Rehearsed 2026-12-06 on a store built as `reorganise.py` builds it from the
library copy's 202 tracks to tidy and 6 others: 202 written, 193 renamed
(the other 9 changed only the artist), none failed; every file's audio the
same, every other tag the same by crate's reader AND by ffprobe, the 6
untouched; a second `crate tidy` found nothing.

### Typing a mood

The user, 2026-12-06: "click the mood field in the browser, type mood tag
and press enter, this writes it to TREKK_MOOD, then you can just go through
and play the tracks as you go" -- and "if you click off the cell closes,
this will help a lot for systematic assignment on new months".

In LIBRARY, a click on a track's mood opens it to type into, what it has
selected. Only `i` and `v` can be typed (a capital comes out small);
**Enter** writes it as TREKK_MOOD into every copy of the track, by
`write_fields` (copy, write, check, replace) in the background, a track at a
time -- `mood N` in the bar while they are written, the mood `dim` in its
cell until it is, then the catalogue reads those files again and is saved.
And the **next track down the table with no mood** opens, chosen and
scrolled to, and plays if a track was playing: a new month is gone through
by ear, a number and Enter per track, the list as sorted and filtered (a
month's view, say); Space still pauses and plays while a cell is open. Enter on something that is not a mood (`vi`, `iiv`)
leaves it open, `hot`; Enter on nothing, **Esc** or **a click anywhere
else** closes it with nothing written. The mood it already has, typed
again, writes nothing and moves on. A file not written is said in the bar
(`N moods not written`, the files and why on hover), its mood as before.

The player reads a track's file whole into memory and plays it from there,
so the file is never held open while it plays and its tag can be written
meanwhile -- Windows will not replace a file another program has open. If
something else holds it a moment (OneDrive syncing it), the write tries
again for ten seconds before it says so.

### The store

From 2026-12-06 the library is one copy per track, filed

```
<Album artist>/<Album>/<NN> - <Title>.mp3
<Album artist>/<Title>.mp3            no album (no number either)
```

the album artist, else the first artist (split at "," and ";", never "/"
or "&"); an album artist of three names or more, "VA" or "Various", is
`Various Artists`; a mood code as the album tag counts as no album (a folder
"ii" would read as a mood folder). Names are cleaned for Windows (no
`<>:"/\|?*`, no leading dot, no trailing dot or space, no zero-width
characters) and kept short enough for its 260-character paths. New
purchases go into `_inbox/` first.

### The inbox

New purchases land in `tracks/_inbox/`, in any folders (the user: "I will
always have to buy both BC and BP tracks"); a Bandcamp zip is unpacked
there first. LIBRARY's **inbox** view shows them, grouped:

| group | what it is | what to do |
|---|---|---|
| ready | a month, and a name to file it by | **file** |
| month to type | in no month playlist, or found by its title alone (*likely*) | type its month |
| tags to fix | no artist or title tag | tag it, rescan |
| filed already | its audio is in the store already: a second download | delete it by hand |

**Typing a month** (2026-12-12, the user: "type the month like a mood"): a
click on a track's month opens it like a mood cell, with what it has --
or the month found, *likely* too -- selected, so Enter takes it. Typed as
`2026-12`, `26-12` or `2612`; Enter writes it as TREKK_MONTH into every copy
(the same queue as moods, `write N` in the bar) and the next track down
with no month, nor one found for sure, opens. Anything not a month (2613)
stays open, `hot`. Any track's month can be typed, filed or not.

What filing does to each ready track, as TRACK shows it before (`to`,
`writes`, both `accent2`: made by crate, not yet written):

1. **writes** TREKK_MONTH (the month found, where it carries none),
   TREKK_SHELF A (where it carries none), and the label tag only where the
   file has none and `tracks_data/labels.py` is *sure* of it, not a
   self-release -- a *likely* label is shown, never written. A Beatport
   file carries its own (TPUB). Every write by `write_fields`.
2. **moves** it into the store by the store's rule ("The store"), into the
   artist's and album's folders where the store has them (case aside),
   named by its title tidied ("Tidying names" -- the tags are tidied by the
   read that follows, logged and undoable as always); a name taken gets
   ` (2)`; a file found where it would go is left in the inbox, said.
3. a folder in `_inbox/` the moves empty is taken away; nothing else is
   deleted -- a second download, a cover, a zip stay. Then the library is
   read again.

The **file N** button under the view does it, `file k of n` in the bar;
`N to unzip` lists the zips. `crate intake CATALOGUE` prints the same plan
-- each track's group, from, to, month and whence, label or why none, what
it writes -- and `--go` files the ready ones and reads the library again.

On a scratch copy of 12 library-copy files (2 in the store, 10 in an
`_inbox/` of Bandcamp and Beatport files, one a second download of a filed
track) and a zip: 8 ready,
1 month to type (La Poêle, in no playlist), 1 filed already; filed 8 with
no problem, into the store's own `Otawanta/Everybody Moved/` and
`Eva Lansberg/DAY EP/`; the label written for the 5 `labels.py` is sure of,
not for Positiver's *likely* one; ffprobe reads the month, shelf and
publisher back, and the audio decodes the same (MD5) as the original.
`tests/test_intake.cpp` and `tests/test_mood.cpp` (7: a month typed, an
inbox track typed and filed through the window).

Getting there is a one-off, so it is a script and not part of crate:
`tracks_data/reorganise.py SOURCE DEST [--go]`, ONE file that needs only
Python and mutagen (the user: "an individual python script I can download
and run"). It builds the store as a NEW folder, reading the old one only,
and moves month, shelf and mood out of the folders into each file. In an
ID3v2 tag it copies every frame byte for byte and adds the fields (mutagen
merged a tagger's duplicate frames and copied ID3v1 into ID3v2 when it
rebuilt the tag, so it only reads); a FLAC's comment is mutagen's. Each copy
is checked against its original before it is placed. On the library copy:
380 tracks into 267 artist folders, 380 of 380 checked -- and crate's own
scan of the result agrees on all 380 (audio, every other tag, the fields,
month, shelf and mood).

### The stick

The stick is no longer a copy of the library's folders but, the user's
words, "a transient construction of a cross section of my library": a
PROFILE written onto a drive. The built-in one, `everything`, is every
month and both shelves:

```
<shelf>/<YYYY>/<YY-MM>/<mood>/<Artist> - <Title>.mp3      A/2026/26-06/ii/Abo - Hold Up.mp3
```

no number in the name (a CDJ lists a folder by name); a track with no mood
in `x unknown` (after `v`); a clash numbered `(2)`; names safe on FAT32. A
profile is a small file, `tracks_data/sticks/NAME.toml` (copy
`everything.toml`; or a `sticks/` folder beside the catalogue): which
months (or the latest N), shelves and moods, the folders and the file name
as templates. crate lists every profile it finds.

A build is planned first, against what is on the stick: add (new), update
(changed in the library), take off, keep, stale, in the way, not placed --
nothing is written until `build`. Three ways to sync:
- **add**: write what is new or changed; take nothing off (a track whose
  mood changed is then there twice, its old copy *stale*);
- **match**: the stick exactly the profile -- also takes off what crate
  wrote that the profile no longer holds;
- **fresh**: takes off everything crate wrote, then writes it all again.

crate keeps a list of what it wrote, `crate-stick.json` at the stick's root,
and **only ever replaces or takes off a file on that list**: anything else on
the stick is left, and a file crate did not write where a track should go
keeps that track off ("in the way"). Each file is written beside its place
and renamed in, the list saved as it goes, so a stop or a pulled stick
leaves only whole files. It refuses a stick inside the library (or the
library inside the stick), and one without room. The library is only read.

Tested (`tests/test_stick.cpp`, 38 checks) and on the library copy: 380
files, 6.3 GB, onto a FAT32 volume (a disk image on the Mac) -- every name
taken, every copy byte-identical, a second plan keeping all 380. Not yet on
a real stick in a CDJ.

### The player

Along the window's foot, under every tab (2026-12-06; the user: "a standard
playback tile at the bottom with all the usual features of a music
programme"): previous, play/pause and next; the track with its mood, tempo
and month (a click finds it in the table); the time; the volume; and under
them the track's overview, coloured by frequency as DJ software draws one
-- lows red, mids green, highs blue -- to click or drag on. Double-click a
track or press Enter to play it, Space to pause. Previous and next follow
the list it was played from, as it stood then; at a track's end the next
one plays. Previous in a track's first 3 seconds goes back a track, else to
its start.

It plays to the system's **default output**, as Windows Media Player and
Spotify do: the speaker in the taskbar, followed when it is switched there
(miniaudio moves a default-device stream itself). The volume is crate's
own, a cube of the fader's travel (half way, -18 dB).

How (`src/player.*`): a file is read whole into memory by a worker, so a
track OneDrive keeps online comes down without stalling the window, and the
file is not held open while it plays (a mood can be typed into it, "Typing
a mood" above). An MP3 is opened with
a seek table (5-10 ms), without which a seek near the end of a long track
took 240 ms -- miniaudio decodes from the start -- and with which it takes
0.1 ms, so a seek is made in the audio callback itself between a 6 ms fade
out and in. A pause fades, then stops the device: an open stream keeps a
laptop awake. A track change stops the device, swaps the decoder, and
starts it again at the new file's rate; the system converts it. The
overview is read beside it, the whole file decoded once.

Tested (`tests/test_player.cpp`, 34 checks, the callback driven by hand on
WAVs whose every sample says where it is): a load lands where asked; the
samples played are the file's, after the fade; a seek fades out, moves and
fades in with no click; the volume; a pause holds; the end is told once; a
newer load beats an older; a missing file is said. On the Mac's own output
(silent, volume 0) it opened, played in real time, paused, moved, changed
track and ended. Not yet heard on the laptop.

### Build

```
cmake -S . -B build && cmake --build build
# Windows, cross-built on the Mac (mingw-w64, as precession's and scenelab's):
cmake -S . -B build-win \
      -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake
tools/make_dist.sh     # both, then dist/crate.app and dist/crate-windows.zip
```

On the Mac, `dist/crate.app` is the window to double-click (2026-12-12),
with crate's icon: it keeps its catalogue beside itself (`dist/crate.json`)
and finds `tracks_data/` by walking up to the repo, so keep it there and drag
it to the Dock. It never writes or moves a file under
`software/tactus/train/` (the library copy tactus trains on), whatever it is
pointed at.

On Windows `crate.exe` is a windowed program (the user, 2026-12-12: "just
a normal window"): no console opens with it, and the commands, which still
run, print nowhere -- they are the Mac's. Why the window cannot open is said
in a message box. `-DCRATE_WINDOW=OFF` builds the command without the window
(and as a console program);
`-DCRATE_TEMPO=OFF` builds it without tactus and miniaudio (no tempos).
TagLib (`third_party/taglib-2.3.2/`) is always built in.

`scan` reads every audio file under ROOT -- its tags, its length, and its
**identity**, the SHA-1 of its stored audio, which retagging never changes --
folds the copies into tracks (the same audio, or the same artist, title and
length), and writes the catalogue (default `crate.json`) and a report: files
it could not read, the same audio filed twice, one track bought twice in
different audio, a comment's mood against its mood folder, a mood code where
the album belongs, untagged and mood-less tracks. Run again with the same
catalogue, it reads only the files that changed.

It replaces the user's own C# organiser (`_archive/metadata_manipulator_form/`)
and is the library tool `admin/discovery_plan.md` B planned.
`tracks_data/library_index.py` is its read half, already running.

*crate* is a working name, after the record crate: the catalogue makes crates,
and the files stay where they are.
