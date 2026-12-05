// spine-lite: a minimal player for Spine 3.6 JSON skeletons.
//
// Written from the documented file formats, not from the Spine Runtimes.
// It supports exactly what Coffee Talk's 15 skeletons use:
//   - bones with translation (rotation/scale in the setup pose are supported too)
//   - slots in setup draw order, attachments of type mesh (unweighted) and region
//   - timelines: slot attachment, deform (vertex offsets), bone translate, events
//   - curves: linear, stepped, bezier
//   - several tracks, crossfade (mix) when an animation replaces another,
//     queued animations with a delay
// Not supported (unused by the game): weighted meshes, IK/transform/path
// constraints, skins other than "default", color and draw-order timelines,
// clipping, bone rotate/scale/shear timelines.
#pragma once

#include <SDL.h>

#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace spl {

struct AtlasPage {
    std::string file;
    int w = 0, h = 0;
    bool linear = true;
};

struct AtlasRegion {
    int page = 0;
    bool rotate = false;
    float u = 0, v = 0, u2 = 0, v2 = 0;  // normalized page coordinates
    int w = 0, h = 0;                    // packed size (unrotated)
    int origW = 0, origH = 0, offX = 0, offY = 0;
};

struct Atlas {
    std::vector<AtlasPage> pages;
    std::unordered_map<std::string, AtlasRegion> regions;
    bool load(const std::string& path, std::string* error = nullptr);
};

struct Attachment {
    std::string name;
    int region = -1;            // index into SkeletonData::regionNames
    std::vector<float> verts;   // setup positions in bone space, x/y pairs
    std::vector<float> uvs;     // page uv, x/y pairs
    std::vector<int> tris;
    SDL_Color color{255, 255, 255, 255};
};

struct BoneData {
    std::string name;
    int parent = -1;
    float x = 0, y = 0, rotation = 0, scaleX = 1, scaleY = 1;
};

struct SlotData {
    std::string name;
    int bone = 0;
    std::string attachment;  // setup attachment ("" = none)
    std::unordered_map<std::string, int> attachments;  // name -> index into SkeletonData::attachments
};

struct Curve {
    enum Type { Linear, Stepped, Bezier } type = Linear;
    float cx1 = 0, cy1 = 0, cx2 = 1, cy2 = 1;
    float apply(float t) const;  // t in 0..1 -> eased 0..1
};

struct AttachmentTimeline {
    int slot = 0;
    std::vector<float> times;
    std::vector<int> attachment;  // -1 = none
};

struct DeformTimeline {
    int slot = 0, attachment = 0;
    std::vector<float> times;
    std::vector<Curve> curves;
    std::vector<std::vector<float>> offsets;  // full vertex-count arrays
};

struct TranslateTimeline {
    int bone = 0;
    std::vector<float> times;
    std::vector<Curve> curves;
    std::vector<float> x, y;
};

struct EventTimeline {
    std::vector<float> times;
    std::vector<std::string> names;
};

struct Animation {
    std::string name;
    float duration = 0;
    std::vector<AttachmentTimeline> attachments;
    std::vector<DeformTimeline> deforms;
    std::vector<TranslateTimeline> translates;
    EventTimeline events;
};

struct SkeletonData {
    std::string name;
    Atlas atlas;
    std::vector<BoneData> bones;
    std::vector<SlotData> slots;
    std::vector<Attachment> attachments;
    std::vector<Animation> animations;
    std::unordered_map<std::string, int> animationIndex;
    // Crossfade time between animations. Comes from Unity's SkeletonDataAsset
    // (spine/index.json): 0 for 13 of the 15 characters, 0.2 s for Agent and Silver.
    float defaultMix = 0.0f;
    std::vector<std::string> warnings;

    // dir must contain skeleton.json, skeleton.atlas and the page PNGs
    bool load(const std::string& dir, std::string* error = nullptr);
    const Animation* findAnimation(const std::string& name) const;
};

struct BonePose {
    float x = 0, y = 0;                       // local (setup + timelines)
    float a = 1, b = 0, c = 0, d = 1, wx = 0, wy = 0;  // world transform
};

struct SlotPose {
    int attachment = -1;
    std::vector<float> deform;  // empty = no deform
};

class Skeleton {
public:
    explicit Skeleton(const SkeletonData* data);
    void setToSetupPose();
    void updateWorld();
    const SkeletonData* data() const { return data_; }
    std::vector<BonePose> bones;
    std::vector<SlotPose> slots;

private:
    const SkeletonData* data_;
};

using EventCallback = std::function<void(int track, const std::string& event)>;

class AnimationState {
public:
    explicit AnimationState(const SkeletonData* data) : data_(data) {}
    // Returns false (and changes nothing) if the animation does not exist -
    // same as the original game, which skips unknown names.
    bool setAnimation(int track, const std::string& name, bool loop);
    bool addAnimation(int track, const std::string& name, bool loop, float delay);
    void clearTrack(int track);
    void update(float dt);
    void apply(Skeleton& skeleton);
    EventCallback onEvent;
    std::string current(int track) const;

private:
    struct Entry {
        const Animation* anim = nullptr;
        bool loop = false;
        float time = 0, lastTime = -1;
        float delay = 0;
        float mixTime = 0, mixDuration = 0;
        std::unique_ptr<Entry> from;
    };
    struct Track {
        std::unique_ptr<Entry> current;
        std::deque<std::unique_ptr<Entry>> queue;
    };
    void applyEntry(Skeleton& sk, Entry& e, float alpha, bool attachments, int track);
    const SkeletonData* data_;
    std::vector<Track> tracks_;
};

// Draws the skeleton with SDL_RenderGeometry. (x, y) is the skeleton origin on
// the render target, scale converts skeleton units to pixels, y points down on
// screen. Textures must use premultiplied alpha (see makePremultipliedBlend).
void render(SDL_Renderer* r, const Skeleton& sk, const std::vector<SDL_Texture*>& pages, float x, float y,
            float scale, bool flipX = false, Uint8 alpha = 255);

SDL_BlendMode premultipliedBlend();

}  // namespace spl
