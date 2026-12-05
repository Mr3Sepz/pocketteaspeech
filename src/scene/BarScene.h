// The café: background sprites from the original scene (level5 / InGameScene),
// seat positions, characters (Spine) and the camera, drawn at the original
// art scale (100 pixels per Unity unit) into a render target.
#pragma once

#include <SDL.h>

#include <map>
#include <set>
#include <memory>
#include <string>
#include <vector>

#include "spine/SpineLite.h"

namespace scene {

struct SpriteDraw {
    std::string file;     // PNG in baked/
    float x = 0, y = 0;   // world position (units)
    float sx = 1, sy = 1; // world scale (negative = flipped)
    float pivotX = 0.5f, pivotY = 0.5f;
    int w = 0, h = 0;
    int layer = 0, order = 0;
    float alpha = 1;
    SDL_Texture* tex = nullptr;
};

struct Actor {
    std::string key;  // character key, e.g. "freya"
    std::unique_ptr<spl::SkeletonData> data;
    std::unique_ptr<spl::Skeleton> skeleton;
    std::unique_ptr<spl::AnimationState> state;
    std::vector<SDL_Texture*> pages;
    std::string seat;  // stage position name ("Middle Left" ...)
    bool visible = false;
    float alpha = 1;                    // fade in / out
    std::set<std::string> hiddenSlots;  // e.g. "Cup", "Smartphone"
    float top = 2.6f;                   // head height above the seat (units), for markers
};

struct Camera {
    float x = 0, y = -0.2f;  // centre in world units
    float ortho = 2.0f;      // half the view height in units
};

class BarScene {
public:
    bool load(SDL_Renderer* r, const std::string& baked, std::string* error);
    // Seat names of the original stage: "Left", "Middle Left", "Middle Right", "Right",
    // "Middle", "Offscreen Left", "Offscreen Right"
    bool seatPosition(const std::string& seat, float& x, float& y) const;
    Actor* actor(const std::string& key);  // loads the character on first use
    void place(const std::string& key, const std::string& seat, const std::string& animation, bool loop = true);
    void update(float dt);
    // Draws the camera view at 100 px/unit into the top-left of the current
    // render target; aspect = width / height of the output. Returns the view
    // size in art pixels.
    SDL_Rect draw(const Camera& cam, float aspect);
    // camera presets of the original
    static Camera normal() { return {0.0f, -0.2f, 2.0f}; }
    std::string seatNameById(const std::string& transformId) const;
    float seatScale() const { return seatScale_; }
    // world position -> pixel in the last drawn view (art pixels)
    void worldToView(float wx, float wy, float& px, float& py) const;
    std::map<std::string, std::unique_ptr<Actor>>& actors() { return actors_; }
    Camera seatCamera(const std::string& seat) const;  // zoom on one seat (ortho 1.4)
    // smallest camera (not smaller than the normal one) that shows all visible actors
    Camera frameActors(float aspect) const;

private:
    SDL_Renderer* r_ = nullptr;
    std::string baked_;
    std::vector<SpriteDraw> sprites_;
    std::map<std::string, std::pair<float, float>> seats_;
    float seatScale_ = 1.0f;
    std::map<std::string, std::string> seatNameById_;
    float lastLeft_ = 0, lastTop_ = 0;  // scale of the seat transforms (0.9 in the original)
    std::map<std::string, std::string> skeletonDirByKey_;
    std::map<std::string, float> mixByKey_;
    std::map<std::string, std::unique_ptr<Actor>> actors_;
};

SDL_Texture* loadTexture(SDL_Renderer* r, const std::string& path, bool linear, bool premultiplied);

}  // namespace scene
