// pocketteaspeech - stage 0 smoke test.
//
// No game data needed. Checks on the device that
//   1. the cross-built binary starts and gets an accelerated renderer,
//   2. textured triangle meshes (SDL_RenderGeometry) work - needed for Spine,
//   3. pixel art scaled by non-integer factors looks right with one of three
//      filters (nearest, linear, sharp bilinear = integer prescale + linear), also while the camera zooms
//      like the original (view height 400 -> 280 art pixels).
//
// Usage: pocketteaspeech [--info] [--windowed] [--frames N] [--shot N:file.png]...
//                        [--filter nearest|linear|sharp] [--zoom Z] [--bench]
//        pocketteaspeech --baked DIR ...   character viewer, see Viewer.cpp
// Controls: A / F = next filter, B / Z = pause zoom, Start+Select / Esc = quit.

#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#include "SceneShot.h"
int runPlay(int argc, char** argv);
#include "StoryTest.h"
#include "Viewer.h"
#include "stb/stb_image_write.h"

namespace {

constexpr int kArtW = 533;  // visible art pixels at 4:3 with orthographic size 2.0
constexpr int kArtH = 400;

enum class Filter { Nearest, Linear, Sharp };
const char* filterName(Filter f) {
    switch (f) {
        case Filter::Nearest: return "nearest";
        case Filter::Linear: return "linear";
        default: return "sharp";
    }
}

struct Options {
    bool infoOnly = false;
    bool windowed = false;
    bool bench = false;
    long frames = 0;  // 0 = run until quit
    double fixedZoom = 0;  // 0 = animate
    Filter filter = Filter::Sharp;
    std::map<long, std::string> shots;
    ViewerOptions viewer;  // used when --baked is given
};

bool parseArgs(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--info") o.infoOnly = true;
        else if (a == "--windowed") o.windowed = true;
        else if (a == "--fullscreen") o.windowed = false;
        else if (a == "--bench") o.bench = true;
        else if (a == "--frames") o.frames = std::atol(next().c_str());
        else if (a == "--zoom") o.fixedZoom = std::atof(next().c_str());
        else if (a == "--baked") o.viewer.baked = next();
        else if (a == "--skeleton") o.viewer.skeleton = next();
        else if (a == "--anim") o.viewer.anim = next();
        else if (a == "--cycle") o.viewer.cycle = std::atof(next().c_str());
        else if (a == "--filter-cycle") o.viewer.filterCycle = std::atof(next().c_str());
        else if (a == "--label") o.viewer.label = true;
        else if (a == "--sequence") o.viewer.sequence = next();
        else if (a == "--contact-sheet") o.viewer.contactSheet = next();
        else if (a == "--fixed-step") o.viewer.fixedStep = true;
        else if (a == "--filter") {
            std::string v = next();
            if (v == "nearest") o.filter = Filter::Nearest;
            else if (v == "linear") o.filter = Filter::Linear;
            else if (v == "sharp") o.filter = Filter::Sharp;
            else return false;
        } else if (a == "--shot") {
            std::string v = next();
            size_t c = v.find(':');
            if (c == std::string::npos) return false;
            o.shots[std::atol(v.substr(0, c).c_str())] = v.substr(c + 1);
        } else return false;
    }
    return true;
}

void logSystemInfo(SDL_Window* window, SDL_Renderer* renderer) {
    SDL_version compiled, linked;
    SDL_VERSION(&compiled);
    SDL_GetVersion(&linked);
    SDL_Log("SDL compiled %d.%d.%d, running %d.%d.%d", compiled.major, compiled.minor,
            compiled.patch, linked.major, linked.minor, linked.patch);
    SDL_Log("Platform: %s, CPUs: %d, RAM: %d MB", SDL_GetPlatform(), SDL_GetCPUCount(),
            SDL_GetSystemRAM());
    const char* vd = SDL_GetCurrentVideoDriver();
    SDL_Log("Video driver: %s", vd ? vd : "(none)");
    std::string drivers;
    for (int i = 0; i < SDL_GetNumRenderDrivers(); ++i) {
        SDL_RendererInfo ri;
        if (SDL_GetRenderDriverInfo(i, &ri) == 0) {
            if (!drivers.empty()) drivers += ", ";
            drivers += ri.name;
        }
    }
    SDL_Log("Render drivers: %s", drivers.c_str());
    if (window) {
        SDL_DisplayMode dm;
        if (SDL_GetCurrentDisplayMode(SDL_GetWindowDisplayIndex(window), &dm) == 0)
            SDL_Log("Display: %dx%d @ %d Hz", dm.w, dm.h, dm.refresh_rate);
    }
    if (renderer) {
        SDL_RendererInfo ri;
        SDL_GetRendererInfo(renderer, &ri);
        int ow = 0, oh = 0;
        SDL_GetRendererOutputSize(renderer, &ow, &oh);
        SDL_Log("Renderer: %s (%s%s%s), max texture %dx%d, output %dx%d", ri.name,
                (ri.flags & SDL_RENDERER_ACCELERATED) ? "accelerated" : "software",
                (ri.flags & SDL_RENDERER_PRESENTVSYNC) ? ", vsync" : "",
                (ri.flags & SDL_RENDERER_TARGETTEXTURE) ? ", targets" : "", ri.max_texture_width,
                ri.max_texture_height, ow, oh);
    }
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        char guid[64];
        SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(i), guid, sizeof guid);
        const char* name = SDL_JoystickNameForIndex(i);
        SDL_Log("Joystick %d: %s [%s]%s", i, name ? name : "?", guid,
                SDL_IsGameController(i) ? " (game controller)" : " (no mapping)");
    }
}

