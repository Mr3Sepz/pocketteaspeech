#include "game/InGame.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>

#include "nlohmann/json.hpp"
#include "stb/stb_image_write.h"

using json = nlohmann::json;

namespace game {

namespace {

bool loadJson(const std::string& path, json& out) {
    std::ifstream f(path);
    if (!f) return false;
    out = json::parse(f, nullptr, false);
    return !out.is_discarded();
}

std::string jstr(const json& j, const char* k) {
    auto it = j.find(k);
    return it != j.end() && it->is_string() ? it->get<std::string>() : "";
}

SDL_Color jcolor(const json& c) {
    auto ch = [&](const char* k) { return Uint8(std::clamp(c.value(k, 1.0f), 0.0f, 1.0f) * 255); };
    return {ch("r"), ch("g"), ch("b"), 255};
}

float ease(float t) { return t < 0.5f ? 2 * t * t : 1 - std::pow(-2 * t + 2, 2.0f) / 2; }

const SDL_Color kWhite{240, 240, 240, 255};
const SDL_Color kPanel{24, 22, 28, 235};
const SDL_Color kBorder{90, 86, 100, 255};

void fillRect(SDL_Renderer* r, int x, int y, int w, int h, SDL_Color c) {
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    SDL_Rect q{x, y, w, h};
    SDL_RenderFillRect(r, &q);
}

// panel with cut corners and a 2 px border (pixel-art look)
void panel(SDL_Renderer* r, SDL_Rect b, SDL_Color fill, SDL_Color border) {
    fillRect(r, b.x + 3, b.y, b.w - 6, b.h, border);
    fillRect(r, b.x, b.y + 3, b.w, b.h - 6, border);
    fillRect(r, b.x + 1, b.y + 1, b.w - 2, b.h - 2, border);
    fillRect(r, b.x + 3, b.y + 2, b.w - 6, b.h - 4, fill);
    fillRect(r, b.x + 2, b.y + 3, b.w - 4, b.h - 6, fill);
}

void triangle(SDL_Renderer* r, float x0, float y0, float x1, float y1, float x2, float y2, SDL_Color c) {
    SDL_Vertex v[3];
    float xs[3] = {x0, x1, x2}, ys[3] = {y0, y1, y2};
    for (int i = 0; i < 3; ++i) {
        v[i].position = {xs[i], ys[i]};
        v[i].color = c;
        v[i].tex_coord = {0, 0};
    }
    SDL_RenderGeometry(r, nullptr, v, 3, nullptr, 0);
}

}  // namespace

bool InGame::init(std::string* error) {
    if (!data_.load(o_.baked, o_.lang, error)) return false;
    if (!bar_.load(r_, o_.baked, error)) return false;
    // German and English use PixelMplus12 in the original (uiLocalization font rows)
    if (!font_.load(r_, o_.baked + "/fonts/PixelMplus12-Regular.ttf", 12)) {
        if (error) *error = "fonts/PixelMplus12-Regular.ttf missing";
        return false;
    }
    json cs, cd, ing, sprites;
    loadJson(o_.baked + "/raw/objects/CharacterSpine.json", cs);
    loadJson(o_.baked + "/raw/objects/TG_ScriptableCharacterData.json", cd);
    loadJson(o_.baked + "/raw/objects/TG_ScriptableIngredient.json", ing);
    loadJson(o_.baked + "/tex/sprites.json", sprites);
    std::map<std::string, std::string> keyByData;
    for (const auto& o : cd) keyByData[jstr(o, "id")] = o["fields"].value("characterNameKey", "");
    for (const auto& o : cs) {
        const json& f = o["fields"];
        CharInfo ci;
        ci.key = keyByData[jstr(f, "characterDataAsset")];
        ci.nameText = jstr(f, "nameText");
        ci.unknownName = jstr(f, "unknownName");
        if (f.contains("nameColor")) ci.color = jcolor(f["nameColor"]);
        chars_[jstr(o, "id")] = ci;
    }
    for (const auto& o : ing) {
        const json& f = o["fields"];
        std::string sid = jstr(f, "icon");
        if (sprites.contains(sid))
            ingredientIcons_[f.value("ingredientType", 0)] =
                scene::loadTexture(r_, o_.baked + "/" + sprites[sid]["file"].get<std::string>(), false, false);
    }
    // ingredient grid: bases first, then mix ingredients
    for (int i = 1; i < story::IngredientCount; ++i)
        if (data_.ingredients[i].base && !data_.ingredients[i].mix) brewGrid_.push_back(i);
    for (int i = 1; i < story::IngredientCount; ++i)
        if (data_.ingredients[i].mix) brewGrid_.push_back(i);

    for (const auto& k : data_.arcKeys) state_.arcs[k] = 0;
    state_.baristaName = o_.baristaName;
    state_.unlockedCharacters.insert("freya");  // known from the start
    vm_ = std::make_unique<story::VM>(data_, state_);
    vm_->onCommand = [this](const story::Command& c, const story::Block&) { onCommand(c); };
    vm_->onTrace = [](const std::string& t) { SDL_Log("%s", t.c_str()); };
    layout();
    return true;
}

void InGame::layout() {
    SDL_GetRendererOutputSize(r_, &outW_, &outH_);
    // dialogue bar: a quarter of the screen height (120 px at 480)
    int panelH = std::max(96, outH_ / 4);
    textScale_ = std::max(1, outH_ / 240);
    sceneRect_ = {0, 0, outW_, outH_ - panelH};
    panelRect_ = {0, outH_ - panelH, outW_, panelH};
    if (o_.layout == "full") {
        // whole 16:9 scene: original camera (ortho 2.0) in the scene area
        baseOrtho_ = 2.0f;
        int h = std::min(sceneRect_.h, outW_ * 9 / 16);
        sceneRect_ = {0, (outH_ - panelH - h) / 2, outW_, h};
        bottomY_ = -2.2f;
    } else {
        // 1 art pixel = 1 screen pixel (integer multiples on bigger screens)
        int k = std::max(1, sceneRect_.h / 360);
        baseOrtho_ = sceneRect_.h / float(k) / 200.0f;
        bottomY_ = -2.05f;
    }
    if (art_) SDL_DestroyTexture(art_);
    art_ = SDL_CreateTexture(r_, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, 1600, 1000);
    SDL_SetTextureScaleMode(art_, SDL_ScaleModeLinear);
    cam_ = {0, bottomY_ + baseOrtho_, baseOrtho_};
    camTo_ = cam_;
}

void InGame::startDay(int day) {
    day_ = day;
    state_.day = day - 1;
    state_.boundKey = "BIGININGDAY";
    int fc = data_.flowchartByLocId.at("Day" + std::to_string(day));
    vm_->start(fc, day == 1 ? "Chapter1" : "Newspaper");
    SDL_Log("day %d", day);
}

void InGame::step() {
    while (!waitingSay_ && !waitingBrew_ && !finished_) {
        story::Event e = vm_->run();
        switch (e.type) {
            case story::Event::Say: {
                Speaker sp;
                auto ci = chars_.find(e.character);
                if (ci != chars_.end()) {
                    sp.color = ci->second.color;
                    if (ci->second.key.empty() && ci->second.nameText == "Barista") {
                        sp.barista = true;
                        sp.name = state_.baristaName;
                    } else {
                        sp.actorKey = ci->second.key;
                        bool known = state_.unlockedCharacters.count(ci->second.key) > 0;
                        sp.name = known || ci->second.key.empty() ? ci->second.nameText : "????";
                    }
                }
                speaker_ = sp;
                sayText_ = e.text;
                lines_ = font_.wrap(e.text, panelRect_.w - 60, textScale_);
                shown_ = 0;
                autoTimer_ = 0;
                waitingSay_ = true;
                if (!sp.actorKey.empty()) focusSpeaker(sp.actorKey);
                break;
            }
            case story::Event::Brew:
                brewEvent_ = e.brew;
                autoTimer_ = 0;
                brewShotFrame_ = frame_ + 60;
                brewSlots_.clear();
                latte_ = false;
                cursor_ = 0;
                waitingBrew_ = true;
                break;
            case story::Event::BlockEnded:
                if (e.message == "Newspaper") {
                    vm_->start(data_.flowchartByLocId.at("Day" + std::to_string(day_)), "Chapter" + std::to_string(day_) + "-1");
                } else {
                    finished_ = true;
                    finishedMessage_ = "end of block " + e.message;
                }
                break;
            case story::Event::EndDay:
                if (day_ < 14) {
                    for (auto& [k, a] : bar_.actors()) a->visible = false;
                    startDay(day_ + 1);
                } else {
                    finished_ = true;
                }
                break;
            case story::Event::EndGame:
            case story::Event::EndingNotif:
            case story::Event::Error:
                finished_ = true;
                finishedMessage_ = e.message;
                break;
        }
    }
}

void InGame::onCommand(const story::Command& c) {
    if (c.type == "PortraitSpine") portrait(c);
    else if (c.type == "TG_CameraZoomCommand") cameraCommand(c);
}

void InGame::portrait(const story::Command& c) {
    const json& a = c.args;
    auto ci = chars_.find(jstr(a, "characterSpine"));
    if (ci == chars_.end() || ci->second.key.empty()) return;
    const std::string& key = ci->second.key;
    int display = a.value("display", 0);  // 1 show, 2 hide, 3 replace, 4 to front
    scene::Actor* act = bar_.actor(key);
    if (!act) return;
    if (display == 2) {
        act->visible = false;
        autoCamera();
        return;
    }
    std::string seat = bar_.seatNameById(jstr(a, "toPosition"));
    if (!seat.empty() && (seat != act->seat || !act->visible)) {
        bool wasVisible = act->visible;
        act->seat = seat;
        act->visible = true;
        if (!wasVisible) {
            act->alpha = 0;  // fade in (0.5 s in the original)
            // defaults of the character prefab: cup hidden, phone shown
            act->hiddenSlots = {"Cup"};
        }
        autoCamera();
    } else if (display == 1 && !act->visible) {
        act->visible = true;
    }
    // drink / phone: 0 keep, 1 show, 2 hide
    auto item = [&](const char* field, const char* slot) {
        int v = a.value(field, 0);
        if (v == 1) act->hiddenSlots.erase(slot);
        else if (v == 2) act->hiddenSlots.insert(slot);
    };
    item("showDrink", "Cup");
    item("showPhone", "Smartphone");
    // animations: first entry per track replaces, further ones are queued after 2 s (as the original)
    std::set<int> tracks;
    for (const auto& an : a.value("animationList", json::array())) {
        int track = an.value("trackID", 0);
        std::string name = jstr(an, "animationName");
        bool loop = an.value("loop", 0) != 0;
        if (name.empty()) continue;
        if (!tracks.count(track)) {
            if (act->state->setAnimation(track, name, loop)) tracks.insert(track);
        } else {
            act->state->addAnimation(track, name, loop, 2.0f);
        }
    }
}

void InGame::cameraCommand(const story::Command& c) {
    int type = c.args.value("type", 0);  // 0 auto, 1 zoom on a seat
    float dur = c.args.value("useCustomtweenTime", 0) ? c.args.value("tweenTime", 1.2f) : 1.2f;
    if (type == 1) {
        int pos = c.args.value("postion", 0);
        static const char* names[] = {"Middle Left", "Middle Right", "Left", "Right", "Offscreen Left", "Offscreen Right", "Middle", "Middle"};
        float x = 0, y = 0;
        bar_.seatPosition(names[std::clamp(pos, 0, 7)], x, y);
        float ortho = 1.6f * baseOrtho_ / 2.0f;  // the original zooms from 2.0 to 1.6
        float off = std::fabs(x) > 0.01f ? (x < 0 ? 0.1f : -0.1f) : 0;
        camFrom_ = cam_;
        camTo_ = {x + off, bottomY_ + ortho, ortho};
        camT_ = 0;
        camDur_ = dur;
    } else {
        autoCamera();
    }
}

void InGame::autoCamera() {
    // centre on everyone who sits at the bar
    float minX = 1e9f, maxX = -1e9f;
    for (auto& [k, a] : bar_.actors()) {
        float x, y;
        if (!a->visible || !bar_.seatPosition(a->seat, x, y) || std::fabs(x) > 4) continue;
        minX = std::min(minX, x);
        maxX = std::max(maxX, x);
    }
    scene::Camera t{0, bottomY_ + baseOrtho_, baseOrtho_};
    if (minX <= maxX) t.x = (minX + maxX) / 2;
    camFrom_ = cam_;
    camTo_ = t;
    camT_ = 0;
    camDur_ = 1.2f;
}

void InGame::focusSpeaker(const std::string& key) {
    // pan just enough that the speaker is completely visible
    auto it = bar_.actors().find(key);
    if (it == bar_.actors().end() || !it->second->visible) return;
    float x, y;
    if (!bar_.seatPosition(it->second->seat, x, y)) return;
    scene::Camera t = camTo_;
    float halfW = t.ortho * float(sceneRect_.w) / float(sceneRect_.h);
    float need = 0.95f * bar_.seatScale();
    if (x - need < t.x - halfW) t.x = x - need + halfW;
    if (x + need > t.x + halfW) t.x = x + need - halfW;
    if (std::fabs(t.x - camTo_.x) > 0.001f) {
        camFrom_ = cam_;
        camTo_ = t;
        camT_ = 0;
        camDur_ = 0.6f;
    }
}

void InGame::update(float dt) {
    if (camT_ < 1) {
        camT_ = camDur_ > 0 ? std::min(1.0f, camT_ + dt / camDur_) : 1;
        float e = ease(camT_);
        cam_.x = camFrom_.x + (camTo_.x - camFrom_.x) * e;
        cam_.y = camFrom_.y + (camTo_.y - camFrom_.y) * e;
        cam_.ortho = camFrom_.ortho + (camTo_.ortho - camFrom_.ortho) * e;
    }
    for (auto& [k, a] : bar_.actors())
        if (a->visible && a->alpha < 1) a->alpha = std::min(1.0f, a->alpha + dt / 0.5f);
    bar_.update(dt);
    if (waitingSay_) {
        shown_ += dt * 45.0f;  // characters per second
        if (o_.autoplay) {
            size_t total = text::utf8(sayText_).size();
            if (shown_ >= total) {
                autoTimer_ += dt;
                if (autoTimer_ > 0.4f) handleButton(SDL_CONTROLLER_BUTTON_A);
            }
        }
    }
    if (waitingBrew_ && o_.autoplay) autoTimer_ += dt;
    if (waitingBrew_ && o_.autoplay && autoTimer_ > 1.5f) {  // show the brewing screen for a moment
        // pick the branch with the most affection, like --story-test best
        std::map<int, story::Brew> byBranch;
        for (const auto& b : story::possibleBrews(data_, *brewEvent_)) {
            int br = story::evaluateBrew(data_, state_, *brewEvent_, b);
            if (!byBranch.count(br) || (!b.latteArt && byBranch[br].latteArt)) byBranch[br] = b;
        }
        int best = byBranch.begin()->first;
        for (const auto& [br, b] : byBranch)
            if (brewEvent_->branches[br].affection > brewEvent_->branches[best].affection) best = br;
        serveBrew(byBranch[best]);
    }
    step();
}

void InGame::handleButton(int b) {
    if (waitingSay_) {
        size_t total = text::utf8(sayText_).size();
        if (b == SDL_CONTROLLER_BUTTON_A) {
            if (shown_ < total) shown_ = float(total);
            else waitingSay_ = false;
        }
        return;
    }
    if (waitingBrew_) {
        switch (b) {
            case SDL_CONTROLLER_BUTTON_DPAD_LEFT: brewMove(-1, 0); break;
            case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: brewMove(1, 0); break;
            case SDL_CONTROLLER_BUTTON_DPAD_UP: brewMove(0, -1); break;
            case SDL_CONTROLLER_BUTTON_DPAD_DOWN: brewMove(0, 1); break;
            case SDL_CONTROLLER_BUTTON_A: brewAdd(); break;
            case SDL_CONTROLLER_BUTTON_B:
                if (!brewSlots_.empty()) brewSlots_.pop_back();
                break;
            case SDL_CONTROLLER_BUTTON_Y: latte_ = !latte_; break;
            case SDL_CONTROLLER_BUTTON_X:
            case SDL_CONTROLLER_BUTTON_START:
                if (brewSlots_.size() == 3) serveBrew({{brewSlots_[0], brewSlots_[1], brewSlots_[2]}, latte_});
                break;
            default: break;
        }
    }
}

void InGame::brewMove(int dx, int dy) {
    int cols = 5, n = int(brewGrid_.size());
    int c = cursor_ % cols, row = cursor_ / cols;
    c = (c + dx + cols) % cols;
    row = std::clamp(row + dy, 0, (n - 1) / cols);
    cursor_ = std::min(n - 1, row * cols + c);
}

void InGame::brewAdd() {
    if (brewSlots_.size() >= 3 || cursor_ >= int(brewGrid_.size())) return;
    int ing = brewGrid_[cursor_];
    if (brewEvent_->disabled.count(ing)) return;
    const auto& info = data_.ingredients[ing];
    bool ok = brewSlots_.empty() ? info.base : (info.mix || ing == brewSlots_[0]);
    if (ok) brewSlots_.push_back(ing);
}

void InGame::serveBrew(const story::Brew& b) {
    waitingBrew_ = false;
    vm_->serve(b);
}

void InGame::render() {
    SDL_SetRenderTarget(r_, art_);
    SDL_SetRenderDrawColor(r_, 0, 0, 0, 255);
    SDL_RenderClear(r_);
    float aspect = float(sceneRect_.w) / float(sceneRect_.h);
    SDL_Rect view = bar_.draw(cam_, aspect);
    SDL_SetRenderTarget(r_, nullptr);
    SDL_SetRenderDrawColor(r_, 0, 0, 0, 255);
    SDL_RenderClear(r_);
    SDL_RenderCopy(r_, art_, &view, &sceneRect_);
    renderDialogue();
    if (waitingBrew_) renderBrewing();
    if (finished_) {
        font_.draw("Ende des Tests: " + finishedMessage_, 10, 10, 1, kWhite);
    }
}

void InGame::renderDialogue() {
    SDL_Rect p{panelRect_.x + 6, panelRect_.y + 6, panelRect_.w - 12, panelRect_.h - 12};
    bool barista = speaker_.barista;
    panel(r_, p, kPanel, barista ? speaker_.color : kBorder);
    if (!waitingSay_) return;
    // speaker cues: tail on the bar pointing at the speaker, arrow over the head
    auto it = bar_.actors().find(speaker_.actorKey);
    if (!speaker_.actorKey.empty() && it != bar_.actors().end() && it->second->visible) {
        float sx, sy;
        bar_.seatPosition(it->second->seat, sx, sy);
        float vx, vy, hx, hy;
        bar_.worldToView(sx, sy, vx, vy);
        bar_.worldToView(sx, sy + it->second->top * bar_.seatScale(), hx, hy);
        float scale = float(sceneRect_.h) / (cam_.ortho * 200.0f);
        float tx = sceneRect_.x + vx * scale;
        float hxS = sceneRect_.x + hx * scale, hyS = sceneRect_.y + hy * scale;
        tx = std::clamp(tx, float(p.x + 20), float(p.x + p.w - 20));
        triangle(r_, tx - 12, float(p.y + 3), tx + 12, float(p.y + 3), tx, float(p.y - 15), kBorder);
        triangle(r_, tx - 9, float(p.y + 4), tx + 9, float(p.y + 4), tx, float(p.y - 11), kPanel);
        if (hyS > sceneRect_.y + 4 && hxS > 0 && hxS < outW_) {
            triangle(r_, hxS - 12, hyS - 2, hxS + 12, hyS - 2, hxS, hyS + 14, SDL_Color{10, 10, 10, 255});
            triangle(r_, hxS - 9, hyS, hxS + 9, hyS, hxS, hyS + 11, speaker_.color);
        }
    }
    int x = p.x + 14, y = p.y + 6;
    if (!speaker_.name.empty()) {
        font_.draw(speaker_.name, x, y, textScale_, speaker_.color);
        y += 13 * textScale_;
    }
    size_t budget = size_t(shown_);
    for (size_t i = 0; i < lines_.size() && i < 3; ++i) {
        size_t n = text::utf8(lines_[i]).size();
        font_.draw(lines_[i], x, y + int(i) * 12 * textScale_, textScale_, kWhite, budget);
        budget = budget > n ? budget - n : 0;
    }
    if (shown_ >= text::utf8(sayText_).size() && (frame_ / 30) % 2 == 0)
        triangle(r_, float(p.x + p.w - 26), float(p.y + p.h - 20), float(p.x + p.w - 12), float(p.y + p.h - 20),
                 float(p.x + p.w - 19), float(p.y + p.h - 12), kWhite);
}

void InGame::renderBrewing() {
    int s = textScale_;
    SDL_Rect p{20, 16, outW_ - 40, sceneRect_.h - 24};
    panel(r_, p, SDL_Color{30, 26, 30, 240}, kBorder);
    font_.draw("Bestellung: " + brewEvent_->id, p.x + 14, p.y + 8, s, SDL_Color{230, 200, 140, 255});
    int cols = 5, cell = 56, gx = p.x + 14, gy = p.y + 40;
    for (size_t i = 0; i < brewGrid_.size(); ++i) {
        int ing = brewGrid_[i];
        int cx = gx + int(i % cols) * (cell + 8), cy = gy + int(i / cols) * (cell + 22);
        bool dis = brewEvent_->disabled.count(ing) > 0;
        panel(r_, {cx, cy, cell, cell}, SDL_Color{50, 46, 52, 255}, int(i) == cursor_ ? SDL_Color{240, 210, 90, 255} : kBorder);
        auto ic = ingredientIcons_.find(ing);
        if (ic != ingredientIcons_.end() && ic->second) {
            SDL_SetTextureAlphaMod(ic->second, dis ? 60 : 255);
            SDL_Rect d{cx + 4, cy + 4, cell - 8, cell - 8};
            SDL_RenderCopy(r_, ic->second, nullptr, &d);
        }
        font_.draw(story::ingredientName(ing), cx, cy + cell + 2, 1, dis ? SDL_Color{110, 110, 110, 255} : kWhite);
    }
    // slots and stats
    int sx = gx + cols * (cell + 8) + 10;
    for (int i = 0; i < 3; ++i) {
        std::string t = i < int(brewSlots_.size()) ? story::ingredientName(brewSlots_[i]) : "-";
        font_.draw(std::to_string(i + 1) + ". " + t, sx, gy + i * 13 * s, s, kWhite);
    }
    story::Brew b;
    for (size_t i = 0; i < brewSlots_.size(); ++i) b.ingredients[i] = brewSlots_[i];
    auto tiers = story::drinkTiers(data_, b);
    const char* names[] = {"warm", "kühl", "süß", "bitter"};
    for (int i = 0; i < 4; ++i) {
        int yy = gy + 3 * 13 * s + 8 + i * 12 * s;
        font_.draw(names[i], sx, yy, s, SDL_Color{200, 200, 200, 255});
        for (int k = 0; k < 3; ++k)
            fillRect(r_, sx + 80 + k * 18, yy + 4, 14, 14, k < tiers[i] ? SDL_Color{230, 170, 80, 255} : SDL_Color{70, 64, 70, 255});
    }
    font_.draw(std::string("Latte Art: ") + (latte_ ? "ja" : "nein") + "   A wählen  B zurück  Y Latte  X servieren",
               p.x + 14, p.y + p.h - 22, 1, SDL_Color{200, 200, 200, 255});
}

bool InGame::saveShot(const std::string& path) {
    std::vector<unsigned char> px(size_t(outW_) * outH_ * 4);
    if (SDL_RenderReadPixels(r_, nullptr, SDL_PIXELFORMAT_ABGR8888, px.data(), outW_ * 4) != 0) return false;
    bool ok = stbi_write_png(path.c_str(), outW_, outH_, 4, px.data(), outW_ * 4) != 0;
    SDL_Log("Screenshot %s: %s", ok ? "saved" : "FAILED", path.c_str());
    return ok;
}

int InGame::run() {
    startDay(o_.day);
    step();
    Uint64 last = SDL_GetPerformanceCounter(), freq = SDL_GetPerformanceFrequency();
    std::vector<double> intervals;
    bool running = true;
    while (running) {
        Uint64 now = SDL_GetPerformanceCounter();
        if (frame_ >= 10) intervals.push_back(double(now - last) * 1000.0 / double(freq));
        float dt = o_.fixedStep ? 1.0f / 60 : std::min(0.1f, float(double(now - last) / double(freq)));
        last = now;
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) running = false;
            if (e.type == SDL_CONTROLLERBUTTONDOWN) {
                SDL_GameController* gc = SDL_GameControllerFromInstanceID(e.cbutton.which);
                if (gc && SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_START) &&
                    SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_BACK))
                    running = false;
                else handleButton(e.cbutton.button);
            }
            if (e.type == SDL_KEYDOWN) {
                switch (e.key.keysym.sym) {
                    case SDLK_ESCAPE: running = false; break;
                    case SDLK_RETURN: case SDLK_SPACE: handleButton(SDL_CONTROLLER_BUTTON_A); break;
                    case SDLK_BACKSPACE: handleButton(SDL_CONTROLLER_BUTTON_B); break;
                    case SDLK_LEFT: handleButton(SDL_CONTROLLER_BUTTON_DPAD_LEFT); break;
                    case SDLK_RIGHT: handleButton(SDL_CONTROLLER_BUTTON_DPAD_RIGHT); break;
                    case SDLK_UP: handleButton(SDL_CONTROLLER_BUTTON_DPAD_UP); break;
                    case SDLK_DOWN: handleButton(SDL_CONTROLLER_BUTTON_DPAD_DOWN); break;
                    case SDLK_x: handleButton(SDL_CONTROLLER_BUTTON_X); break;
                    case SDLK_y: handleButton(SDL_CONTROLLER_BUTTON_Y); break;
                    default: break;
                }
            }
        }
        update(dt);
        render();
        ++frame_;
        auto shot = o_.shots.find(frame_);
        if (shot != o_.shots.end()) saveShot(shot->second);
        if (waitingBrew_ && frame_ == brewShotFrame_ && !o_.shotPrefix.empty())
            saveShot(o_.shotPrefix + "brew_" + brewEvent_->id + ".png");
        if (o_.shotEvery > 0 && frame_ % o_.shotEvery == 0) {
            char name[64];
            std::snprintf(name, sizeof name, "%05ld.png", frame_);
            saveShot(o_.shotPrefix + name);
        }
        SDL_RenderPresent(r_);
        if (o_.frames > 0 && frame_ >= o_.frames) running = false;
    }
    if (!intervals.empty()) {
        long slow = std::count_if(intervals.begin(), intervals.end(), [](double v) { return v > 20.0; });
        std::sort(intervals.begin(), intervals.end());
        long rss = -1;
        if (FILE* f = std::fopen("/proc/self/statm", "r")) {
            long pages;
            if (std::fscanf(f, "%ld %ld", &pages, &rss) == 2) rss *= 4;
            std::fclose(f);
        }
        SDL_Log("bench play frames=%ld interval_ms p50=%.2f p95=%.2f max=%.2f slow(>20ms)=%ld RSS %ld KB day %d",
                frame_, intervals[intervals.size() / 2], intervals[intervals.size() * 95 / 100], intervals.back(), slow,
                rss, day_);
    }
    return 0;
}

}  // namespace game
