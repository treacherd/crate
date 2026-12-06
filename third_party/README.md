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
