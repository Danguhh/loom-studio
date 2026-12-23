# Cross-compiles Loom Studio for 64-bit Windows with Zig's bundled Clang and MinGW-w64.
# Needs `zcc`, `zcxx`, `zar` and `zranlib` wrappers on the PATH (see tools/cross-build.sh).
set (CMAKE_SYSTEM_NAME Windows)
set (CMAKE_SYSTEM_PROCESSOR x86_64)
set (CMAKE_C_COMPILER zcc)
set (CMAKE_CXX_COMPILER zcxx)
set (CMAKE_AR zar)
set (CMAKE_RANLIB zranlib)
set (CMAKE_RC_COMPILER x86_64-w64-mingw32-windres)
set (CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set (CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set (CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
