# crate -- plan

Design notes, 2026-12-05. Nothing is built.

## The idea

The logic lives above the tracks. A track is a file stored once. How it is
organised is data in a catalogue: which mood, which month it was found, which
genre, which crates it is in. Organising is then an edit to the catalogue,
never a copy. A duplicate can't arise, because the same audio is recognised
whatever it is called. (The user, 2026-12-05.)

## Where it comes from

**1. The user's C# organiser** (`_archive/metadata_manipulator_form/`,
WinForms + TagLibSharp, Windows only). Pick a folder, then one of three
actions:

- **Rename and organise by artist and album.**
  - The artist tag is split on `,` `/` `;` into separate artists (shops join
    them with commas) and written back.
  - The file moves to `FirstArtist/Album/NN - Title.mp3`.
- **Organise by BPM.** The file is copied into `BPM Sorted/<range>/`, using the
  BPM tag. The ranges:
  - under 120, 121-124, 125-127, 128-132, 133-140, 141-150, 151-165, 166-180,
    above 180;
  - Unknown, where the tag is empty.
- **Organise by mood comment.** The file is copied into `Mood/<code>/` when
  the whole Comment is one of i, ii, iii, iv, v, vi, cri-crv, and into
  `Mood/Unknown/` otherwise.

What it teaches:

- **The copy-per-view model is where the library's duplicates come from.**
  The index of 2026-09-20 (`tracks_data/library.json`) counts 381 tracks in
  717 files. 336 tracks are stored twice: once by artist and album, once
  under `Mood/`.
- **A sort by tag is only as good as the tag.** 157 of the 381 carry a BPM;
  key and label are on the same 157.
- **What it never handled:**
  - a name collision (a move onto an existing file fails);
  - characters Windows or FAT32 refuse in a title;
  - files below the chosen folder (the rename looks at the top level only);
  - a log or an undo.

**2. The library tool in `admin/discovery_plan.md` B** (2026-09-14), planned
and never built:
- the inbox, with Bandcamp zips unpacked;
- each file matched to its discovery record, which gives the month it was
  found;
- missing tags filled in;
- the mood asked;
- the file filed;
- the CDJ stick made.

That plan is this program's job list.

**3. `tracks_data/library_index.py`**, the read half, already built:
- It folds copies into tracks: by content (size and a hash of the head and
  tail), then by artist, title and duration.
- It takes the mood only when the whole Comment is a code, and from the folder
  only where the Comment is empty.

## How it works

- **One copy of each track**, in one fixed layout, so a file can still be found
  by hand without the program. The layout is not for browsing; the views
  are.
- **Identity by sound, not by name.** The key is a hash of the audio, never
  the tags. As built (2026-12-05) it hashes the audio as STORED -- an MP3's
  frames, a FLAC's frames, a WAV's samples -- not the decoded sound
  `pilot.py` hashes: the same answer on the Mac and Windows (two MP3
  decoders may round differently), and no decoder needed. On the 61 pilot
  files it folds the same 30 copies, 12 of them retagged. A retag keeps the
  hash; a re-download or re-encode does not, and is joined by artist, title
  and length (to 2 s) instead.
- **The catalogue is one text file in git** (`tracks_data/`), one entry per
  track:
  - its file and audio id;
  - its facts;
  - its mood, the month it was found, where it was bought;
  - its crates.

  Every change has history. The Mac and the laptop share it as they share
  everything else.
- **Views are computed**: mood, month, genre (A - House / B - Minimal), BPM
  range, key, a gig's crate. They are shown in the window. They become folders
  only where a device needs folders: the CDJ stick, which is built fresh from
  them.
- **The file stays self-describing.** What the players read is written into
  the tags whenever the catalogue changes: artist, title, album, BPM, key, and
  the mood in the Comment as now. A file copied anywhere still says what it is,
  and the catalogue can always be rebuilt from the files. The catalogue is the
  authority; the tags follow it.
