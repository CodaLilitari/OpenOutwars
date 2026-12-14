# CMake toolchain file for cross-compiling 64-bit Windows x86_64 binaries
# (openoutwars.exe, openoutwars-mcp.exe) from Linux using MinGW-w64 POSIX threads.

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

set(CMAKE_C_COMPILER   /usr/bin/x86_64-w64-mingw32-gcc-posix)
set(CMAKE_CXX_COMPILER /usr/bin/x86_64-w64-mingw32-g++-posix)
set(CMAKE_RC_COMPILER  /usr/bin/x86_64-w64-mingw32-windres)
set(CMAKE_AR           /usr/bin/x86_64-w64-mingw32-gcc-ar-posix)
set(CMAKE_RANLIB       /usr/bin/x86_64-w64-mingw32-gcc-ranlib-posix)

set(CMAKE_FIND_ROOT_PATH /usr/x86_64-w64-mingw32)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# Ensure C99/C11 printf specifiers (%lld, %zu, etc.) work cleanly under -Werror=format.
add_compile_definitions(__USE_MINGW_ANSI_STDIO=1)

# Static runtime linkage so openoutwars.exe runs standalone on any 64-bit Windows host.
set(OW_MINGW_STATIC_LINK_FLAGS
    -static -static-libgcc -static-libstdc++
    CACHE STRING "Static link flags for 64-bit Windows MinGW executables"
)
