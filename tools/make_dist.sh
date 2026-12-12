#!/bin/bash
# tools/make_dist.sh -- crate for the Windows laptop, where the library is,
# built on the Mac (as scenelab's), and for the Mac:
#
#   dist/crate.app            the Mac's window, crate.json beside it
#   dist/crate-windows/       crate.exe (mingw-w64, static: no DLLs but
#                             Windows' own), fonts/, README.txt
#   dist/crate-windows.zip    the same, to copy over
#
# Builds the Mac's too, first, so both are always from the same source.
# Needs the two build folders configured (README.md, "Build").
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
dist="$here/dist"

cmake --build "$here/build" -j8 >/dev/null
cmake --build "$here/build-win" -j8 >/dev/null

# ── the Mac: crate.app ─────────────────────────────────────────────────
# A window alone, as on Windows (2026-12-12, the user: "they also are
# supposed to be designed as contained windows on mac and Windows"). The
# program itself is Contents/MacOS/crate, so the Dock shows the .app's
# icon for it. It keeps crate.json BESIDE the .app
# (dist/crate.json, src/main.cpp), and finds tracks_data/ by walking up to
# the repo it sits in: keep it inside one, and drag it to the Dock from here.
# It never writes into tactus's training copy (read_only(), src/tagwrite.*).
mac="$dist/crate.app/Contents"
rm -rf "$dist/crate.app"
mkdir -p "$mac/MacOS" "$mac/Resources"
cp "$here/build/crate" "$mac/MacOS/crate"
cp "$here/icon/crate.icns" "$mac/Resources/"
cat > "$mac/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleName</key><string>crate</string>
  <key>CFBundleIdentifier</key><string>com.trekk.crate</string>
  <key>CFBundleExecutable</key><string>crate</string>
  <key>CFBundleIconFile</key><string>crate</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleVersion</key><string>0.1</string>
  <key>NSHighResolutionCapable</key><true/>
</dict>
</plist>
PLIST
# sealed as a bundle (ad-hoc, as the linker signs the program alone):
# otherwise its signature asks for resources the bundle does not seal
codesign --force --sign - "$dist/crate.app" 2>/dev/null
lsreg=/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister
[ -x "$lsreg" ] && "$lsreg" -f "$dist/crate.app" 2>/dev/null || true

win="$dist/crate-windows"
rm -rf "$win" "$dist/crate-windows.zip"
mkdir -p "$win/fonts"
x86_64-w64-mingw32-strip -o "$win/crate.exe" "$here/build-win/crate.exe"
cp "$here/../precession/app/third_party/fonts/"*.ttf "$win/fonts/"
printf '%s\r\n' \
  "crate: the DJ library -- every track once, its copies folded, its moods, months and shelves as views --" \
  "and the CDJ stick built from it. It writes its catalogue (crate.json), COPIES onto a stick when you" \
  "build one, and into your audio files two things: a mood typed and Enter, and the names -- tidied" \
  "by itself each time it reads the library (CHECKS > names tidied lists them; undo puts any back)." \
  "" \
  "Double-click crate.exe (Windows asks once for an unsigned program: More info, then Run anyway)." \
  "Drop the library's folder (tracks) on the window: it reads every file and keeps the catalogue in" \
  "crate.json beside the program. Next time it opens with it; rescan reads only what changed." \
  "" \
  "  LIBRARY   the tracks by mood, month or shelf; click a column to sort, type in filter to narrow." \
  "            Click a track's mood to type one (i-v): Enter writes it into the file (TREKK_MOOD) and" \
  "            opens the next track down with no mood -- playing it, if one was playing. Esc, or a" \
  "            click anywhere else, closes it with nothing written. Space still pauses meanwhile." \
  "            The inbox view: new purchases in tracks\\_inbox -- ready, month to type, tags to fix," \
  "            filed already. Click a month to type it (2612 = 2026-12), Enter writes it. TRACK shows" \
  "            where each will go and what is written; file N writes them and moves them into the" \
  "            library, then reads it again. Unzip Bandcamp downloads first; nothing is deleted." \
  "  CHECKS    what is worth a look: copies, a track bought twice, a mood comment against its folder," \
  "            a BPM tag off the tempo tactus counts, no BPM tag..." \
  "            names tidied: each title down to the track's own name (an artist in front moved into" \
  "            the artist tag; catalogue numbers, (Original Mix) and the like off), each file renamed" \
  "            to match -- done by itself after every read (a drop, rescan), newest first, tidied N" \
  "            in the bar. undo puts the rows shown back (type in filter for one) and keeps them as" \
  "            they are: crate never tidies them again. names to tidy: what a read left (the track" \
  "            playing then -- the next rescan takes it); tidy writes them now." \
  "  PLAYER    along the bottom, under every tab: double-click a track (or Enter) to play it, Space to" \
  "            pause; previous and next follow the list you played from; click or drag on the overview" \
  "            to move. It plays to Windows' default output -- the speaker in the taskbar -- and follows" \
  "            it when you switch there. Click the track's name to find it in the table." \
  "  STICK     the CDJ stick: pick a profile (everything: shelf\\year\\month\\mood\\Artist - Title.mp3)," \
  "            add / match / fresh, and the stick; the plan shows what a build would do, nothing is" \
  "            written until build. Only files crate wrote (crate-stick.json on the stick) are ever" \
  "            replaced or taken off. More profiles: tracks_data\\sticks\\NAME.toml in the repo (copy" \
  "            everything.toml), or a sticks folder beside crate.exe. Eject the stick before pulling it." \
  "" \
  "Once it has read the library it counts every track's tempo with tactus, in the background, a few" \
  "at a time (tempo N of M at the top; a first run takes a while, after that only new tracks)." \
  "The bpm column shows the tag, red where it is off; dim, the counted tempo where there is no tag." \
  "" \
  "A Bandcamp download names no label. Drop labels.json (the repo's tracks_data/labels.json) on the" \
  "window once: the label column then shows, dim, the label looked up for each Bandcamp track -- how" \
  "sure on hover. crate keeps a copy beside crate.json and finds it there from then on." \
  "" \
  "Every heading explains itself on hover. crate.exe is a normal window: no console opens with it." \
  "(Its commands -- crate scan, tidy, intake, stick ... -- are run on the Mac; on Windows they" \
  "still run, but their text goes nowhere.)" > "$win/README.txt"
(cd "$dist" && zip -qr crate-windows.zip crate-windows)
echo "built: $dist/crate.app, $dist/crate-windows.zip ($(du -h "$dist/crate-windows.zip" | cut -f1))"
