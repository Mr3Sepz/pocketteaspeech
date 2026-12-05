#include "spine/SpineLite.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

#include "nlohmann/json.hpp"

namespace spl {

using json = nlohmann::json;

namespace {

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

bool readFile(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

std::vector<int> parseInts(const std::string& v) {
    std::vector<int> r;
    std::stringstream ss(v);
    std::string item;
    while (std::getline(ss, item, ',')) r.push_back(std::atoi(trim(item).c_str()));
    return r;
}

Curve parseCurve(const json& key) {
    Curve c;
    auto it = key.find("curve");
    if (it == key.end()) return c;
    if (it->is_string() && it->get<std::string>() == "stepped") c.type = Curve::Stepped;
    else if (it->is_array() && it->size() == 4) {
        c.type = Curve::Bezier;
        c.cx1 = (*it)[0].get<float>();
        c.cy1 = (*it)[1].get<float>();
        c.cx2 = (*it)[2].get<float>();
        c.cy2 = (*it)[3].get<float>();
    }
    return c;
}

// Index of the last key with time <= t, or -1.
int findKey(const std::vector<float>& times, float t) {
    auto it = std::upper_bound(times.begin(), times.end(), t);
    return int(it - times.begin()) - 1;
}

// Interpolation factor between key i and i+1 at time t (0 if stepped).
float keyAlpha(const std::vector<float>& times, const std::vector<Curve>& curves, int i, float t) {
    if (i + 1 >= int(times.size())) return 0;
    float t0 = times[i], t1 = times[i + 1];
    if (t1 <= t0) return 0;
    float p = std::clamp((t - t0) / (t1 - t0), 0.0f, 1.0f);
    return curves[i].apply(p);
}

}  // namespace

float Curve::apply(float t) const {
    switch (type) {
        case Stepped: return 0;
        case Linear: return t;
        default: {
            // cubic bezier from (0,0) to (1,1); find s with x(s) = t by bisection
            auto bez = [](float p1, float p2, float s) {
                float u = 1 - s;
                return 3 * u * u * s * p1 + 3 * u * s * s * p2 + s * s * s;
            };
            float lo = 0, hi = 1, s = t;
            for (int i = 0; i < 20; ++i) {
                s = (lo + hi) / 2;
                if (bez(cx1, cx2, s) < t) lo = s;
                else hi = s;
            }
            return bez(cy1, cy2, s);
        }
    }
}

// ---------------------------------------------------------------- atlas

bool Atlas::load(const std::string& path, std::string* error) {
    std::string text;
    if (!readFile(path, text)) {
        if (error) *error = "cannot read " + path;
        return false;
    }
    std::stringstream ss(text);
    std::string line;
    AtlasRegion* region = nullptr;
    bool newPage = true;
    while (std::getline(ss, line)) {
        std::string t = trim(line);
        if (t.empty()) {
            newPage = true;
            region = nullptr;
            continue;
        }
        size_t colon = t.find(':');
        if (newPage) {
            pages.push_back({t, 0, 0, true});
            newPage = false;
            continue;
        }
        if (colon == std::string::npos) {  // region name
            regions[t] = AtlasRegion{};
            region = &regions[t];
            region->page = int(pages.size()) - 1;
            continue;
        }
        std::string key = trim(t.substr(0, colon)), val = trim(t.substr(colon + 1));
        if (!region) {
            AtlasPage& p = pages.back();
            if (key == "size") {
                auto v = parseInts(val);
                if (v.size() == 2) p.w = v[0], p.h = v[1];
            } else if (key == "filter") {
                p.linear = val.find("Linear") != std::string::npos;
            }
            continue;
        }
        if (key == "rotate") region->rotate = (val == "true" || val == "90");
        else if (key == "xy" || key == "size" || key == "orig" || key == "offset") {
            auto v = parseInts(val);
            if (v.size() != 2) continue;
            if (key == "xy") region->u = float(v[0]), region->v = float(v[1]);
            if (key == "size") region->w = v[0], region->h = v[1];
            if (key == "orig") region->origW = v[0], region->origH = v[1];
            if (key == "offset") region->offX = v[0], region->offY = v[1];
        }
    }
    // pixel coordinates -> normalized uv
    for (auto& [name, r] : regions) {
        const AtlasPage& p = pages[r.page];
        if (p.w <= 0 || p.h <= 0) continue;
        float x = r.u, y = r.v;
        int w = r.rotate ? r.h : r.w, h = r.rotate ? r.w : r.h;  // packed footprint
        r.u = x / p.w;
        r.v = y / p.h;
        r.u2 = (x + w) / p.w;
        r.v2 = (y + h) / p.h;
    }
    return !pages.empty();
}

// ---------------------------------------------------------------- skeleton data

const Animation* SkeletonData::findAnimation(const std::string& n) const {
    auto it = animationIndex.find(n);
    return it == animationIndex.end() ? nullptr : &animations[it->second];
}

bool SkeletonData::load(const std::string& dir, std::string* error) {
    auto fail = [&](const std::string& m) {
        if (error) *error = m;
        return false;
    };
    if (!atlas.load(dir + "/skeleton.atlas", error)) return false;
    std::string text;
    if (!readFile(dir + "/skeleton.json", text)) return fail("cannot read skeleton.json");
    json j = json::parse(text, nullptr, false);
    if (j.is_discarded()) return fail("skeleton.json is not valid JSON");

    std::unordered_map<std::string, int> boneIndex, slotIndex;
    for (const auto& b : j["bones"]) {
        BoneData bd;
        bd.name = b.value("name", "");
        std::string parent = b.value("parent", "");
        bd.parent = parent.empty() ? -1 : boneIndex.at(parent);
        bd.x = b.value("x", 0.0f);
        bd.y = b.value("y", 0.0f);
        bd.rotation = b.value("rotation", 0.0f);
        bd.scaleX = b.value("scaleX", 1.0f);
        bd.scaleY = b.value("scaleY", 1.0f);
        boneIndex[bd.name] = int(bones.size());
        bones.push_back(bd);
    }
    for (const auto& s : j["slots"]) {
        SlotData sd;
        sd.name = s.value("name", "");
        sd.bone = boneIndex.at(s.value("bone", "root"));
        if (s.contains("attachment") && s["attachment"].is_string()) sd.attachment = s["attachment"].get<std::string>();
        slotIndex[sd.name] = int(slots.size());
        slots.push_back(sd);
    }

    // skins: only "default" (3.6 writes skins as an object)
    const json& skins = j["skins"];
    const json* def = nullptr;
    if (skins.is_object() && skins.contains("default")) def = &skins["default"];
    if (!def) return fail("no default skin");
    for (auto& [slotName, atts] : def->items()) {
        auto si = slotIndex.find(slotName);
        if (si == slotIndex.end()) continue;
        for (auto& [attName, a] : atts.items()) {
            std::string type = a.value("type", "region");
            std::string path = a.value("path", attName);
            auto ri = atlas.regions.find(path);
            if (ri == atlas.regions.end()) {
                warnings.push_back("region missing: " + path);
                continue;
            }
            const AtlasRegion& reg = ri->second;
            Attachment at;
            at.name = attName;
            std::vector<float> regionUVs;
            if (type == "mesh") {
                regionUVs = a["uvs"].get<std::vector<float>>();
                at.verts = a["vertices"].get<std::vector<float>>();
                if (at.verts.size() != regionUVs.size()) {
                    warnings.push_back("weighted mesh not supported: " + attName);
                    continue;
                }
                at.tris = a["triangles"].get<std::vector<int>>();
            } else if (type == "region") {
                float w = a.value("width", 32.0f), h = a.value("height", 32.0f);
                float x = a.value("x", 0.0f), y = a.value("y", 0.0f);
                float rot = a.value("rotation", 0.0f) * float(M_PI) / 180.0f;
                float sx = a.value("scaleX", 1.0f), sy = a.value("scaleY", 1.0f);
                float cs = std::cos(rot), sn = std::sin(rot);
                const float corners[8] = {-w / 2, -h / 2, w / 2, -h / 2, w / 2, h / 2, -w / 2, h / 2};
                for (int i = 0; i < 4; ++i) {
                    float lx = corners[i * 2] * sx, ly = corners[i * 2 + 1] * sy;
                    at.verts.push_back(x + lx * cs - ly * sn);
                    at.verts.push_back(y + lx * sn + ly * cs);
                }
                regionUVs = {0, 1, 1, 1, 1, 0, 0, 0};
                at.tris = {0, 1, 2, 2, 3, 0};
            } else {
                warnings.push_back("attachment type not supported: " + type);
                continue;
            }
            // region uv -> page uv (rotated regions are stored turned by 90 degrees)
            float u = reg.u, v = reg.v, w = reg.u2 - reg.u, h = reg.v2 - reg.v;
            at.uvs.resize(regionUVs.size());
            for (size_t i = 0; i + 1 < regionUVs.size(); i += 2) {
                if (reg.rotate) {
                    at.uvs[i] = u + regionUVs[i + 1] * w;
                    at.uvs[i + 1] = v + h - regionUVs[i] * h;
                } else {
                    at.uvs[i] = u + regionUVs[i] * w;
                    at.uvs[i + 1] = v + regionUVs[i + 1] * h;
                }
            }
            at.region = reg.page;
            if (a.contains("color")) {
                std::string c = a["color"].get<std::string>();
                auto hx = [&](int i) { return Uint8(std::strtol(c.substr(i, 2).c_str(), nullptr, 16)); };
                if (c.size() >= 8) at.color = {hx(0), hx(2), hx(4), hx(6)};
            }
            slots[si->second].attachments[attName] = int(attachments.size());
            attachments.push_back(std::move(at));
        }
    }

    auto attIndex = [&](int slot, const std::string& name) {
        auto it = slots[slot].attachments.find(name);
        return it == slots[slot].attachments.end() ? -1 : it->second;
    };

    if (j.contains("animations")) {
        for (auto& [animName, a] : j["animations"].items()) {
            Animation an;
            an.name = animName;
            auto dur = [&](float t) { an.duration = std::max(an.duration, t); };
            if (a.contains("slots")) {
                for (auto& [slotName, tls] : a["slots"].items()) {
                    auto si = slotIndex.find(slotName);
                    if (si == slotIndex.end()) continue;
                    for (auto& [tlName, keys] : tls.items()) {
                        if (tlName != "attachment") {
                            warnings.push_back(animName + ": slot timeline '" + tlName + "' ignored");
                            continue;
                        }
                        AttachmentTimeline tl;
                        tl.slot = si->second;
                        for (const auto& k : keys) {
                            float t = k.value("time", 0.0f);
                            tl.times.push_back(t);
                            dur(t);
                            tl.attachment.push_back(k["name"].is_string() ? attIndex(tl.slot, k["name"].get<std::string>()) : -1);
                        }
                        an.attachments.push_back(std::move(tl));
                    }
                }
            }
            if (a.contains("bones")) {
                for (auto& [boneName, tls] : a["bones"].items()) {
                    auto bi = boneIndex.find(boneName);
                    if (bi == boneIndex.end()) continue;
                    for (auto& [tlName, keys] : tls.items()) {
                        if (tlName != "translate") {
                            warnings.push_back(animName + ": bone timeline '" + tlName + "' ignored");
                            continue;
                        }
                        TranslateTimeline tl;
                        tl.bone = bi->second;
                        for (const auto& k : keys) {
                            float t = k.value("time", 0.0f);
                            tl.times.push_back(t);
                            dur(t);
                            tl.curves.push_back(parseCurve(k));
                            tl.x.push_back(k.value("x", 0.0f));
                            tl.y.push_back(k.value("y", 0.0f));
                        }
                        an.translates.push_back(std::move(tl));
                    }
                }
            }
            if (a.contains("deform")) {
                for (auto& [skinName, slotsJ] : a["deform"].items()) {
                    if (skinName != "default") continue;
                    for (auto& [slotName, attsJ] : slotsJ.items()) {
                        auto si = slotIndex.find(slotName);
                        if (si == slotIndex.end()) continue;
                        for (auto& [attName, keys] : attsJ.items()) {
                            int ai = attIndex(si->second, attName);
                            if (ai < 0) continue;
                            size_t n = attachments[ai].verts.size();
                            DeformTimeline tl;
                            tl.slot = si->second;
                            tl.attachment = ai;
                            for (const auto& k : keys) {
                                float t = k.value("time", 0.0f);
                                tl.times.push_back(t);
                                dur(t);
                                tl.curves.push_back(parseCurve(k));
                                std::vector<float> off(n, 0.0f);
                                if (k.contains("vertices")) {
                                    int start = k.value("offset", 0);
                                    const auto& vs = k["vertices"];
                                    for (size_t i = 0; i < vs.size() && start + i < n; ++i) off[start + i] = vs[i].get<float>();
                                }
                                tl.offsets.push_back(std::move(off));
                            }
                            an.deforms.push_back(std::move(tl));
                        }
                    }
                }
            }
            if (a.contains("events")) {
                for (const auto& k : a["events"]) {
                    float t = k.value("time", 0.0f);
                    an.events.times.push_back(t);
                    an.events.names.push_back(k.value("name", ""));
                    dur(t);
                }
            }
            for (const char* other : {"drawOrder", "ik", "transform", "paths"})
                if (a.contains(other)) warnings.push_back(animName + ": '" + other + "' ignored");
            animationIndex[animName] = int(animations.size());
            animations.push_back(std::move(an));
        }
    }
    size_t slash = dir.find_last_of('/');
    name = slash == std::string::npos ? dir : dir.substr(slash + 1);
    return true;
}

// ---------------------------------------------------------------- skeleton

Skeleton::Skeleton(const SkeletonData* data) : data_(data) {
    bones.resize(data->bones.size());
    slots.resize(data->slots.size());
    setToSetupPose();
}

void Skeleton::setToSetupPose() {
    for (size_t i = 0; i < bones.size(); ++i) {
        bones[i].x = data_->bones[i].x;
        bones[i].y = data_->bones[i].y;
    }
    for (size_t i = 0; i < slots.size(); ++i) {
        const SlotData& sd = data_->slots[i];
        auto it = sd.attachments.find(sd.attachment);
        slots[i].attachment = sd.attachment.empty() || it == sd.attachments.end() ? -1 : it->second;
        slots[i].deform.clear();
    }
}

void Skeleton::updateWorld() {
    for (size_t i = 0; i < bones.size(); ++i) {
        const BoneData& bd = data_->bones[i];
        BonePose& p = bones[i];
        float rot = bd.rotation * float(M_PI) / 180.0f;
        float la = std::cos(rot) * bd.scaleX, lb = -std::sin(rot) * bd.scaleY;
        float lc = std::sin(rot) * bd.scaleX, ld = std::cos(rot) * bd.scaleY;
        if (bd.parent < 0) {
            p.a = la, p.b = lb, p.c = lc, p.d = ld, p.wx = p.x, p.wy = p.y;
        } else {
            const BonePose& q = bones[bd.parent];
            p.wx = q.a * p.x + q.b * p.y + q.wx;
            p.wy = q.c * p.x + q.d * p.y + q.wy;
            p.a = q.a * la + q.b * lc;
            p.b = q.a * lb + q.b * ld;
            p.c = q.c * la + q.d * lc;
            p.d = q.c * lb + q.d * ld;
        }
    }
}

// ---------------------------------------------------------------- animation state

bool AnimationState::setAnimation(int track, const std::string& name, bool loop) {
    const Animation* a = data_->findAnimation(name);
    if (!a) return false;
    if (int(tracks_.size()) <= track) tracks_.resize(track + 1);
    Track& tr = tracks_[track];
    auto e = std::make_unique<Entry>();
    e->anim = a;
    e->loop = loop;
    if (tr.current) {
        e->mixDuration = data_->defaultMix;
        tr.current->from.reset();  // only one level of mixing
        e->from = std::move(tr.current);
    }
    tr.current = std::move(e);
    tr.queue.clear();
    return true;
}

bool AnimationState::addAnimation(int track, const std::string& name, bool loop, float delay) {
    const Animation* a = data_->findAnimation(name);
    if (!a) return false;
    if (int(tracks_.size()) <= track) tracks_.resize(track + 1);
    Track& tr = tracks_[track];
    if (!tr.current && tr.queue.empty()) return setAnimation(track, name, loop);
    const Entry* last = tr.queue.empty() ? tr.current.get() : tr.queue.back().get();
    auto e = std::make_unique<Entry>();
    e->anim = a;
    e->loop = loop;
    // delay is measured from the start of the previous entry; <= 0 means
    // "when the previous one ends" (minus the mix time)
    e->delay = delay > 0 ? delay : std::max(0.0f, last->anim->duration + delay - data_->defaultMix);
    tr.queue.push_back(std::move(e));
    return true;
}

void AnimationState::clearTrack(int track) {
    if (track < int(tracks_.size())) {
        tracks_[track].current.reset();
        tracks_[track].queue.clear();
    }
}

std::string AnimationState::current(int track) const {
    if (track < int(tracks_.size()) && tracks_[track].current) return tracks_[track].current->anim->name;
    return "";
}

void AnimationState::update(float dt) {
    for (Track& tr : tracks_) {
        if (!tr.current) continue;
        Entry& e = *tr.current;
        e.time += dt;
        if (e.from) {
            e.from->time += dt;
            e.mixTime += dt;
            if (e.mixTime >= e.mixDuration) e.from.reset();
        }
        if (!tr.queue.empty() && e.time >= tr.queue.front()->delay) {
            auto next = std::move(tr.queue.front());
            tr.queue.pop_front();
            next->mixDuration = data_->defaultMix;
            tr.current->from.reset();
            next->from = std::move(tr.current);
            tr.current = std::move(next);
        }
    }
}

void AnimationState::applyEntry(Skeleton& sk, Entry& e, float alpha, bool attachments, int track) {
    const Animation& an = *e.anim;
    float t = e.time;
    if (an.duration > 0) t = e.loop ? std::fmod(t, an.duration) : std::min(t, an.duration);

    if (attachments) {
        for (const auto& tl : an.attachments) {
            int k = findKey(tl.times, t);
            if (k < 0) continue;
            SlotPose& sp = sk.slots[tl.slot];
            if (sp.attachment != tl.attachment[k]) {
                // A new attachment starts without deform (like Spine's Slot.setAttachment).
                // Keeping the old offsets made a new head mesh fade in from the old
                // shape while mouth/eyes did not - the "mouth left behind" bug.
                sp.attachment = tl.attachment[k];
                sp.deform.clear();
            }
        }
    }
    for (const auto& tl : an.translates) {
        int k = findKey(tl.times, t);
        if (k < 0) continue;
        float f = keyAlpha(tl.times, tl.curves, k, t);
        size_t k2 = std::min<size_t>(k + 1, tl.times.size() - 1);
        float x = tl.x[k] + (tl.x[k2] - tl.x[k]) * f;
        float y = tl.y[k] + (tl.y[k2] - tl.y[k]) * f;
        const BoneData& bd = sk.data()->bones[tl.bone];
        BonePose& p = sk.bones[tl.bone];
        p.x += (bd.x + x - p.x) * alpha;
        p.y += (bd.y + y - p.y) * alpha;
    }
    for (const auto& tl : an.deforms) {
        SlotPose& sp = sk.slots[tl.slot];
        if (sp.attachment != tl.attachment) continue;
        int k = findKey(tl.times, t);
        if (k < 0) continue;
        float f = keyAlpha(tl.times, tl.curves, k, t);
        size_t k2 = std::min<size_t>(k + 1, tl.times.size() - 1);
        const auto& o1 = tl.offsets[k];
        const auto& o2 = tl.offsets[k2];
        // No deform on this attachment yet (setup pose, or the attachment was
        // just switched): apply the target fully instead of fading in from the
        // setup shape, as Spine does.
        float a = alpha;
        if (sp.deform.size() != o1.size()) {
            sp.deform.assign(o1.size(), 0.0f);
            a = 1.0f;
        }
        for (size_t i = 0; i < o1.size(); ++i) {
            float target = o1[i] + (o2[i] - o1[i]) * f;
            sp.deform[i] += (target - sp.deform[i]) * a;
        }
    }
    // events between last applied time and now (with loop wrap)
    if (onEvent && !an.events.times.empty() && alpha >= 1.0f) {
        float last = e.lastTime;
        auto fire = [&](float from, float to) {
            for (size_t i = 0; i < an.events.times.size(); ++i) {
                float et = an.events.times[i];
                if (et > from && et <= to) onEvent(track, an.events.names[i]);
            }
        };
        if (last < 0) fire(-1, t);
        else if (t >= last) fire(last, t);
        else {  // wrapped
            fire(last, an.duration);
            fire(-1, t);
        }
        e.lastTime = t;
    }
}

void AnimationState::apply(Skeleton& sk) {
    sk.setToSetupPose();
    for (size_t ti = 0; ti < tracks_.size(); ++ti) {
        Track& tr = tracks_[ti];
        if (!tr.current) continue;
        Entry& e = *tr.current;
        if (e.from) {
            applyEntry(sk, *e.from, 1.0f, true, int(ti));
            float alpha = e.mixDuration > 0 ? std::min(1.0f, e.mixTime / e.mixDuration) : 1.0f;
            applyEntry(sk, e, alpha, true, int(ti));  // new attachments switch at once
        } else {
            applyEntry(sk, e, 1.0f, true, int(ti));
        }
    }
    sk.updateWorld();
}

// ---------------------------------------------------------------- render

SDL_BlendMode premultipliedBlend() {
    static SDL_BlendMode mode = SDL_ComposeCustomBlendMode(
        SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD,
        SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD);
    return mode;
}

void render(SDL_Renderer* r, const Skeleton& sk, const std::vector<SDL_Texture*>& pages, float x, float y,
            float scale, bool flipX, Uint8 alpha) {
    const SkeletonData& data = *sk.data();
    std::vector<SDL_Vertex> verts;
    std::vector<int> idx;
    int page = -1;
    auto flush = [&]() {
        if (page >= 0 && page < int(pages.size()) && !idx.empty())
            SDL_RenderGeometry(r, pages[page], verts.data(), int(verts.size()), idx.data(), int(idx.size()));
        verts.clear();
        idx.clear();
    };
    float sx = flipX ? -scale : scale;
    for (size_t si = 0; si < sk.slots.size(); ++si) {
        const SlotPose& sp = sk.slots[si];
        if (sp.attachment < 0) continue;
        const Attachment& at = data.attachments[sp.attachment];
        if (at.region != page) {
            flush();
            page = at.region;
        }
        const BonePose& b = sk.bones[data.slots[si].bone];
        int base = int(verts.size());
        bool deform = sp.deform.size() == at.verts.size();
        // premultiplied: scale rgb by alpha too
        float fa = (at.color.a / 255.0f) * (alpha / 255.0f);
        SDL_Color col{Uint8(at.color.r * fa), Uint8(at.color.g * fa), Uint8(at.color.b * fa), Uint8(255 * fa)};
        for (size_t i = 0; i + 1 < at.verts.size(); i += 2) {
            float lx = at.verts[i] + (deform ? sp.deform[i] : 0);
            float ly = at.verts[i + 1] + (deform ? sp.deform[i + 1] : 0);
            float wx = b.a * lx + b.b * ly + b.wx;
            float wy = b.c * lx + b.d * ly + b.wy;
            SDL_Vertex v;
            v.position = {x + wx * sx, y - wy * scale};
            v.color = col;
            v.tex_coord = {at.uvs[i], at.uvs[i + 1]};
            verts.push_back(v);
        }
        for (int t : at.tris) idx.push_back(base + t);
    }
    flush();
}

}  // namespace spl