- **No links instead of copies.** Hard links or shortcuts would fake folders
  without copies, but OneDrive (which backs up the library) does not keep hard
  links, and CDJs do not follow them.

## What it does (first sketch)

1. **Inbox.** Read a purchase folder; unpack Bandcamp's zips.
2. **Recognise.** If the audio is already owned, the file is a duplicate caught
   at the door, not a second track.
3. **Propose tags.**
   - Split artists the way each shop joins them (the C# tool's `,` `/` `;`,
     done per shop).
   - Fill gaps from the discovery records (SoundCloud month logs, Bandcamp
     pages): the month it was found, the label.
4. **Mood.** One key per track. If the phone's review already gave a mood, it
   is filled in.
5. **Measure** BPM, and perhaps key, rather than trusting the tag: Beat This!
   now, tactus later. 224 tracks have no BPM tag. The beat grid could be kept
   too, and every new purchase becomes tactus training data.
6. **Preview, then apply.** One table of every change. It never overwrites,
   logs every move and tag write, and can undo.
7. **The stick.**
   - folders from the chosen views (today `YYYY/YY-MM/<mood>/`);
   - FAT32-safe names;
   - files written in sorted order;
   - a collision gets the artist appended;
   - a track with no mood goes to `unknown/`.
8. **Checks**, catalogue against files:
   - a file missing or moved;
   - a mood tag that disagrees with the catalogue;
   - a mood numeral in the album tag (two such tracks found 2026-12-05,
     filing errors);
   - empty tags.

**Moving the library over.** The existing library's 336 second copies fold
into one. This is a dry run first. The `Mood/` copies are removed only once
the stick builds from views. Deleting is gated on its own terms
(CLAUDE.md, "How automation is built here").

## How it is built

- **The suite's way:** C++17 and CMake; a Dear ImGui window on `shared/look`
  and `precession/app/DESIGN.md`. Mac and Windows: the Windows build is
  cross-compiled from the Mac with mingw.
- **Tags: TagLib**, the standard C++ tag library (MP3, FLAC, WAV, AIFF, M4A).
  It would be vendored as source; **ask before adding it**. It writes ID3v2.3
  by default, which older CDJs read most reliably.
- **Decoding for the audio id: miniaudio**, already vendored (MP3, FLAC, WAV;
  the library is 376 MP3 and 5 WAV).

## Open questions, the user's

