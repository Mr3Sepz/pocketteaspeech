#!/bin/sh
# Builds pocketteaspeech for 64-bit ARM handhelds (H700, RK3326, RK3566 ...).
# Same setup as pocketmz.
#
# Needs: cmake, git, python3 with `pip install ziglang`.
# Zig targets glibc 2.28, so the binary also runs on older firmwares.
# SDL2 is only built as a link target: on the device the firmware's own
# libSDL2-2.0.so.0 is used (with the right video/audio drivers).
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
WORK=${WORK:-$ROOT/build-deps}
SDL_PREFIX=$WORK/sdl2-arm64-2.28
SDL_VERSION=release-2.28.5

if [ ! -f "$SDL_PREFIX/lib/libSDL2-2.0.so" ]; then
  mkdir -p "$WORK"
  [ -d "$WORK/SDL2-$SDL_VERSION" ] || git clone --depth 1 --branch $SDL_VERSION \
      https://github.com/libsdl-org/SDL.git "$WORK/SDL2-$SDL_VERSION"
  cmake -S "$WORK/SDL2-$SDL_VERSION" -B "$WORK/SDL2-$SDL_VERSION/build-arm64" \
    -DCMAKE_TOOLCHAIN_FILE="$ROOT/cmake/aarch64-zig.cmake" \
    -DCMAKE_INSTALL_PREFIX="$SDL_PREFIX" -DCMAKE_BUILD_TYPE=Release \
    -DSDL_STATIC=OFF -DSDL_TEST=OFF -DSDL_X11=OFF -DSDL_WAYLAND=OFF -DSDL_KMSDRM=OFF \
    -DSDL_OPENGL=OFF -DSDL_OPENGLES=OFF -DSDL_VULKAN=OFF -DSDL_ALSA=OFF \
    -DSDL_PULSEAUDIO=OFF -DSDL_PIPEWIRE=OFF -DSDL_JACK=OFF -DSDL_SNDIO=OFF \
    -DSDL_LIBUDEV=OFF -DSDL_DBUS=OFF -DSDL_IBUS=OFF -DSDL_LIBSAMPLERATE=OFF
  cmake --build "$WORK/SDL2-$SDL_VERSION/build-arm64" -j"$(nproc)"
  cmake --install "$WORK/SDL2-$SDL_VERSION/build-arm64"
fi

cmake -S "$ROOT" -B "$ROOT/build-arm64" \
  -DCMAKE_TOOLCHAIN_FILE="$ROOT/cmake/aarch64-zig.cmake" \
  -DCMAKE_PREFIX_PATH="$SDL_PREFIX" -DCMAKE_BUILD_TYPE=Release
cmake --build "$ROOT/build-arm64" -j"$(nproc)"

# PortMaster layout: ports/coffeetalk/ + "Coffee Talk.sh"
mkdir -p "$ROOT/dist/coffeetalk"
cp "$ROOT/build-arm64/pocketteaspeech" "$ROOT/dist/coffeetalk/"
cp "$ROOT/port/Coffee Talk.sh" "$ROOT/dist/"
cp "$ROOT/port/coffeetalk/README.txt" "$ROOT/dist/coffeetalk/"
mkdir -p "$ROOT/dist/coffeetalk/licenses"
cp "$ROOT/LICENSE" "$ROOT/dist/coffeetalk/licenses/pocketteaspeech-GPL-3.0.txt"
echo "Built: $ROOT/dist/coffeetalk/pocketteaspeech"
