# crate

The DJ library tool (working name; the user may rename it). What it is for
and how it will work: `docs/plan.md`. How to build and run: `README.md`.

## Where it stands

- **The plan: 2026-12-05**, with six questions for the user at its end
  (name, where purchases land, the layout, the stick's views, `vi` and
  `cri`-`crv`, when the `Mood/` copies go). Nothing that MOVES or WRITES a
  file is built before those are answered.
- **The core: BUILT 2026-12-05** on the dev-queue run, while the user was
  away (`admin/dev_queue.toml`, cr-core). It reads only:
  `crate scan ROOT` walks a folder, reads every file's tags, length and
  audio identity, folds the copies into tracks, and writes the catalogue
  (JSON) and a report of what is worth a look. `crate check`, `crate show`.
  Its own readers (`src/tags.*`, `src/media.*`): ID3v2.2/2.3/2.4, ID3v1,
  APE (skipped), Vorbis comments, RIFF INFO; MP3, FLAC, WAV, AIFF. M4A is
  not read yet (none in the library copy).
- **The window: BUILT 2026-12-05** (cr-window), read-only: LIBRARY (the
  tracks by view, a sortable table, the chosen track) and CHECKS; drop a
  folder to read it, `rescan` to read changes. Seen in `--shot` only; the
  Windows zip (`tools/make_dist.sh`) has never run on the laptop.
