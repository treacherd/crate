# crate -- the DJ library as one store of tracks and a catalogue above it
# (docs/plan.md). C++17, the suite's way (software/README.md, "What the suite
# shares"):
#
#   cmake -S . -B build && cmake --build build
#   ctest --test-dir build
#
# The core reads tags by its own reader (src/tags.*) and each track's
# identity by hashing its compressed audio (src/media.*). Tags are WRITTEN by
# TagLib (third_party/, the user's go 2026-12-06): src/tagwrite.*.
cmake_minimum_required(VERSION 3.28)  # FetchContent ... EXCLUDE_FROM_ALL
project(crate C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
# warnings for crate's own code only, not the third-party code the window takes
if(MSVC)
  set(CRATE_WARNINGS /W4 /utf-8)
else()
  set(CRATE_WARNINGS -Wall -Wextra)
endif()

add_library(crate_core STATIC
  src/sha1.cpp
  src/json.cpp
  src/labels.cpp
  src/finds.cpp
  src/intake.cpp
  src/text.cpp
  src/tags.cpp
  src/media.cpp
  src/catalogue.cpp
  src/checks.cpp
  src/tempo.cpp
  src/tagwrite.cpp
  src/names.cpp
  src/tidylog.cpp
  src/stick.cpp
  src/player.cpp)
target_include_directories(crate_core PUBLIC src)
find_package(Threads REQUIRED)
target_link_libraries(crate_core PUBLIC Threads::Threads)
# Unicode normalisation (text.hpp nfc()): the systems' own
if(WIN32)
  target_link_libraries(crate_core PUBLIC normaliz)
elseif(APPLE)
  target_link_libraries(crate_core PUBLIC "-framework CoreFoundation")
endif()

# ── writing tags (src/tagwrite.*): TagLib 2.3.2, vendored (third_party/
#    README.md), static, built with the formats crate files -- MP3, FLAC,
#    WAV/AIFF, M4A -- and its helper utfcpp from the copy beside it, never a
#    system one. Its own targets keep their own flags ──
set(TAGLIB_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/taglib-2.3.2)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(BUILD_BINDINGS OFF CACHE BOOL "" FORCE)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(WITH_ZLIB OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)  # TagLib's own tests (crate's are enable_testing() below)
foreach(f ASF DSF MATROSKA MOD SHORTEN TRUEAUDIO)
  set(WITH_${f} OFF CACHE BOOL "" FORCE)
endforeach()
set(CMAKE_DISABLE_FIND_PACKAGE_utf8cpp TRUE)
set(utf8cpp_INCLUDE_DIR ${TAGLIB_DIR}/3rdparty/utfcpp/source CACHE PATH "" FORCE)
add_subdirectory(${TAGLIB_DIR} taglib EXCLUDE_FROM_ALL)
# the headers include each other by bare name, as TagLib installs them
set(TAGLIB_INCLUDES ${CMAKE_CURRENT_BINARY_DIR}/taglib)
foreach(d . toolkit mpeg mpeg/id3v2 mpeg/id3v2/frames mpeg/id3v1 ape flac ogg ogg/xiph
          riff riff/wav riff/aiff mp4)
  list(APPEND TAGLIB_INCLUDES ${TAGLIB_DIR}/taglib/${d})
endforeach()
target_include_directories(crate_core SYSTEM PRIVATE ${TAGLIB_INCLUDES})
target_link_libraries(crate_core PUBLIC tag)

# ── the tempo (src/tempo.*): tactus, the suite's beat detector, follows each
#    track's beat (`crate tempo`); its miniaudio (tactus's copy) decodes
#    the files. Off, crate builds without either and measures no tempo.
#    tactus is its own repository, fetched at configure time; to build
#    against a local copy instead: -DFETCHCONTENT_SOURCE_DIR_TACTUS=<path> ──
option(CRATE_TEMPO "measure tempos with tactus" ON)
if(CRATE_TEMPO)
  include(FetchContent)
  FetchContent_Declare(tactus
    GIT_REPOSITORY https://github.com/treacherd/tactus.git
    GIT_TAG main
    GIT_SHALLOW TRUE
    EXCLUDE_FROM_ALL)
  FetchContent_MakeAvailable(tactus)
  if(NOT TARGET tactus_miniaudio)
    message(FATAL_ERROR "crate's tempo needs miniaudio: tactus did not find it (TACTUS_MINIAUDIO_DIR), "
                        "or build with -DCRATE_TEMPO=OFF")
  endif()
  target_link_libraries(crate_core PUBLIC tactus_core tactus_miniaudio)
  # the tempos crate looks between: wider than tactus's own 118-132 (README, "Tempo").
  # CRATE_AUDIO: the same miniaudio plays a track (src/player.*)
  target_compile_definitions(crate_core PUBLIC CRATE_TEMPO CRATE_AUDIO CRATE_TEMPO_MIN=100 CRATE_TEMPO_MAX=150)
endif()

add_executable(crate src/main.cpp)
target_link_libraries(crate PRIVATE crate_core)

# ── the window (src/app.*, src/window.*): on by default; off, crate is the
#    command alone. Its third-party code is precession's copy and the look
#    is look/ (the trekk suite's shared look, copied in) ──
option(CRATE_WINDOW "build crate's window" ON)
if(CRATE_WINDOW)
  set(LOOK ${CMAKE_CURRENT_SOURCE_DIR}/look)
  set(THIRD ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
  set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
  set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
  add_subdirectory(${THIRD}/glfw-3.4 glfw EXCLUDE_FROM_ALL)
  set(IMGUI ${THIRD}/imgui-1.91.5)
  add_library(crate_imgui STATIC
    ${IMGUI}/imgui.cpp ${IMGUI}/imgui_draw.cpp ${IMGUI}/imgui_tables.cpp ${IMGUI}/imgui_widgets.cpp
    ${IMGUI}/backends/imgui_impl_glfw.cpp ${IMGUI}/backends/imgui_impl_opengl3.cpp)
  target_include_directories(crate_imgui SYSTEM PUBLIC ${IMGUI} ${IMGUI}/backends)
  find_package(OpenGL REQUIRED)
  target_link_libraries(crate_imgui PUBLIC glfw OpenGL::GL)
  target_sources(crate PRIVATE src/app.cpp src/window.cpp ${LOOK}/themes.cpp ${LOOK}/kit.cpp ${LOOK}/softraster.cpp)
  target_include_directories(crate PRIVATE ${LOOK})
  target_include_directories(crate SYSTEM PRIVATE ${THIRD}/stb)
  target_link_libraries(crate PRIVATE crate_imgui)
  target_compile_definitions(crate PRIVATE CRATE_WINDOW GUI_FONT_DIR="${THIRD}/fonts/")
  if(APPLE)
    target_compile_definitions(crate PRIVATE GL_SILENCE_DEPRECATION)
    target_compile_definitions(crate_imgui PRIVATE GL_SILENCE_DEPRECATION)
  endif()
  # the window's mood cell, driven by ImGui's own key and mouse events with
  # no screen (2026-12-06)
  if(CRATE_TEMPO)
    add_executable(test_mood tests/test_mood.cpp src/app.cpp ${LOOK}/themes.cpp ${LOOK}/kit.cpp)
    target_include_directories(test_mood PRIVATE ${LOOK} tests)
    target_compile_definitions(test_mood PRIVATE GUI_FONT_DIR="${THIRD}/fonts/")
    target_link_libraries(test_mood PRIVATE crate_core crate_imgui)
    add_test(NAME test_mood COMMAND test_mood)
    # names tidied by themselves on every read, the log, and undo
    add_executable(test_tidied tests/test_tidied.cpp src/app.cpp ${LOOK}/themes.cpp ${LOOK}/kit.cpp)
    target_include_directories(test_tidied PRIVATE ${LOOK} tests)
    target_compile_definitions(test_tidied PRIVATE GUI_FONT_DIR="${THIRD}/fonts/")
    target_link_libraries(test_tidied PRIVATE crate_core crate_imgui)
    add_test(NAME test_tidied COMMAND test_tidied)
  endif()
endif()
if(WIN32)
  # shell32: the command line as UTF-16
  target_link_libraries(crate PRIVATE shell32)
  target_compile_definitions(crate PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
  if(CRATE_WINDOW)
    # a windowed program, as any finished one: no console opens with it (the
    # user, 2026-12-12: "it's not necessarily going to be used like that,
    # just a normal window"). The commands still run, their text unseen --
    # they are the Mac's. user32: a box for why the window cannot open
    set_target_properties(crate PROPERTIES WIN32_EXECUTABLE ON)
    target_link_libraries(crate PRIVATE user32)
    enable_language(RC)
    target_sources(crate PRIVATE src/crate.rc)  # the icon
  endif()
endif()

enable_testing()
foreach(t test_media test_catalogue test_labels test_finds test_intake test_tagwrite test_stick test_names)
  add_executable(${t} tests/${t}.cpp)
  target_link_libraries(${t} PRIVATE crate_core)
  add_test(NAME ${t} COMMAND ${t})
  target_compile_options(${t} PRIVATE ${CRATE_WARNINGS})
endforeach()
if(CRATE_TEMPO)
  # the tempo of a made minute of kicks: tactus decodes and counts it
  add_executable(test_tempo tests/test_tempo.cpp)
  target_link_libraries(test_tempo PRIVATE crate_core)
  add_test(NAME test_tempo COMMAND test_tempo)
  target_compile_options(test_tempo PRIVATE ${CRATE_WARNINGS})
  # the player, its callback driven by hand: no output opened
  add_executable(test_player tests/test_player.cpp)
  target_link_libraries(test_player PRIVATE crate_core)
  add_test(NAME test_player COMMAND test_player)
  target_compile_options(test_player PRIVATE ${CRATE_WARNINGS})
endif()
target_compile_options(crate_core PRIVATE ${CRATE_WARNINGS})
target_compile_options(crate PRIVATE ${CRATE_WARNINGS})
