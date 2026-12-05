# crate

The DJ library as **one store of tracks and a catalogue above it**. Each track
is kept once. Every way of browsing it is a view computed from the catalogue:
mood, month, genre, BPM, a gig's crate. Organising never copies a file. The
CDJ stick is built from those views.

It takes in new purchases:
- fills in and fixes their tags;
- asks the mood;
- files the one copy;
- checks the library against the catalogue.

Started 2026-12-05: the design is `docs/plan.md`. **The core is built and
reads only** (2026-12-05): it catalogues a folder and reports on it; nothing
it does writes to or moves an audio file.

```
cmake -S software/crate -B software/crate/build && cmake --build software/crate/build
ctest --test-dir software/crate/build

crate scan ROOT [--catalogue FILE] [--report FILE] [--threads N]
crate check CATALOGUE [--report FILE]
crate show FILE
```

With no command, or `crate window [CATALOGUE]`, it opens a **window** over the
catalogue (`crate.json` beside the program unless one is named): drop the
library's folder on it to read it. LIBRARY shows the tracks by a view -- all,
by mood, by month, by shelf -- sorted by any column and narrowed by the
filter, the chosen track's tags, copies and findings under the table. CHECKS
shows the report's findings by kind. `--shot DIR` draws it into PNGs instead,
every theme (how it is seen from a session with no screen).

### Build

```
cmake -S software/crate -B software/crate/build && cmake --build software/crate/build
# Windows, cross-built on the Mac (mingw-w64, as precession's and scenelab's):
cmake -S software/crate -B software/crate/build-win \
      -DCMAKE_TOOLCHAIN_FILE=../precession/core/cmake/mingw-w64.cmake
software/crate/tools/make_dist.sh     # both, then dist/crate-windows.zip
```

`-DCRATE_WINDOW=OFF` builds the command alone, with no window and no
third-party code.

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
