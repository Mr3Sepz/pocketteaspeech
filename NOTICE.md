# Third-party code and references

## Bundled libraries

- `third_party/nlohmann/json.hpp`: JSON for Modern C++ by Niels Lohmann, MIT
  license (see `third_party/nlohmann/LICENSE.MIT`).
- `third_party/stb/`: stb_image, stb_image_write, stb_truetype and
  stb_vorbis by Sean Barrett, public domain / MIT (license text at the end
  of each file).

## Runtime dependency

- SDL2 (zlib license), provided by the device firmware.

## References

- Fungus (https://github.com/snozbot/fungus), MIT license: reference for the
  semantics of the story commands (blocks, Call, If/Else, Say, Wait).
- Spine 3.6 JSON and atlas format documentation (http://esotericsoftware.com):
  reference for the file format only. pocketteaspeech does **not** use the
  Spine Runtimes; it has its own minimal player for the features the game uses.

## Game data

pocketteaspeech contains no data from Coffee Talk. Coffee Talk is © Toge
Productions. This project is not affiliated with or endorsed by Toge
Productions or Chorus Worldwide.
