// The playable café: story interpreter + scene + dialogue bar + brewing.
#pragma once

#include <SDL.h>

#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "scene/BarScene.h"
#include "story/Story.h"
#include "text/PixelFont.h"

namespace game {

struct PlayOptions {
    std::string baked, lang = "en", baristaName = "Barista";
    std::string layout = "pixel";  // pixel: scene 1:1 (cropped at the sides) | full: whole 16:9 scene
    int day = 1;
    bool autoplay = false;  // advance text and brew by itself (tests, screenshots)
    long frames = 0;
    bool fixedStep = false;
    std::map<long, std::string> shots;
    std::string shotPrefix;  // --shot-every N:prefix
    int shotEvery = 0;
};

class InGame {
public:
    InGame(SDL_Renderer* r, const PlayOptions& o) : r_(r), o_(o) {}
    bool init(std::string* error);
    int run();  // main loop, returns exit code

private:
    struct Speaker {
        std::string name;
        SDL_Color color{230, 230, 230, 255};
        std::string actorKey;  // empty: barista or narrator
        bool barista = false;
    };
    struct CharInfo {
        std::string key, nameText, unknownName;
        SDL_Color color{230, 230, 230, 255};
    };

    void layout();
    void startDay(int day);
    void step();  // runs the story until it waits
    void onCommand(const story::Command& c);
    void portrait(const story::Command& c);
    void cameraCommand(const story::Command& c);
    void focusSpeaker(const std::string& actorKey);
    void autoCamera();
    void update(float dt);
    void render();
    void renderDialogue();
    void renderBrewing();
    void handleButton(int button);  // SDL_CONTROLLER_BUTTON_*
    void brewMove(int dx, int dy);
    void brewAdd();
    void serveBrew(const story::Brew& b);
    bool saveShot(const std::string& path);

    SDL_Renderer* r_;
    PlayOptions o_;
    story::StoryData data_;
    story::GameState state_;
    std::unique_ptr<story::VM> vm_;
    scene::BarScene bar_;
    text::PixelFont font_;
    std::map<std::string, CharInfo> chars_;  // CharacterSpine id -> info
    std::map<int, SDL_Texture*> ingredientIcons_;

    // layout
    int outW_ = 640, outH_ = 480;
    SDL_Rect sceneRect_{}, panelRect_{};
    int textScale_ = 2;
    float baseOrtho_ = 1.8f, bottomY_ = -2.05f;
    SDL_Texture* art_ = nullptr;

    // camera (tweened)
    scene::Camera cam_, camFrom_, camTo_;
    float camT_ = 1, camDur_ = 0;

    // story state
    int day_ = 0;
    bool waitingSay_ = false, waitingBrew_ = false, finished_ = false;
    std::string finishedMessage_;
    Speaker speaker_;
    std::vector<std::string> lines_;
    std::string sayText_;
    float shown_ = 0;  // characters revealed
    float autoTimer_ = 0;

    // brewing
    const story::BrewEvent* brewEvent_ = nullptr;
    std::vector<int> brewSlots_;
    bool latte_ = false;
    int cursor_ = 0;
    std::vector<int> brewGrid_;  // ingredient ids in grid order
    std::mt19937 rng_{1};

    long frame_ = 0;
    long brewShotFrame_ = -1;
};

}  // namespace game
