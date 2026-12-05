cmake_minimum_required(VERSION 3.16)
project(pocketteaspeech VERSION 0.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)

add_executable(pocketteaspeech
  src/main.cpp
  src/Viewer.cpp
  src/StoryTest.cpp
  src/SceneShot.cpp
  src/scene/BarScene.cpp
  src/PlayMain.cpp
  src/game/InGame.cpp
  src/text/PixelFont.cpp
  src/story/Story.cpp
  src/spine/SpineLite.cpp
  src/stb_impl.cpp
)

target_include_directories(pocketteaspeech PRIVATE src third_party)
target_link_libraries(pocketteaspeech PRIVATE PkgConfig::SDL2 m)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(pocketteaspeech PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

# Small binaries for handhelds: strip symbols in release builds.
if(CMAKE_BUILD_TYPE STREQUAL "Release" AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_link_options(pocketteaspeech PRIVATE -s)
endif()
