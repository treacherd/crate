# third_party

Vendored, as precession's are (`software/README.md`, "What the suite
shares"), so the laptop builds offline and what crate is built from is pinned
in git. Here because crate alone uses it; it moves to a shared folder if a
second program does.

## taglib-2.3.2

TagLib 2.3.2 (released 2026-09-05), fetched 2026-12-06, the user's go ("yes
go ahead with TagLib"): what crate WRITES tags with (`src/tagwrite.*`).
crate reads tags with its own reader; writing is where a file can be
damaged, and TagLib has done it for twenty years (the user's old C#
organiser used its .NET port, TagLibSharp).

`https://github.com/taglib/taglib/releases/download/v2.3.2/taglib-2.3.2.tar.gz`,
sha256 `3ca2d8afaa7f1cf7f6ed10e511ebc368bfacd6dcaa3dbfa690b89e502e8963dc`
(the release's tarball; GitHub publishes no checksum, so this records, not
verifies).

Taken, unmodified: `taglib/` (the library), the top `CMakeLists.txt` and
what it configures (`ConfigureChecks.cmake`, `config.h.cmake`, `cmake/`,
`Doxyfile.cmake`, `cmake_uninstall.cmake.in`, `taglib-config*`,
`taglib.pc.cmake`), `COPYING.LGPL`, `COPYING.MPL`, `README.md`, `AUTHORS`; and
from `3rdparty/utfcpp/` (utfcpp 4.2.0, header-only, Boost licence:
`LICENSE`) its `source/`, `LICENSE` and CMake files. Left out: `tests/`,
`examples/`, `bindings/`, `doc/`.

Licence: LGPL 2.1 or MPL 1.1, either. Free to use in crate as it is; any
change to TagLib's own files would have to be shared -- there is none.

Built (crate's `CMakeLists.txt`) static, without zlib (only for compressed
ID3 frames, which no shop writes), and without the formats crate never files
(ASF, DSF, Matroska, tracker modules, Shorten, TrueAudio); utfcpp always
this copy, never one installed on the machine. Its own targets keep their
own compiler flags.


## The window's libraries

Copied from the trekk suite's vendored set (precession's `app/third_party/`),
where they were fetched and checked; notes as recorded there. The audio
library, miniaudio, comes with tactus.

### imgui-1.91.5

Dear ImGui 1.91.5: the core sources, `imconfig.h`, the `imstb_*` headers,
`LICENSE.txt`, and the GLFW and OpenGL3 backends. MIT. **One change**
(2026-12-05): `ImFont::FindGlyph` calls `GImFontMissingGlyph(c)` (declared
in `imgui.h` above `struct ImFont`) for a character the font has no glyph
for, so the shared look can add Chinese, Japanese, Korean or a rare accent
to the atlas as it is first drawn (`look/themes.cpp`,
`fonts_pump`). 1.92's fonts load glyphs on demand themselves; moving to it
would retire this.
`https://github.com/ocornut/imgui/archive/refs/tags/v1.91.5.tar.gz`,
sha256 `2aa2d169c569368439e5d5667e0796d09ca5cc6432965ce082e516937d7db254`.

### glfw-3.4

GLFW 3.4: `src/`, `include/`, `CMake/`, `CMakeLists.txt`, `LICENSE.md` --
no docs, examples or tests (built with those off). Unmodified. zlib.
`https://github.com/glfw/glfw/releases/download/3.4/glfw-3.4.zip`,
sha256 `b5ec004b2712fd08e8861dc271428f048775200a2df719ccf575143ba749a3e9`.

### stb

`stb_image_write.h` v1.16, at nothings/stb commit `5c205738`. Public domain
(or MIT). sha256 `cbd5f0ad7a9cf4468affb36354a1d2338034f2c12473cf1a8e32053cb6914a05`.

### fonts

SIL Open Font Licence 1.1; each licence beside it.
- `IBMPlexSans-Regular.ttf` -- IBM Plex v6.4.0 (`OFL-IBMPlex.txt`),
  sha256 `975dcda37d80f038dcd143c22e33ca2d97a0cc5a929aace1c749153b0fe1afa5`
- `JetBrainsMono-Regular.ttf` -- JetBrains Mono v2.304 (`OFL-JetBrainsMono.txt`),
  sha256 `a0bf60ef0f83c5ed4d7a75d45838548b1f6873372dfac88f71804491898d138f`

Baked with Latin (Latin Extended included), Greek and Cyrillic. Other
characters (Chinese, Japanese, Korean) are not shipped: the shared look
borrows them from the machine's own fonts as they are first drawn (Mac:
Arial Unicode, Hiragino, Apple SD Gothic Neo; Windows: Segoe UI, Microsoft
YaHei/JhengHei, Yu Gothic, Meiryo, Malgun Gothic), so the zips stay small.
`look/themes.cpp` has the list.
