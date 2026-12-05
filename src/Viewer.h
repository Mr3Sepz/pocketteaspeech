#pragma once

#include <SDL.h>

#include <map>
#include <string>

struct ViewerOptions {
    std::string baked;
    std::string skeleton, anim;
    std::string contactSheet;
    std::string sequence;  // "anim:seconds,anim:seconds,..." played in a loop with crossfades
    double cycle = 0;   // seconds per animation, 0 = manual
    double filterCycle = 0;  // seconds per filter switch, 0 = manual
    long frames = 0;
    bool linear = true;
    bool label = false;      // draw filter label (test aid)
    bool fixedStep = false;  // 1/60 s per frame (reproducible screenshots)
    std::map<long, std::string> shots;
};

int runViewer(SDL_Renderer* ren, const ViewerOptions& opt);
