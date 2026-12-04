# pocketteaspeech

A native engine for **Coffee Talk** (Toge Productions, 2020) on small Linux
handhelds (Allwinner H700, Rockchip RK3326 and similar), distributed via
[PortMaster](https://portmaster.games).

The original is a Unity game. pocketteaspeech reimplements what the game needs
(story interpreter, brewing, portraits, UI) in C++ with SDL2, reads the data
from **your own copy** of the game and adds a native 4:3 layout for 640x480
screens (the original only letterboxes to 16:9).

**Status: stage 0** – repository, cross-build and a smoke test for the device
(scaling filters and textured meshes). There is no game yet. Plan and
architecture: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) (German).

## Building

Desktop (Linux):

    cmake -S . -B build && cmake --build build -j
    ./build/pocketteaspeech --windowed

Handheld (aarch64, glibc 2.28, needs `pip install ziglang`):

    scripts/build-arm64.sh          # -> dist/coffeetalk/, dist/Coffee Talk.sh
    scripts/device.sh <ip> all      # deploy and test over SSH

## Legal

pocketteaspeech is free software under the GNU GPL v3. It contains no game
data: images, text, music and story are read from your own copy of Coffee Talk
(PC version 1.61). Coffee Talk is © Toge Productions; this project is not
affiliated with Toge Productions or Chorus Worldwide. See [NOTICE.md](NOTICE.md).
