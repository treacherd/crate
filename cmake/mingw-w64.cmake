# cmake/mingw-w64.cmake -- the Windows build, COMPILED on the Mac.
#
#   cmake -B build-win -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake
#   cmake --build build-win
#
# A check, not the laptop's build: it proves the Windows code paths compile
# and link against Win32 from here (brew install mingw-w64). The laptop
# builds with MSVC (README, "Windows"), whose warnings differ.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER x86_64-w64-mingw32-gcc)
set(CMAKE_CXX_COMPILER x86_64-w64-mingw32-g++)
set(CMAKE_RC_COMPILER x86_64-w64-mingw32-windres)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
# one .exe with no mingw DLLs beside it
set(CMAKE_EXE_LINKER_FLAGS_INIT "-static")
