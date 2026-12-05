// pocketteaspeech --play --baked DIR [--lang en|de] [--name NAME] [--layout pixel|full] [--day N]
//                 [--windowed] [--autoplay] [--frames N] [--fixed-step] [--shot N:file.png]
//                 [--shot-every N:prefix]
#include <SDL.h>

#include <cstdio>
#include <cstdlib>
#include <string>

#include "game/InGame.h"

int runPlay(int argc, char** argv) {
    game::PlayOptions o;
    bool windowed = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--baked") o.baked = next();
        else if (a == "--lang") o.lang = next();
        else if (a == "--name") o.baristaName = next();
        else if (a == "--layout") o.layout = next();
        else if (a == "--day") o.day = std::atoi(next().c_str());
        else if (a == "--windowed") windowed = true;
        else if (a == "--autoplay") o.autoplay = true;
        else if (a == "--frames") o.frames = std::atol(next().c_str());
        else if (a == "--fixed-step") o.fixedStep = true;
        else if (a == "--shot") {
            std::string v = next();
            size_t c = v.find(':');
            if (c != std::string::npos) o.shots[std::atol(v.substr(0, c).c_str())] = v.substr(c + 1);
        } else if (a == "--shot-every") {
            std::string v = next();
            size_t c = v.find(':');
            if (c != std::string::npos) {
                o.shotEvery = std::atoi(v.substr(0, c).c_str());
                o.shotPrefix = v.substr(c + 1);
            }
        }
    }
    if (o.baked.empty()) {
        std::fprintf(stderr, "--play needs --baked DIR\n");
        return 2;
    }
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
        SDL_Log("SDL_Init: %s", SDL_GetError());
        return 1;
    }
    SDL_Window* w = SDL_CreateWindow("pocketteaspeech", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 640, 480,
                                     windowed ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
    SDL_Renderer* r = SDL_CreateRenderer(w, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC | SDL_RENDERER_TARGETTEXTURE);
    if (!r) r = SDL_CreateRenderer(w, -1, SDL_RENDERER_TARGETTEXTURE);
    for (int i = 0; i < SDL_NumJoysticks(); ++i)
        if (SDL_IsGameController(i)) SDL_GameControllerOpen(i);
    game::InGame g(r, o);
    std::string err;
    int rc = 1;
    if (g.init(&err)) rc = g.run();
    else SDL_Log("init: %s", err.c_str());
    SDL_Quit();
    return rc;
}
