#include "scene/BarScene.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <functional>

#include "nlohmann/json.hpp"
#include "stb/stb_image.h"

using json = nlohmann::json;

namespace scene {

namespace {

constexpr float kPPU = 100.0f;  // pixels per Unity unit (all sprites of the game)

bool loadJson(const std::string& path, json& out) {
    std::ifstream f(path);
    if (!f) return false;
    out = json::parse(f, nullptr, false);
    return !out.is_discarded();
}

float fnum(const json& j, const char* k, float d = 0) {
    auto it = j.find(k);
    return it != j.end() && it->is_number() ? it->get<float>() : d;
}

}  // namespace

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

bool BarScene::load(SDL_Renderer* r, const std::string& baked, std::string* error) {
    r_ = r;
    baked_ = baked;
    auto fail = [&](const std::string& m) {
        if (error) *error = m;
        return false;
    };
    json hier, comps, sprites, spineIdx, chars;
    if (!loadJson(baked + "/raw/hierarchy/level5.json", hier)) return fail("raw/hierarchy/level5.json missing");
    if (!loadJson(baked + "/raw/components/level5.json", comps)) return fail("raw/components/level5.json missing (brewkit step components)");
    if (!loadJson(baked + "/tex/sprites.json", sprites)) return fail("tex/sprites.json missing");
    loadJson(baked + "/spine/index.json", spineIdx);
    loadJson(baked + "/raw/objects/TG_ScriptableCharacterData.json", chars);

    std::map<std::string, std::string> transformOfGo;
    for (auto& [id, e] : hier.items())
        if (e.value("kind", "") == "transform" && e["go"].is_string()) transformOfGo[e["go"].get<std::string>()] = id;
    std::map<std::string, json> spriteRendererOfGo;
    for (auto& [id, c] : comps.items())
        if (c.value("type", "") == "SpriteRenderer" && c["go"].is_string()) spriteRendererOfGo[c["go"].get<std::string>()] = c["fields"];

    // walk a subtree, accumulating position and scale (no rotations in these parts)
    std::function<void(const std::string&, float, float, float, float, bool, bool)> walk;
    walk = [&](const std::string& tid, float px, float py, float psx, float psy, bool active, bool collectSprites) {
        const json& t = hier[tid];
        const json& go = hier[t["go"].get<std::string>()];
        bool act = active && go.value("active", true);
        float x = px + fnum(t["pos"], "x") * psx, y = py + fnum(t["pos"], "y") * psy;
        float sx = psx * fnum(t["scale"], "x", 1), sy = psy * fnum(t["scale"], "y", 1);
        std::string name = go.value("name", "");
        if (!collectSprites) {
            seats_[name] = {x, y};
            seatNameById_[tid] = name;
            if (name == "Middle Left") seatScale_ = sx;
        }
        auto sr = spriteRendererOfGo.find(t["go"].get<std::string>());
        if (collectSprites && act && sr != spriteRendererOfGo.end()) {
            const json& f = sr->second;
            std::string sid = f.value("m_Sprite", json()).is_string() ? f["m_Sprite"].get<std::string>() : "";
            auto sp = sprites.find(sid);
            if (sp != sprites.end()) {
                SpriteDraw d;
                d.file = baked + "/" + (*sp)["file"].get<std::string>();
                d.x = x, d.y = y, d.sx = sx, d.sy = sy;
                d.pivotX = (*sp)["pivot"][0].get<float>();
                d.pivotY = (*sp)["pivot"][1].get<float>();
                d.w = (*sp)["w"].get<int>();
                d.h = (*sp)["h"].get<int>();
                d.layer = f.value("m_SortingLayer", 0);
                d.order = f.value("m_SortingOrder", 0);
                d.alpha = f.contains("m_Color") ? fnum(f["m_Color"], "a", 1) : 1;
                sprites_.push_back(d);
            }
        }
        for (const auto& c : t["children"])
            if (c.is_string() && hier.contains(c.get<std::string>()))
                walk(c.get<std::string>(), x, y, sx, sy, act, collectSprites);
    };
    auto rootsNamed = [&](const std::string& n) {
        std::vector<std::string> out;
        for (auto& [id, e] : hier.items())
            if (e.value("kind", "") == "go" && e.value("name", "") == n) {
                auto it = transformOfGo.find(id);
                if (it != transformOfGo.end()) out.push_back(it->second);
            }
        return out;
    };
    for (const auto& t : rootsNamed("InGameBackground")) walk(t, 0, 0, 1, 1, true, true);
    for (const auto& t : rootsNamed("Stage")) walk(t, 0, 0, 1, 1, true, false);
    std::stable_sort(sprites_.begin(), sprites_.end(), [](const SpriteDraw& a, const SpriteDraw& b) {
        return a.layer != b.layer ? a.layer < b.layer : a.order < b.order;
    });
    for (auto& s : sprites_) s.tex = loadTexture(r_, s.file, false, false);

    // character key -> skeleton folder
    std::map<std::string, std::string> dirByAsset;
    std::map<std::string, float> mixByAsset;
    if (spineIdx.is_object())
        for (auto& [name, e] : spineIdx.items()) {
            dirByAsset[e.value("dataAsset", "")] = baked + "/spine/" + name;
            mixByAsset[e.value("dataAsset", "")] = fnum(e, "defaultMix");
        }
    if (chars.is_array())
        for (const auto& o : chars) {
            const json& f = o["fields"];
            std::string key = f.value("characterNameKey", "");
            std::string asset = f.value("skeletonDataCharacter", json()).is_string() ? f["skeletonDataCharacter"].get<std::string>() : "";
            if (dirByAsset.count(asset)) {
                skeletonDirByKey_[key] = dirByAsset[asset];
                mixByKey_[key] = mixByAsset[asset];
            }
        }
    SDL_Log("bar scene: %zu sprites, %zu stage positions, %zu characters", sprites_.size(), seats_.size(),
            skeletonDirByKey_.size());
    return !sprites_.empty();
}

bool BarScene::seatPosition(const std::string& seat, float& x, float& y) const {
    auto it = seats_.find(seat);
    if (it == seats_.end()) return false;
    x = it->second.first;
    y = it->second.second;
    return true;
}

Actor* BarScene::actor(const std::string& key) {
    auto it = actors_.find(key);
    if (it != actors_.end()) return it->second.get();
    auto dir = skeletonDirByKey_.find(key);
    if (dir == skeletonDirByKey_.end()) return nullptr;
    auto a = std::make_unique<Actor>();
    a->key = key;
    a->data = std::make_unique<spl::SkeletonData>();
    std::string err;
    if (!a->data->load(dir->second, &err)) {
        SDL_Log("character %s: %s", key.c_str(), err.c_str());
        return nullptr;
    }
    a->data->defaultMix = mixByKey_[key];
    for (const auto& p : a->data->atlas.pages) a->pages.push_back(loadTexture(r_, dir->second + "/" + p.file, p.linear, true));
    a->skeleton = std::make_unique<spl::Skeleton>(a->data.get());
    a->state = std::make_unique<spl::AnimationState>(a->data.get());
    Actor* raw = a.get();
    actors_[key] = std::move(a);
    return raw;
}

void BarScene::place(const std::string& key, const std::string& seat, const std::string& animation, bool loop) {
    Actor* a = actor(key);
    if (!a) return;
    a->seat = seat;
    a->visible = !seat.empty();
    if (!animation.empty() && !a->state->setAnimation(0, animation, loop))
        SDL_Log("character %s: no animation %s", key.c_str(), animation.c_str());
}

void BarScene::update(float dt) {
    for (auto& [k, a] : actors_)
        if (a->visible) a->state->update(dt);
}

std::string BarScene::seatNameById(const std::string& id) const {
    auto it = seatNameById_.find(id);
    return it == seatNameById_.end() ? "" : it->second;
}

void BarScene::worldToView(float wx, float wy, float& px, float& py) const {
    px = (wx - lastLeft_) * kPPU;
    py = (lastTop_ - wy) * kPPU;
}

Camera BarScene::seatCamera(const std::string& seat) const {
    // the original's per-seat cameras: centre (seat x, 0.1), orthographic size 1.4
    float x = 0, y = 0;
    seatPosition(seat, x, y);
    return {x, 0.1f, 1.4f};
}

Camera BarScene::frameActors(float aspect) const {
    Camera c = normal();
    float minX = 1e9f, maxX = -1e9f;
    for (const auto& [k, a] : actors_) {
        float x, y;
        if (!a->visible || !seatPosition(a->seat, x, y)) continue;
        minX = std::min(minX, x - 0.95f);  // a character is about 1.9 units wide
        maxX = std::max(maxX, x + 0.95f);
    }
    if (minX > maxX) return c;
    c.x = (minX + maxX) / 2;
    float halfW = (maxX - minX) / 2;
    float needOrtho = halfW / aspect;
    if (needOrtho > c.ortho) {
        // zoom out; keep the bottom edge (counter) where it is
        float bottom = c.y - c.ortho;
        c.ortho = needOrtho;
        c.y = bottom + c.ortho;
    }
    return c;
}

SDL_Rect BarScene::draw(const Camera& cam, float aspect) {
    int viewH = int(std::lround(cam.ortho * 2 * kPPU));
    int viewW = int(std::lround(viewH * aspect));
    float left = cam.x - viewW / (2 * kPPU), top = cam.y + viewH / (2 * kPPU);
    lastLeft_ = left;
    lastTop_ = top;
    auto toPx = [&](float wx, float wy, float& px, float& py) {
        px = (wx - left) * kPPU;
        py = (top - wy) * kPPU;
    };
    SDL_Rect clip{0, 0, viewW, viewH};
    SDL_RenderSetClipRect(r_, &clip);
    SDL_SetRenderDrawColor(r_, 10, 8, 12, 255);
    SDL_RenderFillRect(r_, &clip);

    // characters are drawn in sorting layer 7 ("Bar") with order 1: on top of the
    // counter, so arms and cups rest on it. Seat transforms carry a scale of 0.9.
    auto drawActors = [&]() {
        for (auto& [k, a] : actors_) {
            float x, y;
            if (!a->visible || !seatPosition(a->seat, x, y)) continue;
            a->state->apply(*a->skeleton);
            for (size_t i = 0; i < a->skeleton->slots.size(); ++i)
                if (a->hiddenSlots.count(a->data->slots[i].name)) a->skeleton->slots[i].attachment = -1;
            float px, py;
            toPx(x, y, px, py);
            spl::render(r_, *a->skeleton, a->pages, std::round(px), std::round(py), seatScale_, false,
                        Uint8(std::clamp(a->alpha, 0.0f, 1.0f) * 255));
        }
    };
    bool actorsDrawn = false;
    for (const SpriteDraw& s : sprites_) {
        if (!actorsDrawn && (s.layer > 7 || (s.layer == 7 && s.order >= 1))) {
            drawActors();
            actorsDrawn = true;
        }
        if (!s.tex) continue;
        float w = s.w * std::fabs(s.sx), h = s.h * std::fabs(s.sy);
        float px, py;
        toPx(s.x, s.y, px, py);
        SDL_FRect dst{px - s.pivotX * w, py - (1 - s.pivotY) * h, w, h};
        if (dst.x > viewW || dst.y > viewH || dst.x + w < 0 || dst.y + h < 0) continue;
        dst.x = std::round(dst.x);
        dst.y = std::round(dst.y);
        SDL_SetTextureAlphaMod(s.tex, Uint8(s.alpha * 255));
        int flip = (s.sx < 0 ? SDL_FLIP_HORIZONTAL : 0) | (s.sy < 0 ? SDL_FLIP_VERTICAL : 0);
        SDL_RenderCopyExF(r_, s.tex, nullptr, &dst, 0, nullptr, SDL_RendererFlip(flip));
    }
    if (!actorsDrawn) drawActors();
    SDL_RenderSetClipRect(r_, nullptr);
    return clip;
}

}  // namespace scene
