// Headless playthrough of the whole story (no graphics, no input).
//
//   pocketteaspeech --story-test --baked DIR [--strategy best|worst|random|best,worst,random] [--seed N]
//                   [--runs N] [--playthroughs N] [--lang en|de] [--transcript FILE]
//
// best   = always the branch with the most affection points
// worst  = always the branch with the fewest points
// random = random reachable branch (with --runs N: N seeds, coverage is summed)
// --playthroughs 2 plays the game twice in a row like New Game+ (gameCleared).
#include "StoryTest.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <random>
#include <set>
#include <string>

#include "story/Story.h"

using namespace story;

namespace {

struct Options {
    std::string baked, strategy = "best", lang = "en", transcript;
    unsigned seed = 1;
    int runs = 1, playthroughs = 1;
};

struct RunStats {
    int lines = 0, brews = 0, days = 0, errors = 0;
    bool ending = false;
};

Brew chooseBrew(const StoryData& d, const GameState& s, const BrewEvent& ev, const std::string& strategy, std::mt19937& rng) {
    std::map<int, std::vector<Brew>> byBranch;
    for (const Brew& b : possibleBrews(d, ev)) byBranch[evaluateBrew(d, s, ev, b)].push_back(b);
    int pick = byBranch.begin()->first;
    if (strategy == "random") {
        auto it = byBranch.begin();
        std::advance(it, std::uniform_int_distribution<int>(0, int(byBranch.size()) - 1)(rng));
        pick = it->first;
    } else {
        for (const auto& [branch, brews] : byBranch) {
            int a = ev.branches[branch].affection, best = ev.branches[pick].affection;
            if (strategy == "worst" ? (a < best || (a == best && branch > pick)) : a > best) pick = branch;
        }
    }
    const auto& cands = byBranch[pick];
    if (strategy == "random") return cands[std::uniform_int_distribution<size_t>(0, cands.size() - 1)(rng)];
    for (const Brew& b : cands)
        if (!b.latteArt) return b;  // prefer drinks without latte art
    return cands.front();
}

RunStats playthrough(const StoryData& d, GameState& s, const Options& o, std::mt19937& rng, FILE* out,
                     std::set<int>& covered) {
    RunStats st;
    VM vm(d, s);
    auto tr = [&](const std::string& line) {
        if (out) std::fprintf(out, "%s\n", line.c_str());
    };
    vm.onTrace = tr;
    vm.onBlock = [&](const Block& b) {
        covered.insert(d.blockById.at(b.id));
        tr("-- block " + d.flowcharts[b.flowchart].name + "/" + b.name);
    };
    for (int day = 0; day < 14 && !st.ending; ++day) {
        s.day = day;
        s.boundKey = "BIGININGDAY";
        std::string loc = "Day" + std::to_string(day + 1);
        auto fit = d.flowchartByLocId.find(loc);
        if (fit == d.flowchartByLocId.end()) {
            tr("ERROR no flowchart " + loc);
            ++st.errors;
            break;
        }
        int fc = fit->second;
        tr("== " + loc);
        ++st.days;
        if (!vm.start(fc, day == 0 ? "Chapter1" : "Newspaper")) {
            tr("ERROR no start block in " + loc);
            ++st.errors;
            break;
        }
        bool dayOver = false;
        for (int guard = 0; !dayOver && guard < 100000; ++guard) {
            Event e = vm.run();
            switch (e.type) {
                case Event::Say:
                    ++st.lines;
                    tr((e.speaker.empty() ? std::string("*") : e.speaker) + ": " + e.text);
                    break;
                case Event::Brew:
                    ++st.brews;
                    vm.serve(chooseBrew(d, s, *e.brew, o.strategy, rng));
                    break;
                case Event::BlockEnded:
                    if (e.message == "Newspaper") {
                        // the newspaper screen closes and the day continues
                        if (!vm.start(fc, "Chapter" + std::to_string(day + 1) + "-1")) {
                            tr("ERROR no Chapter" + std::to_string(day + 1) + "-1");
                            ++st.errors;
                            dayOver = true;
                        }
                    } else {
                        tr("WARN day ended in block " + e.message + " without EndDay");
                        ++st.errors;
                        dayOver = true;
                    }
                    break;
                case Event::EndDay:
                    tr("END DAY " + std::to_string(day + 1));
                    dayOver = true;
                    break;
                case Event::EndGame: {
                    tr("ENDING");
                    st.ending = true;
                    s.gameCleared = true;
                    auto ac = d.flowchartByLocId.find("AfterCredits");
                    if (ac != d.flowchartByLocId.end() && vm.start(ac->second, "AfterCredits")) {
                        for (int g = 0; g < 10000; ++g) {
                            Event a = vm.run();
                            if (a.type == Event::Say) {
                                ++st.lines;
                                tr((a.speaker.empty() ? std::string("*") : a.speaker) + ": " + a.text);
                            } else if (a.type == Event::Brew) {
                                ++st.brews;
                                vm.serve(chooseBrew(d, s, *a.brew, o.strategy, rng));
                            } else {
                                break;
                            }
                        }
                    }
                    dayOver = true;
                    break;
                }
                case Event::EndingNotif:
                    dayOver = true;
                    break;
                case Event::Error:
                    tr("ERROR " + e.message);
                    ++st.errors;
                    dayOver = true;
                    break;
            }
        }
    }
    std::string arcs;
    for (const auto& [k, v] : s.arcs) arcs += " " + k + "=" + (v ? "GOOD" : "normal");
    tr("ARCS" + arcs);
    return st;
}

}  // namespace