- **Tempo: BUILT 2026-12-05**, the user's go ("definitely do 1"): `crate
  tempo` and the window run tactus over every track not yet measured (the
  median beat it held, and how much of the track it held steady). 98.6%
  within half a bpm of Beat This! on 354 training tracks; 152 of 157 BPM
  tags agree on the library copy (README "Tempo"). Range 100-150
  (CMakeLists' CRATE_TEMPO_MIN/MAX). Nothing writes the BPM tag.
- **Labels: SHOWN 2026-12-05**, the user's go ("dim would be fine if no
  label is identified"): `src/labels.*` reads `tracks_data/labels.json`
  (labels.py) and gives a track with no label tag the label of the one
  purchase its album (else title) names; dim in the table, how sure on
  hover. Never written. Keep labels.py's `keys()` and labels.cpp's matching
  in step.
- **Writing tags: TagLib VENDORED 2026-12-06** (the user's go,
  `third_party/README.md`): `src/tagwrite.*` writes crate's own fields
  (TREKK_MOOD, TREKK_MONTH; the user's idea: the mood moves out of the
  Comment into TREKK_MOOD) by copy, write, check the audio, rename.
  `crate trywrite` rehearses it on copies: 380 of 380 library-copy files
  passed. `crate tag FILE TREKK_X=V` writes into a file (own fields only).
- **The store: REORGANISED BY A SCRIPT, 2026-12-06** -- the user: a one-off
  is a script, "not baking in functionality to the programme". The layout
  is README "The store"; `tracks_data/reorganise.py` builds it as a NEW
  folder from the old, ONE self-contained file (Python + mutagen; the
  user asked for a script to download and run, not crate.exe): ID3v2
  frames copied byte for byte, TXXX added, each copy checked before it is
  placed. On the library copy into the scratchpad: 380 of 380, and crate's
  scan of the result agrees on all 380; a test library of FLAC, AIFF, WAV
  and awkward MP3s (no tag, APE, no padding, ID3v2.2, unsync) too. RUN on
  the laptop 2026-12-06: the result is `tracks/` now. crate reads
  TREKK_MONTH / TREKK_SHELF before the folders.
- **The mood is TREKK_MOOD alone: 2026-12-06**, the user: "let's switch
  now and remove Comments so we know it fully works". TREKK_MOOD first,
  the Comment then a mood folder only for a file without one;
  `tracks_data/clear_comment_moods.py` takes the mood out of the Comments
  in place (ID3v2 COMM frames in place, the ID3v1 field blanked, FLAC
  COMMENT; size and date kept, so `kReader` rose to 3). On a test store of
  the library copy: 329 + 2 cleared, crate's scan the same before and after
  but for those Comments, ffmpeg's sound the same as the original files.
  Done on the laptop the same day ("Ok worked, nice").
- **The shelves are A and B: 2026-12-06**, the user: "A is main B is that
  minimal folder, specific sets functionality isn't needed".
  `tracks_data/rename_shelves.py` rewrites TREKK_SHELF in place, the same
  way (`kReader` 4). The stick's answers and the player tile: docs/plan.md,
  "The stick, and the shelves".
- **The stick: BUILT 2026-12-06** (the user: "you continue"), `src/stick.*`,
  the window's STICK tab, `crate stick`: a PROFILE (`tracks_data/sticks/`,
  `everything` built in) planned against the stick, then built -- add /
  match / fresh. README "The stick". Not yet in a CDJ: the user's first
  build is the test (TODO.md).
- **The player: BUILT 2026-12-06** (the user's "go"), `src/player.*` and
  the window's foot: the DEFAULT output, as Media Player plays to (the
  user's question, how WMP does it), followed when switched; standard
  controls only ("not for now" to more). A load is a worker's (OneDrive
  may fetch the file first); an MP3 gets a seek table, so a seek is made
  in the callback between 6 ms fades. `tests/test_player.cpp` drives the
  callback with no device; on the Mac's own output (outside the sandbox:
  inside it CoreAudio does not answer, and it says "no audio") it played,
  paused, moved, changed track and ended. Unheard on the laptop
  (TODO.md). Intake is next. **A click on the overview moved only the
  playhead on an MP3 (fixed 2026-12-13, the user's report)**: miniaudio's
  `ma_decoder_init_memory` gives an MP3 to dr_mp3's memory mode, whose seek
  table is wrong; the file, still read whole, is now read through crate's
  own callbacks (`held_read`/`held_seek`). test_player 10 checks where a
  real MP3 is heard from after a seek (the library copy's, when here).
  The user, on the laptop the same day: "fixed, works very nicely".
- **Names tidied: BUILT 2026-12-06** (the user: "all tracks should be
  called only the name of the track"; "(Original Mix)" off -- "I've never
  thought that added much in this scene"; Pattern073 is Ted Amber's, Venus
  is Unknown's; the rule in crate, "Yes exactly"): `src/names.*`, CHECKS'
  "names to tidy" and its **tidy**, `crate tidy`. README "Tidying names".
  202 of 380 tracks on the library copy (140 for "(Original Mix)" alone).
  Rehearsed on a store-shaped copy: 202 written, 193 renamed, every other
  tag the same by crate's reader and by ffprobe. Not yet run on the
  laptop's store -- the user's (TODO.md).
- **Names tidied BY ITSELF: BUILT 2026-12-06** (the user: "a programme
  that automatically corrects these on drag in"): every read in the window
  (a drop, rescan -- never an open) tidies every name to tidy, the playing
  track left for the next read; each change a line in
  `NAME.tidied.jsonl` beside the catalogue (`src/tidylog.*`); CHECKS >
  "names tidied" lists them and **undo** puts any back and keeps it
  (TREKK_NAME=kept in the file, so it holds without the log). README
  "Tidying names"; `tests/test_tidied.cpp`. Unrun on the laptop: the
  first rescan with the new zip tidies the ~202 at once (TODO.md).
- **Moods typed: BUILT 2026-12-06** (the user: "click the mood field in
  the browser, type mood tag and press enter, this writes it to TREKK_MOOD,
  then you can just go through and play the tracks as you go"; "if you
  click off the cell closes"): LIBRARY's mood cell, README "Typing a mood".
  Enter writes TREKK_MOOD into every copy in the background (a queue, a
  track at a time), each file read again into the catalogue (`reread`,
  `fold`); then the next track down the table with no mood opens, and
  plays if one was playing. The player now reads a file whole into memory,
  so the playing file is never held open (Windows would refuse the write).
  `tests/test_mood.cpp` drives the window with ImGui's own key and mouse
  events. Unused on the laptop yet (TODO.md).
- **The month found: SHOWN 2026-12-12** (the user's "Yes" to intake step
  2, the matching alone, nothing written; route 1 for this batch, moods
  typed in crate as the tracks play): `src/finds.*` reads the SoundCloud
  month playlists' store (`tracks_data/months/tracks.json`, months.py's) and
  matches each track -- the track, another version, its release, a track on
  its release (sure), the title alone (likely) -- to the earliest month it
  was found in. README "The month found". A track with no month shows it in
  `accent2`; TRACK a `found` row; `crate found`. On the library copy 247 of
  309 agree with their folder, 8 differ (7 the right track a month either
  side or bought long after), 54 not in the playlists. Written only by
  intake, below.
- **Intake: BUILT 2026-12-12** (the user: "yes build them, type the month
  like a mood"; "I will always have to buy both BC and BP tracks. Label tag
  writing is fine but only if we have reliable enough label assignment"):
  `src/intake.*`, LIBRARY's **inbox** view and its **file** button, `crate
  intake [--go]`, README "The inbox". A track in `_inbox/` with a month
  (its TREKK_MONTH, or found for sure) is filed: TREKK_MONTH, TREKK_SHELF A
  and a label labels.py is SURE of (only where the label tag is empty)
  written, then moved into the store by the store's rule, named by its
  title tidied. No month: typed in its month cell, as a mood is (same write
  queue). A second download, a zip, a track with no tags wait, said.
  Rehearsed on a scratch copy of library-copy files (8 filed, the audio the
  same); `tests/test_intake.cpp`, `tests/test_mood.cpp` 7. Unrun on the
  laptop: the user's first batch of new purchases is the test (TODO.md).
- **A windowed program on Windows: 2026-12-12** (the user: "it's not
  necessarily going to be used like that, just a normal window"): no
  console opens with crate.exe; the commands still run there, printing
  nowhere -- they are the Mac's. Why the window cannot open, in a message
  box. **The icon: CHOSEN 2026-12-12** (`icon/make_icons.py`, precession's
  way: a fine pixel grid, cream, brand orange, black): e, an orange disc
  with the play triangle cut out over a waveform -- the user: "e is
  probably the one, with the play triangle moved slightly to the left in
  the circle so it's actually centred" (its centroid on the disc's
  centre). `--final` writes `icon/crate.ico` (tracked), which
  `src/crate.rc` puts in crate.exe: Explorer, the taskbar, the title bar.
  `crate.icns` needs iconutil outside the sandbox (written 2026-12-12).
- **crate.app on the Mac: BUILT 2026-12-12** (the user: "convert the others
  to proper Mac apps"), `tools/make_dist.sh`: the program itself in
  Contents/MacOS (the Dock shows its icon), sealed ad-hoc; crate.json
  beside the .app (`dist/`), never in the bundle. With it, a GUARD: nothing
  under `software/tactus/train/` is written or moved (`read_only()`,
  `write_fields` and `rename_retrying`; test_intake 8) -- a drop of the
  library copy was a double-click away, and every read tidies names.
- **Defender (2026-12-12)**: the user's laptop flagged crate.exe as
  `Behavior:Win32/DefenseEvasion.A!ml` -- a machine-learning guess at what
  an unsigned, never-seen program did, not a known virus. crate starts no
  other program; see TODO.md for what was done about it.
- **Checked against `tracks_data/library_index.py`** on the library copy in
  `software/tactus/train/data/tracks/` (380 files, 4 s on 8 threads): the
  mood agrees on every track; tags agree, but for crate trimming each
  artist name and NOT joining ID3v1's cut-off copy of the comment onto
  ID3v2's (the Python does, on 20 tracks); lengths within 0.1 s. And on
  the pilot folder `software/tactus/train/26-06/`: 61 files -> 31 tracks,
  as the decoded-audio hash found.

## Rules

- **Nothing writes to one of the user's audio files, or moves one, until
  the user says go** for that step (docs/plan.md); TagLib is agreed
  (2026-12-06). What crate may write is `tagwrite.cpp`'s `writable()`: its
  own TREKK_ fields, the title and artist (2026-12-06, for tidying
  names), and the label (2026-12-12, for intake: only a label labels.py is
  SURE of, not a self-release, into a file with none -- never a likely one)
  -- widen it only on the user's word. A month typed is written on Enter
  alone, as a mood. Intake moves only files in `_inbox/` that are ready
  (a month, a name), never over a file, and deletes nothing but a folder
  in `_inbox/` its moves left empty (the user's go, 2026-12-12). A mood typed in LIBRARY is
  written on Enter alone (the user's go, 2026-12-06), never on a click off. Names are tidied on every
  read (the user's go, 2026-12-06), each change logged, never a track kept as it is (TREKK_NAME=kept).
  A rename is tidy's (and its undo's), only of a file carrying the store's name for its old
  title -- and intake's, out of `_inbox/` into the store. The reorganisation writes only into its NEW folder's
  copies, and never moves or deletes the old. Every tag write goes through `write_fields` (copy, write,
  check the audio, rename) -- never TagLib on an original directly. The library copy under
  `software/tactus/train/data/tracks/` is READ ONLY in any case (and
  guarded in code since 2026-12-12: `read_only()`): tactus's
  training reads it.
- **A track's identity is the SHA-1 of its stored audio** (MP3 frames,
  FLAC frames, WAV/AIFF sample data), not of the decoded sound: the same
  answer on any machine, no decoder needed. Retagging never changes it; a
  re-encode does, and is joined by artist + title + length (2 s) instead.
- **The mood rule is library_index.py's**: the whole comment is one code
  i-v; `vi` is known and no mood; a code inside longer text is only a
  "maybe"; TREKK_MOOD answers first, the comment and then a mood folder
  only for a file without one (2026-12-06). Change both together, or
  neither. A file crate writes a mood into gets TREKK_MOOD, never a
  Comment.
- **Raise `kReader` (src/catalogue.hpp) whenever a reader finds something
  new**: a rescan keeps an unchanged file's old reading otherwise. **Raise
  `kTempoBy` (src/tempo.hpp) whenever the tempo is counted differently**:
  a tempo is kept by audio across rescans and readers otherwise.
- **The stick: only files on its `crate-stick.json` are ever replaced or
  taken off**, never anything else on the drive; never inside the library.
  A stick's copies are the library's bytes -- no tag is written on a stick.
- Catalogues and reports from runs go in `build/` (ignored), never in git,
  until the plan's question 2 says where the real one lives.
- **See the window with `--shot`**: `build/crate window build/library.json
  --shot build/shots` (scan the library copy into `build/library.json`
  first), then read the PNGs. The window follows
  `../precession/app/DESIGN.md` with `../shared/look/kit.hpp`, as scenelab's
  does; its entry is in DESIGN.md's Applied. After a change, rebuild the
  zip (`tools/make_dist.sh`): the library is on the Windows laptop.
- **The player in a session**: `--shot` draws it playing, with no device.
  The real output answers only outside the sandbox (inside it CoreAudio is
  miniaudio's silent stand-in, and the player says "no audio"); test it at
  volume 0 -- the Mac's default output may be the rig's monitors.
