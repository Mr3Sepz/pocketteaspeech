// Crisp pixel-font text with stb_truetype: glyphs are rasterized at the font's
// design size without anti-aliasing and drawn at an integer scale.
#pragma once

#include <SDL.h>

#include <string>
#include <unordered_map>
#include <vector>

namespace text {

std::vector<uint32_t> utf8(const std::string& s);

class PixelFont {
public:
    ~PixelFont();
    // pixelSize: the design size of the pixel font (PixelMplus12: 12)
    bool load(SDL_Renderer* r, const std::string& ttf, int pixelSize);
    int lineHeight() const { return lineHeight_; }
    int width(const std::string& s) const;  // unscaled pixels
    // draws s at (x, y) (top-left), scale >= 1; returns the advance in screen pixels
    int draw(const std::string& s, int x, int y, int scale, SDL_Color color, size_t maxChars = std::string::npos);
    // word wrap to maxWidth screen pixels at the given scale
    std::vector<std::string> wrap(const std::string& s, int maxWidth, int scale) const;

private:
    struct Glyph {
        int x = 0, y = 0, w = 0, h = 0, xoff = 0, yoff = 0, advance = 0;
    };
    const Glyph& glyph(uint32_t cp) const;
    SDL_Renderer* r_ = nullptr;
    std::vector<unsigned char> ttf_;
    void* info_ = nullptr;  // stbtt_fontinfo
    float scale_ = 1;
    int ascent_ = 0, lineHeight_ = 0;
    SDL_Texture* atlas_ = nullptr;
    int atlasW_ = 1024, atlasH_ = 1024;
    mutable int penX_ = 1, penY_ = 1, rowH_ = 0;
    mutable std::unordered_map<uint32_t, Glyph> glyphs_;
};

}  // namespace text