bool saveScreenshot(SDL_Renderer* r, const std::string& path) {
    int w = 0, h = 0;
    SDL_GetRendererOutputSize(r, &w, &h);
    std::vector<unsigned char> px(static_cast<size_t>(w) * h * 4);
    if (SDL_RenderReadPixels(r, nullptr, SDL_PIXELFORMAT_ABGR8888, px.data(), w * 4) != 0) {
        SDL_Log("Screenshot failed: %s", SDL_GetError());
        return false;
    }
    bool ok = stbi_write_png(path.c_str(), w, h, 4, px.data(), w * 4) != 0;
    SDL_Log("Screenshot %s: %s", ok ? "saved" : "FAILED", path.c_str());
    return ok;
}

// --- procedural test art (stands in for game assets) -----------------------

uint32_t rgba(int r, int g, int b, int a = 255) {
    return static_cast<uint32_t>(r) << 24 | static_cast<uint32_t>(g) << 16 |
           static_cast<uint32_t>(b) << 8 | static_cast<uint32_t>(a);
}

// Brick wall with 1-pixel mortar lines and a window: thin lines and small
// details show filter artefacts immediately.
SDL_Texture* makeWall(SDL_Renderer* r, int w, int h) {
    std::vector<uint32_t> px(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int row = y / 10;
            int off = (row % 2) * 12;
            bool mortar = (y % 10 == 0) || ((x + off) % 24 == 0);
            int shade = ((x + off) / 24 * 37 + row * 53) % 5;
            uint32_t c = mortar ? rgba(40, 30, 38) : rgba(92 + shade * 6, 60 + shade * 3, 72 + shade * 4);
            if (y > h * 3 / 4) c = rgba(36, 26, 32);  // floor
            bool win = x > w / 2 && x < w / 2 + 120 && y > 40 && y < 220;
            if (win) c = (x - w / 2) % 30 == 0 || (y - 40) % 6 == 0 ? rgba(20, 20, 24) : rgba(230, 236, 240);
            px[static_cast<size_t>(y) * w + x] = c;
        }
    }
    SDL_Texture* t = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_STATIC, w, h);
    SDL_UpdateTexture(t, nullptr, px.data(), w * 4);
    SDL_SetTextureScaleMode(t, SDL_ScaleModeNearest);
    return t;
}

// Small "character" texture for the mesh test: face with eyes and a 1-px outline.
SDL_Texture* makeFace(SDL_Renderer* r, int n) {
    std::vector<uint32_t> px(static_cast<size_t>(n) * n, 0);
    float c = (n - 1) / 2.0f;
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n; ++x) {
            float d = std::hypot(x - c, y - c);
            uint32_t col = 0;
            if (d < c - 1) col = rgba(242, 200, 170);
            else if (d < c) col = rgba(30, 20, 20);
            bool eye = (std::abs(y - n / 3) < 3) && (std::abs(x - n / 3) < 3 || std::abs(x - 2 * n / 3) < 3);
            bool mouth = y == 2 * n / 3 && x > n / 3 && x < 2 * n / 3;
            if (col && (eye || mouth)) col = rgba(30, 20, 20);
            px[static_cast<size_t>(y) * n + x] = col;
        }
    }
    SDL_Texture* t = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_STATIC, n, n);
    SDL_UpdateTexture(t, nullptr, px.data(), n * 4);
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(t, SDL_ScaleModeNearest);
    return t;
}

