# Cross-compilation with Zig as compiler: targets glibc 2.28, so the binary
# runs on old handheld firmwares too (ArkOS, AmberELEC, muOS, Knulli, ROCKNIX).
# libc++ is linked statically by Zig.
# Usage: cmake -B build-arm64 -DCMAKE_TOOLCHAIN_FILE=cmake/aarch64-zig.cmake \
#              -DCMAKE_PREFIX_PATH=<arm64 SDL2 prefix>
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_C_COMPILER ${CMAKE_CURRENT_LIST_DIR}/zig/cc)
set(CMAKE_CXX_COMPILER ${CMAKE_CURRENT_LIST_DIR}/zig/c++)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# Only look at the ARM64 prefix for pkg-config, never at the host system.
if(CMAKE_PREFIX_PATH)
  set(ENV{PKG_CONFIG_LIBDIR} "${CMAKE_PREFIX_PATH}/lib/pkgconfig")
endif()