int runStoryTest(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--baked") o.baked = next();
        else if (a == "--strategy") o.strategy = next();
        else if (a == "--seed") o.seed = unsigned(std::atoi(next().c_str()));
        else if (a == "--runs") o.runs = std::atoi(next().c_str());
        else if (a == "--playthroughs") o.playthroughs = std::atoi(next().c_str());
        else if (a == "--lang") o.lang = next();
        else if (a == "--transcript") o.transcript = next();
    }
    if (o.baked.empty()) {
        std::fprintf(stderr, "--story-test needs --baked DIR\n");
        return 2;
    }
    StoryData d;
    std::string err;
    if (!d.load(o.baked, o.lang, &err)) {
        std::fprintf(stderr, "story: %s\n", err.c_str());
        return 1;
    }
    std::printf("story: %zu flowcharts, %zu blocks, %zu brew events, %zu custom branches, %zu say lines (%s)\n",
                d.flowcharts.size(), d.blocks.size(), d.brewEvents.size(), d.customBranches.size(), d.say.size(),
                o.lang.c_str());
    FILE* out = o.transcript.empty() ? nullptr : std::fopen(o.transcript.c_str(), "w");
    std::set<int> covered;
    int errors = 0;
    // --strategy may list several (best,worst,random); coverage is the union
    std::vector<std::string> strategies;
    for (size_t pos = 0;;) {
        size_t c = o.strategy.find(',', pos);
        strategies.push_back(o.strategy.substr(pos, c == std::string::npos ? std::string::npos : c - pos));
        if (c == std::string::npos) break;
        pos = c + 1;
    }
    for (const std::string& strat : strategies)
    for (int r = 0; r < (strat == "random" ? o.runs : 1); ++r) {
        Options so = o;
        so.strategy = strat;
        std::mt19937 rng(o.seed + unsigned(r));
        GameState s;
        for (const auto& k : d.arcKeys) s.arcs[k] = 0;
        for (int p = 0; p < o.playthroughs; ++p) {
            if (out) std::fprintf(out, "##### run %d, playthrough %d, strategy %s\n", r, p + 1, strat.c_str());
            s.affection.clear();  // a new game starts with fresh affection; arcs and gameCleared stay
            s.brews.clear();
            s.variables.clear();
            RunStats st = playthrough(d, s, so, rng, out, covered);
            errors += st.errors;
            int good = 0;
            for (const auto& [k, v] : s.arcs) good += v;
            std::printf("%s run %d/%d: days %d, lines %d, brews %d, ending %s, good arcs %d/%zu, errors %d\n", strat.c_str(), r + 1,
                        p + 1, st.days, st.lines, st.brews, st.ending ? "yes" : "NO", good, s.arcs.size(), st.errors);
        }
    }
    if (out) std::fclose(out);
    // coverage of day/ending flowcharts (the template flowchart in resources.assets is unused)
    int total = 0;
    std::vector<std::string> missing;
    for (size_t i = 0; i < d.blocks.size(); ++i) {
        const Flowchart& f = d.flowcharts[d.blocks[i].flowchart];
        if (f.name == "Flowchart") continue;
        ++total;
        if (!covered.count(int(i))) missing.push_back(f.name + "/" + d.blocks[i].name);
    }
    std::printf("coverage: %d of %d blocks visited\n", total - int(missing.size()), total);
    for (const auto& m : missing) std::printf("  not visited: %s\n", m.c_str());
    return errors ? 1 : 0;
}
