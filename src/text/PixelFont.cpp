#include "text/PixelFont.h"

#include <cmath>
#include <fstream>
#include <iterator>

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb/stb_truetype.h"

namespace text {

std::vector<uint32_t> utf8(const std::string& s) {
    std::vector<uint32_t> out;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = (unsigned char)s[i];
        uint32_t cp;
        int n;
        if (c < 0x80) cp = c, n = 1;
        else if ((c >> 5) == 6) cp = c & 0x1f, n = 2;
        else if ((c >> 4) == 14) cp = c & 0x0f, n = 3;
        else if ((c >> 3) == 30) cp = c & 0x07, n = 4;
        else {
            ++i;
            continue;
        }
        for (int k = 1; k < n && i + k < s.size(); ++k) cp = (cp << 6) | ((unsigned char)s[i + k] & 0x3f);
        out.push_back(cp);
        i += n;
    }
    return out;
}

PixelFont::~PixelFont() {
    delete static_cast<stbtt_fontinfo*>(info_);
    if (atlas_) SDL_DestroyTexture(atlas_);
}

bool PixelFont::load(SDL_Renderer* r, const std::string& ttf, int pixelSize) {
    r_ = r;
    std::ifstream f(ttf, std::ios::binary);
    if (!f) return false;
    ttf_.assign(std::istreambuf_iterator<char>(f), {});
    auto* info = new stbtt_fontinfo;
    info_ = info;
    if (!stbtt_InitFont(info, ttf_.data(), stbtt_GetFontOffsetForIndex(ttf_.data(), 0))) return false;
    scale_ = stbtt_ScaleForMappingEmToPixels(info, float(pixelSize));
    int asc, desc, gap;
    stbtt_GetFontVMetrics(info, &asc, &desc, &gap);
    ascent_ = int(std::lround(asc * scale_));
    lineHeight_ = int(std::lround((asc - desc + gap) * scale_));
    atlas_ = SDL_CreateTexture(r, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, atlasW_, atlasH_);
    SDL_SetTextureBlendMode(atlas_, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(atlas_, SDL_ScaleModeNearest);
    std::vector<uint32_t> clear(size_t(atlasW_) * atlasH_, 0);
    SDL_UpdateTexture(atlas_, nullptr, clear.data(), atlasW_ * 4);
    return true;
}

const PixelFont::Glyph& PixelFont::glyph(uint32_t cp) const {
    auto it = glyphs_.find(cp);
    if (it != glyphs_.end()) return it->second;
    auto* info = static_cast<stbtt_fontinfo*>(info_);
    Glyph g;
    int adv, lsb;
    stbtt_GetCodepointHMetrics(info, int(cp), &adv, &lsb);
    g.advance = int(std::lround(adv * scale_));
    int w, h, xoff, yoff;
    unsigned char* bmp = stbtt_GetCodepointBitmap(info, scale_, scale_, int(cp), &w, &h, &xoff, &yoff);
    if (bmp && w > 0 && h > 0) {
        if (penX_ + w + 1 > atlasW_) {
            penX_ = 1;
            penY_ += rowH_ + 1;
            rowH_ = 0;
        }
        if (penY_ + h + 1 <= atlasH_) {
            std::vector<uint32_t> px(size_t(w) * h);
            for (int i = 0; i < w * h; ++i) px[i] = bmp[i] >= 128 ? 0xffffffffu : 0u;  // no anti-aliasing
            SDL_Rect dst{penX_, penY_, w, h};
            SDL_UpdateTexture(atlas_, &dst, px.data(), w * 4);
            g.x = penX_, g.y = penY_, g.w = w, g.h = h, g.xoff = xoff, g.yoff = yoff;
            penX_ += w + 1;
            rowH_ = std::max(rowH_, h);
        }
    }
    if (bmp) stbtt_FreeBitmap(bmp, nullptr);
    return glyphs_[cp] = g;
}

int PixelFont::width(const std::string& s) const {
    int w = 0;
    for (uint32_t cp : utf8(s)) w += glyph(cp).advance;
    return w;
}

int PixelFont::draw(const std::string& s, int x, int y, int scale, SDL_Color color, size_t maxChars) {
    SDL_SetTextureColorMod(atlas_, color.r, color.g, color.b);
    SDL_SetTextureAlphaMod(atlas_, color.a);
    int pen = x;
    size_t n = 0;
    for (uint32_t cp : utf8(s)) {
        if (n++ >= maxChars) break;
        const Glyph& g = glyph(cp);
        if (g.w > 0) {
            SDL_Rect src{g.x, g.y, g.w, g.h};
            SDL_Rect dst{pen + g.xoff * scale, y + (ascent_ + g.yoff) * scale, g.w * scale, g.h * scale};
            SDL_RenderCopy(r_, atlas_, &src, &dst);
        }
        pen += g.advance * scale;
    }
    return pen - x;
}

std::vector<std::string> PixelFont::wrap(const std::string& s, int maxWidth, int scale) const {
    std::vector<std::string> lines;
    std::string cur, word;
    auto flushWord = [&]() {
        if (word.empty()) return;
        std::string t = cur.empty() ? word : cur + " " + word;
        if (!cur.empty() && width(t) * scale > maxWidth) {
            lines.push_back(cur);
            cur = word;
        } else {
            cur = t;
        }
        word.clear();
    };
    for (char c : s) {
        if (c == ' ') flushWord();
        else if (c == '\n') {
            flushWord();
            lines.push_back(cur);
            cur.clear();
        } else word += c;
    }
    flushWord();
    if (!cur.empty()) lines.push_back(cur);
    return lines;
}

}  // namespace text