**Answered 2026-12-06** (the user's words in quotes):
1. The name: crate stays, "fine for now".
2. Purchases land in the laptop's Downloads folder at first. Where the files
   then live, and how `tracks/` is organised now that the folders no longer
   organise anything: the user asked for a proposal -- OPEN.
3. Month is "obviously important for actual performance, for finding the
   most recent purchases easily", but it "could then be a stick function
   instead now": the store need not be laid out by month.
4. The stick: "mood within month for performance"; it does not need the
   artist/album path.
5. `vi` and `cri`-`crv`: "not used anymore, leave it out".
6. The `Mood/` copies go "as soon as the folders are reorganised properly".

Then, the same day: the store is `tracks/<Artist>/<Album>/` by album artist
("sounds fine"); downloads arrive in different folders by site, so the user
drops everything into an inbox inside `tracks/` and crate files from there;
the shelf (A - House / B - Minimal) is kept as a field and a view; TagLib
"yes", once explained again. The month goes into a tag of crate's own as
well as the catalogue.

**The mood, the user's idea (2026-12-06).** It moves out of the Comment into
crate's own field, TREKK_MOOD ("we don't have to rely on comment anymore"):
the existing moods are carried over from the Comment. At intake a new
track's mood comes one of two ways:
- **from the trekk app**, if the month's tracks were already reviewed there
  (in the car): crate reads the review answers (`tracks_data/review/`) and
  writes them -- the fast way. The answers are about SoundCloud tracks, so a
  purchase is matched to one by artist and title;
- **call and response in crate**: it steps through the inbox, plays each
  track in a playback tile, asks the mood, and writes it as it is given.
Settled the same day, the user: "let's switch now and remove Comments so
we know it fully works as we want it to". crate and `library_index.py` take
TREKK_MOOD first, the Comment only for a file without one, then a mood
folder; and `tracks_data/clear_comment_moods.py` (one file, Python alone)
takes the mood out of the Comments in place, wherever the whole Comment is
the same code as the file's TREKK_MOOD -- ID3v2 frames, the ID3v1 comment
field, a FLAC's COMMENT -- each file changed as a copy, checked byte for
byte against the original, then put back with its date.

TagLib is vendored (2026-12-06, `third_party/`), and writing proven on
copies: `crate trywrite`, 380 of 380 library-copy files.

**The reorganisation is a script, the user's call (2026-12-06):** "should I
just create a full copy of tracks and reorganise it fully in the format we
want it in going forward? ... that can instead be the function of a simple
script so we are not baking in functionality to the programme". So
`tracks_data/reorganise.py` builds the store once, as a new folder beside
the old -- one file needing only Python and mutagen, the user's ask ("an
individual python script I can download and run") -- and crate starts from
the result: its intake files new purchases
by the same layout (README, "The store"). The month, shelf and mood the
old folders held go into each file (TREKK_MONTH, TREKK_SHELF, TREKK_MOOD);
the Comments' copies of the mood were cleared afterwards (above).

**The stick, and the shelves: the user's answers (2026-12-06).** The stick
is no longer a copy of the filesystem but "a transient construction of a
cross section of my library": a PROFILE (what goes on, the layout, the
names, how it syncs) built onto it, and more than one profile can exist
("more control over config rules to create custom stick states"). The first:
- every month ("you never know when you might suddenly be playing");
- `<shelf>\YYYY\YY-MM\<mood>\Artist - Title.mp3`, the shelf at the top
  as the old folders had it -- NO number ("just leave the number off"):
  a CDJ lists a folder by name, and release numbers would group the 01s;
- a track with no mood in `x unknown` (sorting after `v`), in each month
  that has one. Most are an EP's other tracks, bought for one; no "pass"
  answer at intake ("I won't do that in future");
- the shelves are just **A** (the main body) and **B** (the older minimal
  set, 2024-01 to 2025-07, none added since): "A is main B is that minimal
  folder, specific sets functionality isn't needed". The files say A or B
  since `tracks_data/rename_shelves.py` (run once on the laptop);
- the stick starts empty, then holds the last build; nothing is ever
  deleted from the catalogue. Sync modes, the user's "overwrite, or add, or
  other sync types": **add** (new and changed only), **match** (exactly
  the profile: a copy whose mood moved leaves its old folder), **fresh**
  (empty, then write all). crate keeps a list on the stick of what it wrote
  and removes only files on it; a preview before anything is written.

Also wanted: a **player tile** along the bottom, with a standard music
player's controls (it serves intake's play-and-ask too). **BUILT
2026-12-06** (the user's "go"): it plays to the system's default output,
as Windows Media Player does (the user asked how WMP does it; a device of
its own choosing is for later if ever wanted); standard controls, nothing
more "for now". README "The player".

**The stick: BUILT 2026-12-06** (the user: "you continue"): `src/stick.*`,
the STICK tab, `crate stick` -- README "The stick". Profiles are
`tracks_data/sticks/NAME.toml`, `everything` the first.

The questions as first asked:

1. The name: *crate* is a working one.
2. Where purchases land, and where it runs. The audio is on the laptop; the
   catalogue in git reaches both machines.
3. The one-copy layout: today's `Genre/YYYY/YY-MM/Artist/Album/`, or
   `Artist/Album/` with genre and month as catalogue fields.
4. The stick: mood within month as today, or other views too (BPM, crates)?
5. Are `vi` and `cri`-`crv` from the C# tool's mood list still used? The index
   treats `vi` as not a mood (2026-09-20).
6. When the laptop's `Mood/` copies go.