// Grid mesh with per-vertex offsets, like a Spine mesh with a deform timeline.
void drawDeformedMesh(SDL_Renderer* r, SDL_Texture* tex, float x0, float y0, float size, float t) {
    constexpr int N = 5;  // vertices per side
    std::vector<SDL_Vertex> v;
    std::vector<int> idx;
    for (int j = 0; j < N; ++j) {
        for (int i = 0; i < N; ++i) {
            float u = i / float(N - 1), w = j / float(N - 1);
            float dx = std::sin(t * 3 + w * 3) * 4 * w;          // sway, stronger at the bottom
            float dy = std::sin(t * 4 + u * 3) * 2 * (1 - w);    // "breathing" at the top
            SDL_Vertex vx;
            vx.position = {x0 + u * size + dx, y0 + w * size + dy};
            vx.color = {255, 255, 255, 255};
            vx.tex_coord = {u, w};
            v.push_back(vx);
        }
    }
    for (int j = 0; j + 1 < N; ++j)
        for (int i = 0; i + 1 < N; ++i) {
            int a = j * N + i, b = a + 1, c = a + N, d = c + 1;
            idx.insert(idx.end(), {a, b, c, b, d, c});
        }
    if (SDL_RenderGeometry(r, tex, v.data(), int(v.size()), idx.data(), int(idx.size())) != 0) {
        static bool logged = false;
        if (!logged) SDL_Log("SDL_RenderGeometry failed: %s", SDL_GetError());
        logged = true;
    }
}

double percentile(std::vector<double> v, double p) {
    if (v.empty()) return 0;
    size_t k = static_cast<size_t>(p * (v.size() - 1));
    std::nth_element(v.begin(), v.begin() + k, v.end());
    return v[k];
}

}  // namespace

