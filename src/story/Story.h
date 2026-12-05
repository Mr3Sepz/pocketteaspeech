// Story engine: data model, game state and the interpreter for the subset of
// Fungus commands Coffee Talk uses. Behaviour is specified in
// docs/spec/story-vm.md and docs/spec/brewing.md.
#pragma once

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "nlohmann/json.hpp"

namespace story {

using json = nlohmann::json;

// ---------------------------------------------------------------- data

enum Ingredient : int {
    None = 0, Sugar, Mint, GreenTea, Chocolate, Milk, Tea, Ginger, Cinnamon, Lemon, Coffee, Honey, IngredientCount
};
const char* ingredientName(int i);

struct Command {
    std::string type;  // script class, e.g. "Say", "TG_BrewingCommand"
    std::string oid;
    int itemId = 0;
    int indent = 0;
    json args;
};

struct Block {
    std::string id, name;
    int flowchart = 0;
    std::vector<Command> commands;
};

struct Flowchart {
    std::string id, name, locId;
    std::vector<int> blocks;  // indices into StoryData::blocks
    std::map<std::string, int> blockByName;
    std::map<std::string, std::string> variableKeyById;  // variable object id -> key
    std::map<std::string, json> variableDefaults;        // key -> initial value
};

struct DrinkRule {  // one condition of a branch (TG_SpecificDrinkRule)
    int rule = 5;   // 0 must_not_contain_x, 1 must_contain_x, 2 must_contain_base, 3 specific_drink,
                    // 4 specific_stat, 5 no_rule, 6 latte_art, 7 previous_order
    int warm = -1, cool = -1, sweet = -1, bitter = -1;
    int mustContain = 0, mustBase = 0, mustNot = 0;
    std::array<int, 3> drink{0, 0, 0};  // predefined drink ingredients (specific_drink)
    bool latteArt = false;
    std::string previousBrewId;
};

struct BrewBranch {
    std::vector<DrinkRule> rules;
    std::string targetBlock, targetCharacter;
    int affection = 0;
};

struct BrewEvent {
    std::string id, targetCharacter;
    std::set<int> disabled;
    std::vector<BrewBranch> branches;
};

struct CustomRule {
    int rule = 2;  // 0 affection, 1 drink, 2 no_rule, 3 storyarc
    int comparator = 0;  // 0 ==, 1 !=, 2 >=, 3 >, 4 <=, 5 <
    std::string character;
    int affection = 0;
    std::string brewId;
    std::vector<DrinkRule> drinkRules;
    std::string arcKey;
    int arcStatus = 0;
};

struct CustomBranch {
    std::vector<CustomRule> rules;
    std::string targetBlock;
    int gameCompleted = 0;  // 0 any, 1 only first playthrough, 2 only after the game was cleared
};

struct CustomBranchEvent {
    std::string id;
    std::vector<CustomBranch> branches;
};

struct IngredientInfo {
    std::string id;
    bool base = false, mix = false;
    std::array<int, 3> warm{}, cool{}, sweet{}, bitter{};
};

struct DrinkInfo {
    std::string id;
    std::array<int, 3> ingredients{};
    bool latteArt = false;
};

struct CharacterSpineInfo {  // Fungus character on the stage
    std::string dialogueNameId, nameText, characterData;
};

class StoryData {
public:
    bool load(const std::string& baked, const std::string& lang, std::string* error);

    std::vector<Flowchart> flowcharts;
    std::vector<Block> blocks;
    std::unordered_map<std::string, int> blockById;
    std::map<std::string, int> flowchartByLocId;  // "Day1" .. "Day14", "AfterCredits"
    std::map<std::string, int> flowchartByName;

    std::unordered_map<std::string, BrewEvent> brewEvents;           // by object id
    std::unordered_map<std::string, CustomBranchEvent> customBranches;
    std::unordered_map<std::string, std::pair<std::string, int>> storyArcFlags;  // id -> (arcKey, status)
    std::vector<std::string> arcKeys;
    std::unordered_map<std::string, std::string> characterKeyById;   // TG_ScriptableCharacterData id -> key
    std::map<std::string, int> baseAffection;                        // character key -> base points
    std::unordered_map<std::string, CharacterSpineInfo> characterSpines;
    std::array<IngredientInfo, IngredientCount> ingredients;
    std::vector<DrinkInfo> drinks;
    std::unordered_map<std::string, std::string> say;  // SAY key -> text (one language)

    int findBlock(int flowchart, const std::string& name) const;
};

// ---------------------------------------------------------------- state

struct Brew {
    std::array<int, 3> ingredients{0, 0, 0};
    bool latteArt = false;
};

struct GameState {
    int day = 0;  // 0-based like the original
    std::string boundKey = "BIGININGDAY";
    bool gameCleared = false;
    std::string baristaName = "Barista";
    // character -> day -> brew id -> points (a brew served again replaces its points)
    std::map<std::string, std::map<int, std::map<std::string, int>>> affection;
    std::map<std::string, Brew> brews;    // brew id -> last brew served for it
    std::map<std::string, int> arcs;      // arc key -> 0 NORMAL, 1 GOOD
    std::map<std::pair<int, std::string>, json> variables;  // (flowchart, key) -> value
    std::set<std::string> unlockedCharacters, achievements;
    int baristaPoints = 0;

    int characterAffection(const StoryData& d, const std::string& key) const;
};

// ---------------------------------------------------------------- brewing rules

std::array<int, 4> drinkTiers(const StoryData& d, const Brew& b);  // warm, cool, sweet, bitter
bool drinkRulesMatch(const StoryData& d, const GameState& s, const std::vector<DrinkRule>& rules, const Brew& b);
int evaluateBrew(const StoryData& d, const GameState& s, const BrewEvent& ev, const Brew& b);  // branch index
int evaluateCustomBranch(const StoryData& d, const GameState& s, const CustomBranchEvent& ev);
// Every brew the player can make for this event (3 slots, base + 2 mix ingredients).
std::vector<Brew> possibleBrews(const StoryData& d, const BrewEvent& ev);

// ---------------------------------------------------------------- interpreter

struct Event {
    enum Type { Say, Brew, BlockEnded, EndDay, EndGame, EndingNotif, Error } type = Error;
    std::string speaker, text, key;    // Say
    std::string character;             // Say: CharacterSpine object id (empty = narrator)
    const BrewEvent* brew = nullptr;   // Brew
    std::string message;               // Error / BlockEnded (block name)
};

class VM {
public:
    VM(const StoryData& data, GameState& state) : d_(data), s_(state) {}
    bool start(int flowchart, const std::string& blockName);
    void startBlock(int blockIndex);
    Event run();  // runs until something needs the host
    // answer to a Brew event: evaluates the rules and continues in the target block
    void serve(const Brew& brew);

    // presentation commands (portraits, sound, camera ...) - for the renderer / transcript
    std::function<void(const Command&, const Block&)> onCommand;
    // every executed block (coverage)
    std::function<void(const Block&)> onBlock;
    // brew / branch decisions
    std::function<void(const std::string&)> onTrace;

    int currentFlowchart() const { return block_ >= 0 ? d_.blocks[block_].flowchart : -1; }

private:
    bool condition(const Command& c);
    void skipToNextClause(int indent);
    void skipToEnd(int indent);
    const StoryData& d_;
    GameState& s_;
    int block_ = -1;
    size_t pc_ = 0;
    const BrewEvent* pendingBrew_ = nullptr;
    int pendingFlowchart_ = -1;
};

}  // namespace story
