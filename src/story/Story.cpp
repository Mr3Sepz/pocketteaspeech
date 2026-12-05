#include "story/Story.h"

#include <algorithm>
#include <fstream>

namespace story {

namespace {

bool loadJson(const std::string& path, json& out) {
    std::ifstream f(path);
    if (!f) return false;
    out = json::parse(f, nullptr, false);
    return !out.is_discarded();
}

std::string str(const json& j, const char* key) {
    auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}

int num(const json& j, const char* key, int def = 0) {
    auto it = j.find(key);
    return it != j.end() && it->is_number() ? it->get<int>() : def;
}

std::array<int, 3> arr3(const json& j, const char* key) {
    std::array<int, 3> a{0, 0, 0};
    auto it = j.find(key);
    if (it != j.end() && it->is_array())
        for (size_t i = 0; i < 3 && i < it->size(); ++i) a[i] = (*it)[i].get<int>();
    return a;
}

bool compare(int a, int op, int b) {  // TG_Static.Comparator order
    switch (op) {
        case 0: return a == b;
        case 1: return a != b;
        case 2: return a >= b;
        case 3: return a > b;
        case 4: return a <= b;
        case 5: return a < b;
        default: return false;
    }
}

int tier(int v) {
    if (v == 0) return 0;
    if (v >= 1 && v <= 3) return 1;
    if (v >= 4 && v <= 5) return 2;
    if (v >= 6) return 3;
    return -1;
}

}  // namespace

const char* ingredientName(int i) {
    static const char* names[] = {"none", "sugar", "mint", "greentea", "chocolate", "milk",
                                  "tea", "ginger", "cinnamon", "lemon", "coffee", "honey"};
    return i >= 0 && i < IngredientCount ? names[i] : "?";
}

// ---------------------------------------------------------------- loading

int StoryData::findBlock(int fc, const std::string& name) const {
    if (fc >= 0 && fc < int(flowcharts.size())) {
        auto it = flowcharts[fc].blockByName.find(name);
        if (it != flowcharts[fc].blockByName.end()) return it->second;
    }
    return -1;
}

bool StoryData::load(const std::string& baked, const std::string& lang, std::string* error) {
    auto fail = [&](const std::string& m) {
        if (error) *error = m;
        return false;
    };
    json idx;
    if (!loadJson(baked + "/story/index.json", idx)) return fail("story/index.json missing");
    for (const auto& f : idx["flowcharts"]) {
        json fc;
        if (!loadJson(baked + "/story/" + f["file"].get<std::string>(), fc)) return fail("cannot read " + f["file"].get<std::string>());
        Flowchart flow;
        flow.id = str(fc, "id");
        flow.name = str(fc, "name");
        flow.locId = str(fc, "localizationId");
        int fi = int(flowcharts.size());
        for (const auto& v : fc["variables"]) {
            flow.variableKeyById[str(v, "id")] = str(v, "key");
            flow.variableDefaults[str(v, "key")] = v.value("value", json());
        }
        for (const auto& b : fc["blocks"]) {
            Block blk;
            blk.id = str(b, "id");
            blk.name = str(b, "name");
            blk.flowchart = fi;
            for (const auto& c : b["commands"]) {
                Command cmd;
                cmd.type = str(c, "cmd");
                cmd.oid = str(c, "oid");
                cmd.itemId = num(c, "itemId");
                cmd.indent = num(c, "indent");
                cmd.args = c.value("args", json::object());
                blk.commands.push_back(std::move(cmd));
            }
            int bi = int(blocks.size());
            blockById[blk.id] = bi;
            // first block of a name wins (duplicate dead blocks come later in the data)
            flow.blockByName.emplace(blk.name, bi);
            flow.blocks.push_back(bi);
            blocks.push_back(std::move(blk));
        }
        if (!flow.locId.empty()) flowchartByLocId[flow.locId] = fi;
        if (!flow.name.empty()) flowchartByName[flow.name] = fi;
        flowcharts.push_back(std::move(flow));
    }

    auto objects = [&](const std::string& cls) {
        json j;
        if (!loadJson(baked + "/raw/objects/" + cls + ".json", j)) j = json::array();
        return j;
    };

    for (const auto& o : objects("TG_ScriptableIngredient")) {
        const json& f = o["fields"];
        int t = num(f, "ingredientType");
        if (t <= 0 || t >= IngredientCount) continue;
        IngredientInfo& in = ingredients[t];
        in.id = str(f, "ingredientID");
        in.base = num(f, "base_allow") != 0;
        in.mix = num(f, "mix_allow") != 0;
        in.warm = arr3(f, "warmth");
        in.cool = arr3(f, "coolness");
        in.sweet = arr3(f, "sweetness");
        in.bitter = arr3(f, "bitterness");
    }
    std::unordered_map<std::string, int> drinkById;
    for (const auto& o : objects("TG_ScriptablePredefinedDrink")) {
        const json& f = o["fields"];
        DrinkInfo dr;
        dr.id = str(f, "drinkID");
        dr.ingredients = {num(f, "baseIngredient"), num(f, "primaryIngredient"), num(f, "secondaryIngredient")};
        dr.latteArt = num(f, "enableLatteArt") != 0;
        drinkById[str(o, "id")] = int(drinks.size());
        drinks.push_back(dr);
    }
    auto drinkRule = [&](const json& r) {
        DrinkRule dr;
        dr.rule = num(r, "rule", 5);
        dr.warm = num(r, "warmTier", -1);
        dr.cool = num(r, "coolTier", -1);
        dr.sweet = num(r, "sweetTier", -1);
        dr.bitter = num(r, "bitterTier", -1);
        dr.mustContain = num(r, "mustContainIngredient");
        dr.mustBase = num(r, "mustContainAsBase");
        dr.mustNot = num(r, "mustNotContainIngredient");
        auto it = drinkById.find(str(r, "predefinedDrink"));
        if (it != drinkById.end()) dr.drink = drinks[it->second].ingredients;
        dr.latteArt = num(r, "hasLatteArt") != 0;
        dr.previousBrewId = str(r, "previousOrderBrewId");
        return dr;
    };
    for (const auto& o : objects("TG_BrewEventScriptableObject")) {
        const json& f = o["fields"];
        BrewEvent ev;
        ev.id = str(f, "id");
        ev.targetCharacter = str(f, "targetCharacterBrew");
        for (const auto& x : f.value("disableIngredientsList", json::array())) ev.disabled.insert(x.get<int>());
        for (const auto& br : f.value("branchingRules", json::array())) {
            BrewBranch b;
            b.targetBlock = str(br, "targetBlock");
            b.targetCharacter = str(br, "targetCharacter");
            b.affection = num(br, "affectionPoints");
            for (const auto& r : br.value("rules", json::array())) b.rules.push_back(drinkRule(r));
            ev.branches.push_back(std::move(b));
        }
        brewEvents[str(o, "id")] = std::move(ev);
    }
    std::unordered_map<std::string, std::string> arcKeyById;
    for (const auto& o : objects("TG_ScriptableStoryArcData")) {
        arcKeyById[str(o, "id")] = str(o["fields"], "arcKey");
        arcKeys.push_back(str(o["fields"], "arcKey"));
    }
    for (const auto& o : objects("TG_StoryArcCommandScriptableObject")) {
        const json& f = o["fields"];
        storyArcFlags[str(o, "id")] = {arcKeyById[str(f, "storyArcData")], num(f, "flag")};
    }
    for (const auto& o : objects("TG_CustomBranchingEventScriptableObject")) {
        const json& f = o["fields"];
        CustomBranchEvent ev;
        ev.id = str(f, "id");
        for (const auto& br : f.value("branchingRules", json::array())) {
            CustomBranch b;
            b.targetBlock = str(br, "targetBlock");
            b.gameCompleted = num(br, "gameCompletedRequirement");
            for (const auto& r : br.value("rules", json::array())) {
                CustomRule cr;
                cr.rule = num(r, "rule", 2);
                const json& ca = r.value("specificCharacterAffectionRule", json::object());
                cr.comparator = num(ca, "comparator");
                cr.character = str(ca, "characterKey");
                cr.affection = num(ca, "affection");
                cr.brewId = str(r, "brewId");
                for (const auto& dr : r.value("specificDrinkRuleList", json::array())) cr.drinkRules.push_back(drinkRule(dr));
                const json& ar = r.value("storyArcRuleList", json::object());
                cr.arcKey = arcKeyById[str(ar, "storyArcData")];
                cr.arcStatus = num(ar, "storyArcStatus");
                b.rules.push_back(std::move(cr));
            }
            ev.branches.push_back(std::move(b));
        }
        customBranches[str(o, "id")] = std::move(ev);
    }
    for (const auto& o : objects("TG_ScriptableCharacterData")) {
        const json& f = o["fields"];
        std::string key = str(f, "characterNameKey");
        characterKeyById[str(o, "id")] = key;
        baseAffection[key] = num(f, "baseAffectionPoint");
    }
    for (const auto& o : objects("CharacterSpine")) {
        const json& f = o["fields"];
        characterSpines[str(o, "id")] = {str(f, "dialogueNameId"), str(f, "nameText"), str(f, "characterDataAsset")};
    }
    json sayJ;
    if (loadJson(baked + "/loc/" + lang + "/say.json", sayJ))
        for (auto& [k, v] : sayJ.items()) say[k] = str(v, "text");
    return true;
}

// ---------------------------------------------------------------- state

int GameState::characterAffection(const StoryData& d, const std::string& key) const {
    // Sum of all earlier days; on the current day only once a drink was served
    // today (bound key "BIGININGDAY" means: nothing of today yet). Plus base points.
    int total = 0;
    auto it = affection.find(key);
    if (it != affection.end()) {
        for (const auto& [dayIdx, brews] : it->second) {
            if (dayIdx > day) break;
            if (dayIdx == day && boundKey == "BIGININGDAY") continue;
            for (const auto& [brewId, pts] : brews) total += pts;
        }
    }
    auto b = d.baseAffection.find(key);
    if (b != d.baseAffection.end()) total += b->second;
    return total;
}

// ---------------------------------------------------------------- brewing rules

std::array<int, 4> drinkTiers(const StoryData& d, const Brew& b) {
    int w = 0, c = 0, s = 0, bi = 0;
    for (int slot = 0; slot < 3; ++slot) {
        int ing = b.ingredients[slot];
        if (ing <= 0 || ing >= IngredientCount) continue;
        const IngredientInfo& in = d.ingredients[ing];
        w += in.warm[slot];
        c += in.cool[slot];
        s += in.sweet[slot];
        bi += in.bitter[slot];
    }
    return {tier(w), tier(c), tier(s), tier(bi)};
}

bool drinkRulesMatch(const StoryData& d, const GameState& st, const std::vector<DrinkRule>& rules, const Brew& b) {
    // The list shrinks: must_contain_x / must_contain_base remove the ingredient
    // they found, and later rules see the rest (original behaviour).
    std::vector<int> list(b.ingredients.begin(), b.ingredients.end());
    std::array<int, 4> tiers = drinkTiers(d, b);
    bool ok = true;
    for (const DrinkRule& r : rules) {
        switch (r.rule) {
            case 1: {  // must_contain_x
                auto it = std::find(list.begin(), list.end(), r.mustContain);
                if (it == list.end()) return false;
                list.erase(it);
                break;
            }
            case 2: {  // must_contain_base: first remaining ingredient
                if (list.empty() || list[0] != r.mustBase) return false;
                list.erase(list.begin());
                break;
            }
            case 0:  // must_not_contain_x
                if (std::find(list.begin(), list.end(), r.mustNot) != list.end()) return false;
                break;
            case 3: {  // specific_drink: same ingredients in the same order as the remaining list
                std::vector<int> want(r.drink.begin(), r.drink.end());
                ok = want == list;
                if (!ok) return false;
                break;
            }
            case 4:  // specific_stat: only the first tier that is set is checked
                if (r.warm >= 0) {
                    if (tiers[0] < r.warm) return false;
                } else if (r.cool >= 0) {
                    if (tiers[1] < r.cool) return false;
                } else if (r.sweet >= 0) {
                    if (tiers[2] < r.sweet) return false;
                } else if (r.bitter >= 0 && tiers[3] < r.bitter) {
                    return false;
                }
                break;
            case 6:  // latte_art
                if (r.latteArt != b.latteArt) return false;
                break;
            case 7: {  // previous_order: same drink as the earlier brew (if there was one)
                auto it = st.brews.find(r.previousBrewId);
                if (it != st.brews.end()) {
                    if (it->second.latteArt != b.latteArt) return false;
                    for (int i = 0; i < 3; ++i)
                        if (it->second.ingredients[i] != b.ingredients[i]) return false;
                } else {
                    ok = true;
                }
                break;
            }
            default:  // no_rule
                ok = true;
                break;
        }
    }
    return ok;
}

int evaluateBrew(const StoryData& d, const GameState& s, const BrewEvent& ev, const Brew& b) {
    for (size_t i = 0; i < ev.branches.size(); ++i)
        if (drinkRulesMatch(d, s, ev.branches[i].rules, b)) return int(i);
    return int(ev.branches.size()) - 1;  // nothing matched: last branch (logged as error in the original)
}

int evaluateCustomBranch(const StoryData& d, const GameState& s, const CustomBranchEvent& ev) {
    for (size_t i = 0; i < ev.branches.size(); ++i) {
        const CustomBranch& br = ev.branches[i];
        bool ok = true;
        if (br.gameCompleted == 2) ok = s.gameCleared;
        else if (br.gameCompleted == 1) ok = !s.gameCleared;
        if (ok) {
            for (const CustomRule& r : br.rules) {
                if (r.rule == 0) {  // affection
                    int a = s.characterAffection(d, r.character);
                    if (a <= -100 || !compare(a, r.comparator, r.affection)) {
                        ok = false;
                        break;
                    }
                } else if (r.rule == 1) {  // drink served earlier
                    auto it = s.brews.find(r.brewId);
                    if (it == s.brews.end() || !drinkRulesMatch(d, s, r.drinkRules, it->second)) {
                        ok = false;
                        break;
                    }
                } else if (r.rule == 3) {  // story arc status
                    auto it = s.arcs.find(r.arcKey);
                    if (it == s.arcs.end() || it->second != r.arcStatus) {
                        ok = false;
                        break;
                    }
                } else {  // no_rule: accept, ignore the remaining rules
                    ok = true;
                    break;
                }
            }
        }
        if (ok) return int(i);
    }
    return int(ev.branches.size()) - 1;
}

std::vector<Brew> possibleBrews(const StoryData& d, const BrewEvent& ev) {
    std::vector<Brew> out;
    // slot 1: a base ingredient; slots 2 and 3: a mix ingredient or the base again
    // (that is how e.g. an espresso = coffee, coffee, coffee is made)
    auto usable = [&](int i) { return !d.ingredients[i].id.empty() && !ev.disabled.count(i); };
    for (int a = 1; a < IngredientCount; ++a) {
        if (!usable(a) || !d.ingredients[a].base) continue;
        auto mixOk = [&](int i) { return usable(i) && (d.ingredients[i].mix || i == a); };
        for (int b = 1; b < IngredientCount; ++b) {
            if (!mixOk(b)) continue;
            for (int c = 1; c < IngredientCount; ++c) {
                if (!mixOk(c)) continue;
                for (int latte = 0; latte < 2; ++latte) out.push_back({{a, b, c}, latte == 1});
            }
        }
    }
    return out;
}

// ---------------------------------------------------------------- interpreter

bool VM::start(int flowchart, const std::string& blockName) {
    int b = d_.findBlock(flowchart, blockName);
    if (b < 0) return false;
    startBlock(b);
    return true;
}

void VM::startBlock(int b) {
    block_ = b;
    pc_ = 0;
    if (onBlock) onBlock(d_.blocks[b]);
}

bool VM::condition(const Command& c) {
    const Flowchart& fc = d_.flowcharts[d_.blocks[block_].flowchart];
    std::string varId = str(c.args, "variable");
    auto k = fc.variableKeyById.find(varId);
    if (k == fc.variableKeyById.end()) return false;
    json value;
    auto v = s_.variables.find({d_.blocks[block_].flowchart, k->second});
    if (v != s_.variables.end()) value = v->second;
    else {
        auto def = fc.variableDefaults.find(k->second);
        if (def != fc.variableDefaults.end()) value = def->second;
    }
    int op = c.args.value("compareOperator", 0);  // Fungus: ==, !=, <, >, <=, >=
    if (value.is_number()) {
        int a = value.get<int>();
        int b = c.args["integerData"].value("integerVal", 0);
        switch (op) {
            case 0: return a == b;
            case 1: return a != b;
            case 2: return a < b;
            case 3: return a > b;
            case 4: return a <= b;
            case 5: return a >= b;
        }
    } else if (value.is_string()) {
        std::string a = value.get<std::string>(), b = c.args["stringData"].value("stringVal", "");
        return op == 1 ? a != b : a == b;
    }
    return false;
}

// After a false If/ElseIf: continue at the next ElseIf/Else/End of the same level.
void VM::skipToNextClause(int indent) {
    const auto& cmds = d_.blocks[block_].commands;
    for (size_t i = pc_ + 1; i < cmds.size(); ++i) {
        if (cmds[i].indent < indent) break;
        if (cmds[i].indent == indent &&
            (cmds[i].type == "ElseIf" || cmds[i].type == "Else" || cmds[i].type == "End")) {
            pc_ = i;
            return;
        }
    }
    pc_ = cmds.size();
}

// Reached ElseIf/Else after a branch that was taken: continue after the End.
void VM::skipToEnd(int indent) {
    const auto& cmds = d_.blocks[block_].commands;
    for (size_t i = pc_ + 1; i < cmds.size(); ++i) {
        if (cmds[i].indent == indent && cmds[i].type == "End") {
            pc_ = i + 1;
            return;
        }
    }
    pc_ = cmds.size();
}

void VM::serve(const Brew& brew) {
    if (!pendingBrew_) return;
    const BrewEvent& ev = *pendingBrew_;
    int branch = evaluateBrew(d_, s_, ev, brew);
    s_.brews[ev.id] = brew;
    const BrewBranch& br = ev.branches[branch];
    if (onTrace)
        onTrace("BREW " + ev.id + " [" + ingredientName(brew.ingredients[0]) + "," + ingredientName(brew.ingredients[1]) + "," +
                ingredientName(brew.ingredients[2]) + (brew.latteArt ? ",latte" : "") + "] -> " + br.targetBlock + " (+" +
                std::to_string(br.affection) + " " + br.targetCharacter + ")");
    s_.boundKey = ev.id;
    s_.affection[br.targetCharacter][s_.day][ev.id] = br.affection;  // same brew again replaces
    s_.baristaPoints += br.affection;
    int target = d_.findBlock(pendingFlowchart_, br.targetBlock);
    pendingBrew_ = nullptr;
    if (target >= 0) startBlock(target);
    else block_ = -1;
}

Event VM::run() {
    Event ev;
    while (block_ >= 0) {
        const Block& blk = d_.blocks[block_];
        if (pc_ >= blk.commands.size()) {
            ev.type = Event::BlockEnded;
            ev.message = blk.name;
            block_ = -1;
            return ev;
        }
        const Command& c = blk.commands[pc_];
        const std::string& t = c.type;
        if (t == "Say") {
            ++pc_;
            const Flowchart& fc = d_.flowcharts[blk.flowchart];
            std::string speaker, nameId = "None";
            ev.character = str(c.args, "character");
            auto ch = d_.characterSpines.find(ev.character);
            if (ch != d_.characterSpines.end()) {
                speaker = ch->second.nameText;
                if (!ch->second.dialogueNameId.empty()) nameId = ch->second.dialogueNameId;
            }
            ev.type = Event::Say;
            ev.key = "SAY." + fc.locId + "." + std::to_string(c.itemId) + "." + nameId;
            auto it = d_.say.find(ev.key);
            ev.text = it != d_.say.end() && !it->second.empty() ? it->second : str(c.args, "storyText");
            for (size_t p; (p = ev.text.find("{$barista_name}")) != std::string::npos;)
                ev.text.replace(p, 15, s_.baristaName);
            ev.speaker = speaker;
            return ev;
        } else if (t == "Call") {
            auto it = d_.blockById.find(str(c.args, "targetBlock"));
            if (it == d_.blockById.end()) {
                ev.type = Event::Error;
                ev.message = blk.name + ": Call to unknown block";
                block_ = -1;
                return ev;
            }
            startBlock(it->second);  // all calls in the game use mode Stop
        } else if (t == "If") {
            if (condition(c)) ++pc_;
            else {
                skipToNextClause(c.indent);
                // landed on ElseIf: evaluate it in the next iteration as a condition
                if (pc_ < blk.commands.size() && blk.commands[pc_].type == "ElseIf") {
                    const Command& e = blk.commands[pc_];
                    while (pc_ < blk.commands.size() && blk.commands[pc_].type == "ElseIf" && !condition(blk.commands[pc_]))
                        skipToNextClause(e.indent);
                    if (pc_ < blk.commands.size()) ++pc_;  // into the true ElseIf, the Else or past End
                } else if (pc_ < blk.commands.size()) {
                    ++pc_;  // Else or End
                }
            }
        } else if (t == "ElseIf" || t == "Else") {
            skipToEnd(c.indent);  // reached sequentially: the earlier branch ran
        } else if (t == "End") {
            ++pc_;
        } else if (t == "TG_BrewingCommand") {
            auto it = d_.brewEvents.find(str(c.args, "brewEventSO"));
            ++pc_;
            if (it == d_.brewEvents.end() || it->second.branches.empty()) continue;
            pendingBrew_ = &it->second;
            pendingFlowchart_ = blk.flowchart;
            block_ = -1;  // the block does not continue; the brew result starts the next one
            ev.type = Event::Brew;
            ev.brew = pendingBrew_;
            return ev;
        } else if (t == "TG_CustomBranchingCommand") {
            auto it = d_.customBranches.find(str(c.args, "customBranchSO"));
            if (it == d_.customBranches.end() || it->second.branches.empty()) {
                ++pc_;
                continue;
            }
            int b = evaluateCustomBranch(d_, s_, it->second);
            const std::string& target = it->second.branches[b].targetBlock;
            if (onTrace) onTrace("BRANCH " + it->second.id + " -> " + target);
            int tb = d_.findBlock(blk.flowchart, target);
            if (tb < 0) {
                ev.type = Event::Error;
                ev.message = "branch target missing: " + target;
                block_ = -1;
                return ev;
            }
            startBlock(tb);
        } else if (t == "TG_ReadAffectionCommand") {
            auto k = d_.characterKeyById.find(str(c.args, "character"));
            int a = k != d_.characterKeyById.end() ? s_.characterAffection(d_, k->second) : 0;
            s_.variables[{blk.flowchart, "affection"}] = a;
            if (onTrace) onTrace("AFFECTION " + (k != d_.characterKeyById.end() ? k->second : "?") + " = " + std::to_string(a));
            ++pc_;
        } else if (t == "TG_StoryArcFlagCommand") {
            auto it = d_.storyArcFlags.find(str(c.args, "storyArc"));
            if (it != d_.storyArcFlags.end() && s_.arcs.count(it->second.first)) {
                s_.arcs[it->second.first] = it->second.second;
                if (onTrace) onTrace("ARC " + it->second.first + " = " + (it->second.second ? "GOOD" : "NORMAL"));
            }
            ++pc_;
        } else if (t == "TG_UnlockCharacterCommand") {
            s_.unlockedCharacters.insert(str(c.args, "charakey"));
            if (onCommand) onCommand(c, blk);
            ++pc_;
        } else if (t == "TG_UnlockAchievementCommand") {
            s_.achievements.insert(str(c.args, "achievementData"));
            if (onCommand) onCommand(c, blk);
            ++pc_;
        } else if (t == "TG_EndDay") {
            block_ = -1;
            ev.type = Event::EndDay;
            return ev;
        } else if (t == "TG_EndGame") {
            block_ = -1;
            ev.type = Event::EndGame;
            return ev;
        } else if (t == "TG_ShowEndingNotifCommand") {
            block_ = -1;
            ev.type = Event::EndingNotif;
            return ev;
        } else {
            // presentation only: PortraitSpine, camera, sound, fades, newspaper,
            // comics, autosave, phone toggles, Wait ...
            if (onCommand) onCommand(c, blk);
            ++pc_;
        }
    }
    ev.type = Event::BlockEnded;
    return ev;
}

}  // namespace story