int main(int argc, char** argv) {
    bool sceneShot = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--story-test") return runStoryTest(argc, argv);  // no SDL needed
        if (std::string(argv[i]) == "--scene-shot") sceneShot = true;
        if (std::string(argv[i]) == "--play") return runPlay(argc, argv);
    }
    if (sceneShot) {
        SDL_Init(SDL_INIT_VIDEO);
        SDL_Window* w = SDL_CreateWindow("pocketteaspeech", 0, 0, 64, 64, SDL_WINDOW_HIDDEN);
        SDL_Renderer* r = w ? SDL_CreateRenderer(w, -1, SDL_RENDERER_TARGETTEXTURE) : nullptr;
        int rc = r ? runSceneShot(r, argc, argv) : 1;
        SDL_Quit();
        return rc;
    }
    Options opt;
    if (!parseArgs(argc, argv, opt)) {
        std::fprintf(stderr,
                     "usage: pocketteaspeech [--info] [--windowed] [--frames N] [--shot N:file.png]\n"
                     "                       [--filter nearest|linear|sharp] [--zoom Z] [--bench]\n"
                     "                       [--baked DIR --skeleton NAME --anim NAME --cycle SEC]\n"
                     "                       [--filter-cycle SEC] [--label] [--sequence anim:sec,...]\n");
        return 2;
    }
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_TIMER) != 0) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    Uint32 wflags = opt.windowed ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP;
    SDL_Window* win = SDL_CreateWindow("pocketteaspeech", SDL_WINDOWPOS_CENTERED,
                                       SDL_WINDOWPOS_CENTERED, 640, 480, wflags);
    if (!win) {
        SDL_Log("SDL_CreateWindow failed: %s", SDL_GetError());
        return 1;
    }
    SDL_Renderer* ren = SDL_CreateRenderer(
        win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC | SDL_RENDERER_TARGETTEXTURE);
    if (!ren) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_TARGETTEXTURE);
    if (!ren) {
        SDL_Log("SDL_CreateRenderer failed: %s", SDL_GetError());
        return 1;
    }
    logSystemInfo(win, ren);
    if (opt.infoOnly) {
        SDL_Quit();
        return 0;
    }
    for (int i = 0; i < SDL_NumJoysticks(); ++i)
        if (SDL_IsGameController(i)) SDL_GameControllerOpen(i);

    if (!opt.viewer.baked.empty()) {
        opt.viewer.frames = opt.frames;
        opt.viewer.shots = opt.shots;
        opt.viewer.linear = opt.filter != Filter::Nearest;
        int rc = runViewer(ren, opt.viewer);
        SDL_Quit();
        return rc;
    }

    int outW = 0, outH = 0;
    SDL_GetRendererOutputSize(ren, &outW, &outH);

    // World texture is wider than the view so the camera can pan.
    const int worldW = 1440, worldH = kArtH;
    SDL_Texture* wall = makeWall(ren, worldW, worldH);
    SDL_Texture* face = makeFace(ren, 64);
    SDL_Texture* art = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, kArtW, kArtH);
    SDL_SetTextureScaleMode(art, SDL_ScaleModeNearest);
    SDL_Texture* mid = nullptr;  // integer-scaled intermediate for "sharp"
    int midW = 0, midH = 0;

    Filter filter = opt.filter;
    bool zoomPaused = false;
    double zoomT = 0;
    std::vector<double> frameMs;
    Uint64 freq = SDL_GetPerformanceFrequency();
    bool running = true;
    long frame = 0;
    SDL_Log("Filter: %s", filterName(filter));

    while (running) {
        Uint64 t0 = SDL_GetPerformanceCounter();
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) running = false;
            if (e.type == SDL_KEYDOWN) {
                if (e.key.keysym.sym == SDLK_ESCAPE) running = false;
                if (e.key.keysym.sym == SDLK_f) filter = Filter((int(filter) + 1) % 3);
                if (e.key.keysym.sym == SDLK_z) zoomPaused = !zoomPaused;
            }
            if (e.type == SDL_CONTROLLERBUTTONDOWN) {
                SDL_GameController* gc = SDL_GameControllerFromInstanceID(e.cbutton.which);
                if (e.cbutton.button == SDL_CONTROLLER_BUTTON_A) {
                    filter = Filter((int(filter) + 1) % 3);
                    SDL_Log("Filter: %s", filterName(filter));
                }
                if (e.cbutton.button == SDL_CONTROLLER_BUTTON_B) zoomPaused = !zoomPaused;
                if (gc && SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_START) &&
                    SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_BACK))
                    running = false;
            }
        }
        if (!zoomPaused) zoomT += 1.0 / 60.0;
        double zoom = opt.fixedZoom > 0 ? opt.fixedZoom : 1.0 + 0.215 * (1 - std::cos(zoomT * 0.8));  // 1.0 .. 1.43
        int viewW = int(kArtW / zoom + 0.5), viewH = int(kArtH / zoom + 0.5);
        int camX = int((worldW - viewW) / 2 + std::sin(zoomT * 0.3) * 200);

        // 1) world at 1:1 art pixels into the top-left viewW x viewH of `art`
        SDL_SetRenderTarget(ren, art);
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        SDL_Rect src{camX, 0, viewW, viewH};
        SDL_Rect dst{0, 0, viewW, viewH};
        SDL_RenderCopy(ren, wall, &src, &dst);
        float t = float(frame) / 60.0f;
        drawDeformedMesh(ren, face, float(worldW / 2 - camX - 150), float(viewH - 170), 64, t);
        drawDeformedMesh(ren, face, float(worldW / 2 - camX + 40), float(viewH - 160), 96, t + 1);

        // 2) scale the view to the screen (4:3 fills 640x480 exactly)
        SDL_Rect view{0, 0, viewW, viewH};
        double s = std::min(double(outW) / viewW, double(outH) / viewH);
        SDL_Rect out{int((outW - viewW * s) / 2), int((outH - viewH * s) / 2), int(viewW * s + 0.5),
                     int(viewH * s + 0.5)};
        SDL_SetRenderTarget(ren, nullptr);
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        if (filter == Filter::Sharp) {
            int k = std::max(1, int(std::floor(s)));  // largest integer factor <= s
            if (!mid || midW != kArtW * k || midH != kArtH * k) {
                if (mid) SDL_DestroyTexture(mid);
                midW = kArtW * k;
                midH = kArtH * k;
                mid = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, midW, midH);
                SDL_SetTextureScaleMode(mid, SDL_ScaleModeLinear);
            }
            SDL_SetTextureScaleMode(art, SDL_ScaleModeNearest);
            SDL_SetRenderTarget(ren, mid);
            SDL_Rect up{0, 0, viewW * k, viewH * k};
            SDL_RenderCopy(ren, art, &view, &up);  // nearest, integer factor
            SDL_SetRenderTarget(ren, nullptr);
            SDL_RenderCopy(ren, mid, &up, &out);  // linear for the remaining factor (1 .. 2)
        } else {
            // SDL batches draw calls, so a texture has one scale mode per frame:
            // set it here and don't switch it back before the batch is flushed.
            SDL_SetTextureScaleMode(art, filter == Filter::Linear ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
            SDL_RenderCopy(ren, art, &view, &out);
        }
        // filter indicator: 1-3 small squares top left
        SDL_SetRenderDrawColor(ren, 255, 220, 80, 255);
        for (int i = 0; i <= int(filter); ++i) {
            SDL_Rect q{6 + i * 12, 6, 8, 8};
            SDL_RenderFillRect(ren, &q);
        }

        ++frame;
        auto shot = opt.shots.find(frame);
        if (shot != opt.shots.end()) saveScreenshot(ren, shot->second);
        double ms = double(SDL_GetPerformanceCounter() - t0) * 1000.0 / double(freq);
        frameMs.push_back(ms);
        SDL_RenderPresent(ren);
        if (opt.frames > 0 && frame >= opt.frames) running = false;
    }

    if (opt.bench || opt.frames > 0) {
        SDL_Log("bench filter=%s frames=%ld cpu_ms p50=%.2f p95=%.2f max=%.2f", filterName(filter), frame,
                percentile(frameMs, 0.5), percentile(frameMs, 0.95),
                frameMs.empty() ? 0.0 : *std::max_element(frameMs.begin(), frameMs.end()));
    }
    SDL_Quit();
    return 0;
}
