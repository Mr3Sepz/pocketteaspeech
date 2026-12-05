// Renders the café with characters on seats into a PNG (for layout work and
// comparisons with the original).
//
//   pocketteaspeech --scene-shot out.png --baked DIR [--seat "Left=lua:lua-look_right_idle"]...
//                   [--camera normal|frame|seat:<name>|custom:x,y,ortho] [--size 640x480] [--time SECONDS]
#include "SceneShot.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "scene/BarScene.h"
#include "stb/stb_image_write.h"

int runSceneShot(SDL_Renderer* ren, int argc, char** argv) {
    std::string out, baked, camera = "frame";
    std::vector<std::string> seats;
    int W = 640, H = 480;
    float t = 0.5f;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--scene-shot") out = next();
        else if (a == "--baked") baked = next();
        else if (a == "--seat") seats.push_back(next());
        else if (a == "--camera") camera = next();
        else if (a == "--time") t = float(std::atof(next().c_str()));
        else if (a == "--size") std::sscanf(next().c_str(), "%dx%d", &W, &H);
    }
    scene::BarScene bar;
    std::string err;
    if (!bar.load(ren, baked, &err)) {
        SDL_Log("scene: %s", err.c_str());
        return 1;
    }
    for (const auto& s : seats) {  // "Seat=key:animation"
        size_t eq = s.find('='), colon = s.find(':', eq);
        std::string seat = s.substr(0, eq), key = s.substr(eq + 1, colon == std::string::npos ? std::string::npos : colon - eq - 1);
        std::string anim = colon == std::string::npos ? "" : s.substr(colon + 1);
        bar.place(key, seat, anim);
    }
    bar.update(t);
    float aspect = float(W) / float(H);
    scene::Camera cam = scene::BarScene::normal();
    if (camera == "frame") cam = bar.frameActors(aspect);
    else if (camera.rfind("seat:", 0) == 0) cam = bar.seatCamera(camera.substr(5));
    else if (camera.rfind("custom:", 0) == 0) std::sscanf(camera.c_str() + 7, "%f,%f,%f", &cam.x, &cam.y, &cam.ortho);

    SDL_Texture* art = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, 1600, 1100);
    SDL_Texture* target = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, W, H);
    SDL_SetRenderTarget(ren, art);
    SDL_RenderClear(ren);
    SDL_Rect view = bar.draw(cam, aspect);
    SDL_SetTextureScaleMode(art, SDL_ScaleModeLinear);
    SDL_SetRenderTarget(ren, target);
    SDL_RenderClear(ren);
    SDL_Rect dst{0, 0, W, H};
    SDL_RenderCopy(ren, art, &view, &dst);
    std::vector<unsigned char> px(size_t(W) * H * 4);
    SDL_RenderReadPixels(ren, nullptr, SDL_PIXELFORMAT_ABGR8888, px.data(), W * 4);
    SDL_SetRenderTarget(ren, nullptr);
    bool ok = stbi_write_png(out.c_str(), W, H, 4, px.data(), W * 4) != 0;
    SDL_Log("scene shot %s: %s (camera x=%.2f y=%.2f ortho=%.2f, view %dx%d art px)", ok ? "saved" : "FAILED",
            out.c_str(), cam.x, cam.y, cam.ortho, view.w, view.h);
    return ok ? 0 : 1;
}
