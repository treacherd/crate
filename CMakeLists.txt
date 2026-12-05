# crate -- the DJ library as one store of tracks and a catalogue above it
# (docs/plan.md). C++17, the suite's way (software/README.md, "What the suite
# shares"):
#
#   cmake -S software/crate -B software/crate/build && cmake --build software/crate/build
#   ctest --test-dir software/crate/build
#
# The core reads files and never writes them: tags by its own reader
# (src/tags.*), each track's identity by hashing its compressed audio
# (src/media.*), so it needs no third-party code. Writing tags waits on
# TagLib, the user's call (docs/plan.md).
cmake_minimum_required(VERSION 3.16)
project(crate CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
if(MSVC)
  add_compile_options(/W4 /utf-8)
else()
  add_compile_options(-Wall -Wextra)
endif()

add_library(crate_core STATIC
  src/sha1.cpp
  src/json.cpp
  src/text.cpp
  src/tags.cpp
  src/media.cpp
  src/catalogue.cpp
  src/checks.cpp)
target_include_directories(crate_core PUBLIC src)
find_package(Threads REQUIRED)
target_link_libraries(crate_core PUBLIC Threads::Threads)

add_executable(crate src/main.cpp)
target_link_libraries(crate PRIVATE crate_core)

enable_testing()
foreach(t test_media test_catalogue)
  add_executable(${t} tests/${t}.cpp)
  target_link_libraries(${t} PRIVATE crate_core)
  add_test(NAME ${t} COMMAND ${t})
endforeach()
