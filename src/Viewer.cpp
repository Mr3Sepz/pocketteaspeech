// Character viewer: plays every Spine character from baked/ in front of the
// bar wall, at the original art scale, scaled to the screen like the game will.
//
//   pocketteaspeech --baked DIR [--skeleton NAME] [--anim NAME] [--cycle SECONDS]
//   pocketteaspeech --baked DIR --contact-sheet out.png   (all animations, one image)
//
// Controls: Left/Right = character, Up/Down = animation, A = filter, Start+Select = quit
#include "Viewer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <memory>
#include <unordered_map>

#include "nlohmann/json.hpp"
#include "spine/SpineLite.h"
#include "stb/stb_image.h"
#include "stb/stb_image_write.h"

using json = nlohmann::json;

namespace {

constexpr int kArtW = 533, kArtH = 400;

SDL_Texture* loadTexture(SDL_Renderer* r, const std::string& path, bool linear, bool premultiplied) {
    int w, h, n;
    unsigned char* px = stbi_load(path.c_str(), &w, &h, &n, 4);
    if (!px) {
        SDL_Log("cannot load %s", path.c_str());
        return nullptr;
    }
    SDL_Texture* t = SDL_CreateTexture(r, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, w, h);
    SDL_UpdateTexture(t, nullptr, px, w * 4);
    stbi_image_free(px);
    SDL_SetTextureScaleMode(t, linear ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
    SDL_SetTextureBlendMode(t, premultiplied ? spl::premultipliedBlend() : SDL_BLENDMODE_BLEND);
    return t;
}

long residentKB() {
    std::ifstream f("/proc/self/statm");
    long pages = 0, rss = 0;
    if (f >> pages >> rss) return rss * 4;  // 4 KiB pages
    return -1;
}

struct Character {
    std::unique_ptr<spl::SkeletonData> data;
    std::unique_ptr<spl::Skeleton> skeleton;
    std::unique_ptr<spl::AnimationState> state;
    std::vector<SDL_Texture*> pages;
    std::vector<std::string> animNames;
    int anim = 0;
};

bool loadCharacter(SDL_Renderer* r, const std::string& dir, Character& c) {
    c.data = std::make_unique<spl::SkeletonData>();
    std::string err;
    if (!c.data->load(dir, &err)) {
        SDL_Log("spine %s: %s", dir.c_str(), err.c_str());
        return false;
    }
    for (const auto& w : c.data->warnings) SDL_Log("spine %s: %s", c.data->name.c_str(), w.c_str());
    for (const auto& p : c.data->atlas.pages) c.pages.push_back(loadTexture(r, dir + "/" + p.file, p.linear, true));
    c.skeleton = std::make_unique<spl::Skeleton>(c.data.get());
    c.state = std::make_unique<spl::AnimationState>(c.data.get());
    for (const auto& a : c.data->animations) c.animNames.push_back(a.name);
    std::sort(c.animNames.begin(), c.animNames.end());
    return true;
}

void play(Character& c, int idx) {
    if (c.animNames.empty()) return;
    c.anim = (idx % int(c.animNames.size()) + int(c.animNames.size())) % int(c.animNames.size());
    c.state->setAnimation(0, c.animNames[c.anim], true);
}

bool savePixels(SDL_Renderer* r, int w, int h, const std::string& path) {
    std::vector<unsigned char> px(size_t(w) * h * 4);
    if (SDL_RenderReadPixels(r, nullptr, SDL_PIXELFORMAT_ABGR8888, px.data(), w * 4) != 0) return false;
    return stbi_write_png(path.c_str(), w, h, 4, px.data(), w * 4) != 0;
}

// Every animation of every character at t = 0.6 s, 4 per row per character.
int contactSheet(SDL_Renderer* r, std::vector<Character>& chars, const std::string& out) {
    const int cell = 150, cols = 10;
    int rows = 0;
    for (auto& c : chars) rows += (int(c.animNames.size()) + cols - 1) / cols;
    int W = cols * cell, H = rows * cell;
    SDL_Texture* rt = SDL_CreateTexture(r, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, W, H);
    if (!rt) {
        SDL_Log("contact sheet: %s", SDL_GetError());
        return 1;
    }
    SDL_SetRenderTarget(r, rt);
    SDL_SetRenderDrawColor(r, 70, 60, 70, 255);
    SDL_RenderClear(r);
    int row = 0;
    for (auto& c : chars) {
        for (size_t i = 0; i < c.animNames.size(); ++i) {
            spl::AnimationState st(c.data.get());
            st.setAnimation(0, c.animNames[i], true);
            st.update(0.6f);
            st.apply(*c.skeleton);
            int cx = int(i % cols) * cell + cell / 2, cy = (row + int(i / cols)) * cell + cell - 8;
            SDL_SetRenderDrawColor(r, (i % 2) ? 90 : 80, 75, 85, 255);
            SDL_Rect bg{cx - cell / 2, cy - cell + 8, cell, cell};
            SDL_RenderFillRect(r, &bg);
            spl::render(r, *c.skeleton, c.pages, float(cx), float(cy), 0.5f);
        }
        row += (int(c.animNames.size()) + cols - 1) / cols;
    }
    bool ok = savePixels(r, W, H, out);
    SDL_SetRenderTarget(r, nullptr);
    SDL_Log("contact sheet %s: %s (%dx%d)", ok ? "saved" : "FAILED", out.c_str(), W, H);
    return ok ? 0 : 1;
}

}  // namespace

int runViewer(SDL_Renderer* ren, const ViewerOptions& opt) {
    std::ifstream f(opt.baked + "/spine/index.json");
    if (!f) {
        SDL_Log("no %s/spine/index.json - run tools/brewkit-py first", opt.baked.c_str());
        return 1;
    }
    json idx = json::parse(f, nullptr, false);
    std::vector<Character> chars;
    Uint64 t0 = SDL_GetPerformanceCounter();
    for (auto& [name, _] : idx.items()) {
        Character c;
        if (loadCharacter(ren, opt.baked + "/spine/" + name, c)) chars.push_back(std::move(c));
    }
    SDL_Log("loaded %zu skeletons in %.0f ms, RSS %ld KB", chars.size(),
            double(SDL_GetPerformanceCounter() - t0) * 1000.0 / double(SDL_GetPerformanceFrequency()), residentKB());
    if (chars.empty()) return 1;
    if (!opt.contactSheet.empty()) return contactSheet(ren, chars, opt.contactSheet);

    // background: the bar wall sprite, if available
    SDL_Texture* wall = nullptr;
    int wallW = 0, wallH = 0;
    {
        std::ifstream sf(opt.baked + "/tex/sprites.json");
        json sp = json::parse(sf, nullptr, false);
        if (sp.is_object())
            for (auto& [id, s] : sp.items())
                if (s.value("name", "") == "BG-bg_InteriorWall") {
                    wall = loadTexture(ren, opt.baked + "/" + s["file"].get<std::string>(), false, false);
                    wallW = s["w"].get<int>();
                    wallH = s["h"].get<int>();
                    break;
                }
    }

    int cur = 0;
    for (size_t i = 0; i < chars.size(); ++i) {
        if (!opt.skeleton.empty() && chars[i].data->name == opt.skeleton) cur = int(i);
        chars[i].state->onEvent = [&chars, i](int track, const std::string& ev) {
            SDL_Log("event %s: %s (track %d)", chars[i].data->name.c_str(), ev.c_str(), track);
        };
    }
    play(chars[cur], 0);
    if (!opt.anim.empty()) {
        auto& names = chars[cur].animNames;
        auto it = std::find(names.begin(), names.end(), opt.anim);
        if (it != names.end()) play(chars[cur], int(it - names.begin()));
    }
    auto announce = [&]() {
        SDL_Log("showing %s / %s", chars[cur].data->name.c_str(), chars[cur].animNames[chars[cur].anim].c_str());
    };
    announce();

    int outW = 0, outH = 0;
    SDL_GetRendererOutputSize(ren, &outW, &outH);
    SDL_Texture* art = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, kArtW, kArtH);
    bool linear = opt.linear;
    Uint64 freq = SDL_GetPerformanceFrequency(), last = SDL_GetPerformanceCounter();
    std::vector<double> frameMs;
    double sinceCycle = 0;
    long frame = 0;
    bool running = true;
    while (running) {
        Uint64 now = SDL_GetPerformanceCounter();
        float dt = std::min(0.1f, float(double(now - last) / double(freq)));
        if (opt.fixedStep) dt = 1.0f / 60.0f;
        last = now;
        SDL_Event e;
        auto step = [&](int dc, int da) {
            if (dc) {
                cur = (cur + dc + int(chars.size())) % int(chars.size());
                play(chars[cur], 0);
            }
            if (da) play(chars[cur], chars[cur].anim + da);
            announce();
        };
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) running = false;
            if (e.type == SDL_KEYDOWN) {
                switch (e.key.keysym.sym) {
                    case SDLK_ESCAPE: running = false; break;
                    case SDLK_LEFT: step(-1, 0); break;
                    case SDLK_RIGHT: step(1, 0); break;
                    case SDLK_UP: step(0, -1); break;
                    case SDLK_DOWN: step(0, 1); break;
                    case SDLK_f: linear = !linear; break;
                    default: break;
                }
            }
            if (e.type == SDL_CONTROLLERBUTTONDOWN) {
                SDL_GameController* gc = SDL_GameControllerFromInstanceID(e.cbutton.which);
                switch (e.cbutton.button) {
                    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: step(-1, 0); break;
                    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: step(1, 0); break;
                    case SDL_CONTROLLER_BUTTON_DPAD_UP: step(0, -1); break;
                    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: step(0, 1); break;
                    case SDL_CONTROLLER_BUTTON_A: linear = !linear; SDL_Log("filter %s", linear ? "linear" : "nearest"); break;
                    default: break;
                }
                if (gc && SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_START) &&
                    SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_BACK))
                    running = false;
            }
        }
        if (opt.cycle > 0) {
            sinceCycle += dt;
            if (sinceCycle >= opt.cycle) {
                sinceCycle = 0;
                Character& c = chars[cur];
                if (c.anim + 1 >= int(c.animNames.size())) step(1, 0);
                else step(0, 1);
            }
        }

        Uint64 w0 = SDL_GetPerformanceCounter();
        Character& c = chars[cur];
        c.state->update(dt);
        c.state->apply(*c.skeleton);

        SDL_SetRenderTarget(ren, art);
        SDL_SetRenderDrawColor(ren, 30, 22, 28, 255);
        SDL_RenderClear(ren);
        if (wall) {
            SDL_Rect src{(wallW - kArtW) / 2, 0, kArtW, std::min(wallH, kArtH)};
            SDL_Rect dst{0, 0, kArtW, src.h};
            SDL_RenderCopy(ren, wall, &src, &dst);
        }
        spl::render(ren, *c.skeleton, c.pages, kArtW / 2.0f, kArtH - 40.0f, 1.0f);

        SDL_SetRenderTarget(ren, nullptr);
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        SDL_SetTextureScaleMode(art, linear ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
        double s = std::min(double(outW) / kArtW, double(outH) / kArtH);
        SDL_Rect out{int((outW - kArtW * s) / 2), int((outH - kArtH * s) / 2), int(kArtW * s + 0.5), int(kArtH * s + 0.5)};
        SDL_RenderCopy(ren, art, nullptr, &out);
        ++frame;
        auto shot = opt.shots.find(frame);
        if (shot != opt.shots.end()) {
            bool ok = savePixels(ren, outW, outH, shot->second);
            SDL_Log("Screenshot %s: %s", ok ? "saved" : "FAILED", shot->second.c_str());
        }
        frameMs.push_back(double(SDL_GetPerformanceCounter() - w0) * 1000.0 / double(freq));
        SDL_RenderPresent(ren);
        if (opt.frames > 0 && frame >= opt.frames) running = false;
    }
    std::sort(frameMs.begin(), frameMs.end());
    if (!frameMs.empty())
        SDL_Log("bench viewer frames=%ld cpu_ms p50=%.2f p95=%.2f max=%.2f RSS %ld KB", frame,
                frameMs[frameMs.size() / 2], frameMs[frameMs.size() * 95 / 100], frameMs.back(), residentKB());
    return 0;
}
