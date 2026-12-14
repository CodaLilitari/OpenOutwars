# CMake toolchain file for cross-compiling 32-bit Windows x86 binaries
# (e.g. ow_phase3.dll) from Linux WSL2 using MinGW-w64 POSIX threads.
#
# CRITICAL: Explicitly selects *-posix compilers instead of Ubuntu's default
# i686-w64-mingw32-g++ (-win32 symlink) so C++11/20 std::thread and std::mutex
# are available for libdatachannel (Milestone 3D).

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR i686)

set(CMAKE_C_COMPILER   /usr/bin/i686-w64-mingw32-gcc-posix)
set(CMAKE_CXX_COMPILER /usr/bin/i686-w64-mingw32-g++-posix)
set(CMAKE_RC_COMPILER  /usr/bin/i686-w64-mingw32-windres)
set(CMAKE_AR           /usr/bin/i686-w64-mingw32-gcc-ar-posix)
set(CMAKE_RANLIB       /usr/bin/i686-w64-mingw32-gcc-ranlib-posix)

set(CMAKE_FIND_ROOT_PATH /usr/i686-w64-mingw32)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# Keep 32-bit Windows DLLs self-contained without requiring libgcc/libstdc++/
# libwinpthread DLLs beside outwars.exe.
set(OW_MINGW_STATIC_LINK_FLAGS
    "-static-libgcc -static-libstdc++ -Wl,-Bstatic -lwinpthread -Wl,-Bdynamic"
    CACHE STRING "Static runtime flags for standalone 32-bit MinGW DLLs"
)
